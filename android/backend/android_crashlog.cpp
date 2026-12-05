#ifdef __ANDROID__

#include "android_crashlog.h"
#include "win32_compat.h"

#include <jni.h>
#include <signal.h>
#include <ucontext.h>
#include <unwind.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <sys/system_properties.h>
#include <android/log.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

extern JavaVM* g_androidJvm;

namespace AndroidCrashLog {
namespace {

constexpr const char* kCrashFolderName = "Sicko Crash Logs";
constexpr const char* kDirectDownloadsDir = "/storage/emulated/0/Download/Sicko Crash Logs";
constexpr size_t kAltStackSize = 64 * 1024;
constexpr size_t kReportBufSize = 64 * 1024;
constexpr int kMaxBacktraceFrames = 48;
constexpr size_t kLogRingSlots = 32;
constexpr size_t kLogRingLineLen = 224;

// Pre-allocated static buffers (zero heap allocation inside signal handler)
alignas(16) uint8_t s_altStackMem[kAltStackSize];
char s_reportBuf[kReportBufSize];
char s_pendingDir[512] = {};
char s_deviceInfo[256] = {};

// Cached module base addresses
std::atomic<uintptr_t> s_baseSickoMenu { 0 };
std::atomic<uintptr_t> s_baseIl2cpp { 0 };
std::atomic<uintptr_t> s_baseUnity { 0 };

// Lock-free-ish ring buffer of recent log lines
char s_logRing[kLogRingSlots][kLogRingLineLen];
std::atomic<uint32_t> s_logRingWriteIdx { 0 };

std::atomic<bool> s_installed { false };
std::atomic<bool> s_inCrashHandler { false };

constexpr int kHandledSignals[] = {
    SIGSEGV,
    SIGABRT,
    SIGBUS,
    SIGFPE,
    SIGILL,
    SIGTRAP
};
struct sigaction s_prevActions[NSIG] = {};
std::terminate_handler s_prevTerminate = nullptr;

// ---- Async-signal-safe formatting helpers ----

struct SafeWriter {
    char* buf;
    size_t cap;
    size_t len;

    void PutChar(char c) {
        if (len + 1 < cap) {
            buf[len++] = c;
            buf[len] = '\0';
        }
    }

    void PutStr(const char* s) {
        if (!s) return;
        while (*s && len + 1 < cap) {
            buf[len++] = *s++;
        }
        buf[len] = '\0';
    }

    void PutStrN(const char* s, size_t n) {
        if (!s) return;
        for (size_t i = 0; i < n && s[i] && len + 1 < cap; ++i) {
            buf[len++] = s[i];
        }
        buf[len] = '\0';
    }

    void PutDec(int64_t val) {
        char tmp[32];
        int idx = 0;
        uint64_t uval;
        if (val < 0) {
            PutChar('-');
            uval = static_cast<uint64_t>(-(val + 1)) + 1ULL;
        } else {
            uval = static_cast<uint64_t>(val);
        }
        if (uval == 0) {
            PutChar('0');
            return;
        }
        while (uval > 0 && idx < 31) {
            tmp[idx++] = static_cast<char>('0' + (uval % 10));
            uval /= 10;
        }
        while (idx > 0) {
            PutChar(tmp[--idx]);
        }
    }

    void PutDecPad(int val, int width) {
        char tmp[16];
        int idx = 0;
        int v = val < 0 ? 0 : val;
        do {
            tmp[idx++] = static_cast<char>('0' + (v % 10));
            v /= 10;
        } while (v > 0 && idx < 15);
        while (idx < width) {
            PutChar('0');
            --width;
        }
        while (idx > 0) {
            PutChar(tmp[--idx]);
        }
    }

    void PutHex(uint64_t val, int minWidth = 1) {
        static constexpr char kHex[] = "0123456789abcdef";
        char tmp[20];
        int idx = 0;
        do {
            tmp[idx++] = kHex[val & 0xF];
            val >>= 4;
        } while (val > 0 && idx < 16);
        while (idx < minWidth) {
            PutChar('0');
            --minWidth;
        }
        while (idx > 0) {
            PutChar(tmp[--idx]);
        }
    }
};

// Async-signal-safe UTC timestamp decomposition (Howard Hinnant's civil-from-days algorithm)
void FormatUtcTimestamp(time_t epoch, char* outFilename, size_t fnCap, char* outReadable, size_t rdCap) {
    int64_t sec = static_cast<int64_t>(epoch);
    int64_t days = sec / 86400;
    int64_t rem = sec % 86400;
    if (rem < 0) { rem += 86400; --days; }

    int hour = static_cast<int>(rem / 3600);
    int minute = static_cast<int>((rem % 3600) / 60);
    int second = static_cast<int>(rem % 60);

    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    uint64_t doe = static_cast<uint64_t>(z - era * 146097);
    uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = static_cast<int64_t>(yoe) + era * 400;
    uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint64_t mp = (5 * doy + 2) / 153;
    int day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    int month = static_cast<int>(mp + (mp < 10 ? 3 : -9));
    if (month <= 2) ++y;

    SafeWriter fn { outFilename, fnCap, 0 };
    fn.PutStr("SickoCrash_");
    fn.PutDecPad(static_cast<int>(y), 4);
    fn.PutChar('-');
    fn.PutDecPad(month, 2);
    fn.PutChar('-');
    fn.PutDecPad(day, 2);
    fn.PutChar('_');
    fn.PutDecPad(hour, 2);
    fn.PutChar('-');
    fn.PutDecPad(minute, 2);
    fn.PutChar('-');
    fn.PutDecPad(second, 2);
    fn.PutStr(".txt");

    SafeWriter rd { outReadable, rdCap, 0 };
    rd.PutDecPad(static_cast<int>(y), 4);
    rd.PutChar('-');
    rd.PutDecPad(month, 2);
    rd.PutChar('-');
    rd.PutDecPad(day, 2);
    rd.PutChar(' ');
    rd.PutDecPad(hour, 2);
    rd.PutChar(':');
    rd.PutDecPad(minute, 2);
    rd.PutChar(':');
    rd.PutDecPad(second, 2);
    rd.PutStr(" UTC");
}

const char* SignalName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (Segmentation Fault)";
        case SIGABRT: return "SIGABRT (Abort)";
        case SIGBUS:  return "SIGBUS (Bus Error)";
        case SIGFPE:  return "SIGFPE (Floating Point Exception)";
        case SIGILL:  return "SIGILL (Illegal Instruction)";
        case SIGTRAP: return "SIGTRAP (Trace/Breakpoint Trap)";
        default:      return "UNKNOWN_SIGNAL";
    }
}

const char* BasenamePtr(const char* path) {
    if (!path) return "<unknown>";
    const char* lastSlash = path;
    for (const char* p = path; *p; ++p) {
        if (*p == '/') lastSlash = p + 1;
    }
    return lastSlash;
}

struct BacktraceState {
    uintptr_t frames[kMaxBacktraceFrames];
    int count;
};

_Unwind_Reason_Code UnwindCallback(struct _Unwind_Context* ctx, void* arg) {
    auto* st = static_cast<BacktraceState*>(arg);
    if (st->count >= kMaxBacktraceFrames) return _URC_END_OF_STACK;
    uintptr_t pc = _Unwind_GetIP(ctx);
    if (pc != 0) {
        st->frames[st->count++] = pc;
    }
    return _URC_NO_REASON;
}

bool WriteAllToFile(const char* fullPath, const char* data, size_t len) {
    int fd = open(fullPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;

    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n <= 0) break;
        written += static_cast<size_t>(n);
    }
    fsync(fd);
    close(fd);
    return written == len;
}

uintptr_t FindLibraryBase(const char* libName) {
    void* handle = dlopen(libName, RTLD_NOW | RTLD_NOLOAD);
    if (!handle) return 0;
    // Try common symbols or fallback via /proc/self/maps
    Dl_info info {};
    void* sym = dlsym(handle, "il2cpp_domain_get");
    if (!sym) sym = dlsym(handle, "JNI_OnLoad");
    if (!sym) sym = dlsym(handle, "UnityMain");
    if (sym && dladdr(sym, &info) && info.dli_fbase) {
        return reinterpret_cast<uintptr_t>(info.dli_fbase);
    }
    return 0;
}

void WriteCrashReport(const char* crashKind, int sig, siginfo_t* info, void* ucontextPtr, const char* extraReason) {
    char filename[64] = {};
    char timestampStr[64] = {};
    FormatUtcTimestamp(time(nullptr), filename, sizeof(filename), timestampStr, sizeof(timestampStr));

    char threadName[32] = {};
    prctl(PR_GET_NAME, reinterpret_cast<unsigned long>(threadName), 0, 0, 0);
    threadName[31] = '\0';

    SafeWriter w { s_reportBuf, sizeof(s_reportBuf), 0 };
    w.PutStr("==============================================\n");
    w.PutStr("        SickoMenu Android Crash Report        \n");
    w.PutStr("==============================================\n");
    w.PutStr("Time:        "); w.PutStr(timestampStr); w.PutChar('\n');
    w.PutStr("Device:      "); w.PutStr(s_deviceInfo[0] ? s_deviceInfo : "Unknown Android Device"); w.PutChar('\n');
    w.PutStr("PID / TID:   "); w.PutDec(getpid()); w.PutStr(" / "); w.PutDec(gettid()); w.PutChar('\n');
    w.PutStr("Thread:      "); w.PutStr(threadName[0] ? threadName : "<unnamed>"); w.PutChar('\n');
    w.PutStr("Crash Type:  "); w.PutStr(crashKind); w.PutChar('\n');

    if (sig > 0) {
        w.PutStr("Signal:      "); w.PutStr(SignalName(sig)); w.PutStr(" ("); w.PutDec(sig); w.PutStr(")\n");
        if (info) {
            w.PutStr("Signal Code: "); w.PutDec(info->si_code); w.PutChar('\n');
            w.PutStr("Fault Addr:  0x"); w.PutHex(reinterpret_cast<uintptr_t>(info->si_addr), 16); w.PutChar('\n');
        }
    }
    if (extraReason && extraReason[0]) {
        w.PutStr("Details:     "); w.PutStr(extraReason); w.PutChar('\n');
    }

    w.PutStr("\n--- Module Base Addresses ---\n");
    w.PutStr("libSickoMenu.so : 0x"); w.PutHex(s_baseSickoMenu.load(std::memory_order_relaxed), 16); w.PutChar('\n');
    w.PutStr("libil2cpp.so    : 0x"); w.PutHex(s_baseIl2cpp.load(std::memory_order_relaxed), 16); w.PutChar('\n');
    w.PutStr("libunity.so     : 0x"); w.PutHex(s_baseUnity.load(std::memory_order_relaxed), 16); w.PutChar('\n');

#if defined(__aarch64__)
    if (ucontextPtr) {
        auto* uc = static_cast<ucontext_t*>(ucontextPtr);
        const auto& mc = uc->uc_mcontext;
        w.PutStr("\n--- ARM64 Registers ---\n");
        w.PutStr("pc     = 0x"); w.PutHex(mc.pc, 16);
        w.PutStr("  lr(x30)= 0x"); w.PutHex(mc.regs[30], 16); w.PutChar('\n');
        w.PutStr("sp     = 0x"); w.PutHex(mc.sp, 16);
        w.PutStr("  pstate = 0x"); w.PutHex(mc.pstate, 16); w.PutChar('\n');
        w.PutStr("fault  = 0x"); w.PutHex(mc.fault_address, 16); w.PutChar('\n');

        for (int i = 0; i < 30; i += 2) {
            w.PutStr("x"); w.PutDecPad(i, 2); w.PutStr("    = 0x"); w.PutHex(mc.regs[i], 16);
            w.PutStr("  x"); w.PutDecPad(i + 1, 2); w.PutStr("    = 0x"); w.PutHex(mc.regs[i + 1], 16);
            w.PutChar('\n');
        }
    }
#endif

    w.PutStr("\n--- Native Backtrace ---\n");
    BacktraceState bt {};
    _Unwind_Backtrace(UnwindCallback, &bt);

    for (int i = 0; i < bt.count; ++i) {
        uintptr_t pc = bt.frames[i];
        Dl_info dli {};
        w.PutStr("  #"); w.PutDecPad(i, 2);
        if (dladdr(reinterpret_cast<void*>(pc), &dli) && dli.dli_fbase) {
            uintptr_t base = reinterpret_cast<uintptr_t>(dli.dli_fbase);
            uintptr_t rel = pc >= base ? (pc - base) : 0;
            w.PutStr(" pc 0x"); w.PutHex(rel, 16);
            w.PutStr("  "); w.PutStr(BasenamePtr(dli.dli_fname));
            if (dli.dli_sname) {
                uintptr_t symAddr = reinterpret_cast<uintptr_t>(dli.dli_saddr);
                uintptr_t symOff = pc >= symAddr ? (pc - symAddr) : 0;
                w.PutStr(" ("); w.PutStr(dli.dli_sname); w.PutStr("+0x"); w.PutHex(symOff, 1); w.PutChar(')');
            }
            w.PutStr(" [abs=0x"); w.PutHex(pc, 16); w.PutStr("]\n");
        } else {
            w.PutStr(" pc 0x"); w.PutHex(pc, 16); w.PutStr("  <unknown>\n");
        }
    }

    w.PutStr("\n--- Recent SickoMenu Logs ---\n");
    uint32_t totalWritten = s_logRingWriteIdx.load(std::memory_order_relaxed);
    uint32_t count = totalWritten < kLogRingSlots ? totalWritten : static_cast<uint32_t>(kLogRingSlots);
    uint32_t start = totalWritten - count;
    for (uint32_t i = 0; i < count; ++i) {
        const char* line = s_logRing[(start + i) % kLogRingSlots];
        if (line[0]) {
            w.PutStr(line);
            size_t l = strlen(line);
            if (l == 0 || line[l - 1] != '\n') w.PutChar('\n');
        }
    }
    w.PutStr("\n=== End of Crash Report ===\n");

    // 1. Try writing directly to /storage/emulated/0/Download/Sicko Crash Logs/
    //    (succeeds immediately on Android <= 9 or rooted/all-files-access devices)
    mkdir(kDirectDownloadsDir, 0775);
    char directPath[640] = {};
    SafeWriter dp { directPath, sizeof(directPath), 0 };
    dp.PutStr(kDirectDownloadsDir);
    dp.PutChar('/');
    dp.PutStr(filename);

    bool wroteDirect = WriteAllToFile(directPath, w.buf, w.len);

    // 2. If direct Downloads write failed (Scoped Storage on Android 10-16),
    //    stage into app private storage so next launch exports it to Downloads/Sicko Crash Logs via MediaStore.
    if (!wroteDirect && s_pendingDir[0]) {
        mkdir(s_pendingDir, 0755);
        char stagedPath[640] = {};
        SafeWriter sp { stagedPath, sizeof(stagedPath), 0 };
        sp.PutStr(s_pendingDir);
        sp.PutChar('/');
        sp.PutStr(filename);
        WriteAllToFile(stagedPath, w.buf, w.len);
    }

    __android_log_write(ANDROID_LOG_FATAL, "SickoMenu",
        wroteDirect
            ? "CRASH DETECTED! Saved crash log directly to Downloads/Sicko Crash Logs."
            : "CRASH DETECTED! Staged crash log; will export to Downloads/Sicko Crash Logs on next launch.");
}

void SignalHandler(int sig, siginfo_t* info, void* ucontextPtr) {
    bool expected = false;
    if (s_inCrashHandler.compare_exchange_strong(expected, true)) {
        WriteCrashReport("Native Signal", sig, info, ucontextPtr, nullptr);
    }

    // Restore previous handler and re-raise so Android debuggerd/tombstoned finishes cleanly
    if (sig >= 0 && sig < NSIG) {
        sigaction(sig, &s_prevActions[sig], nullptr);
    } else {
        signal(sig, SIG_DFL);
    }
    raise(sig);
}

void TerminateHandler() {
    bool expected = false;
    if (s_inCrashHandler.compare_exchange_strong(expected, true)) {
        const char* whatMsg = "Unknown C++ exception";
        try {
            auto eptr = std::current_exception();
            if (eptr) std::rethrow_exception(eptr);
        } catch (const std::exception& e) {
            whatMsg = e.what();
        } catch (...) {
            whatMsg = "Non-std::exception thrown";
        }
        WriteCrashReport("C++ std::terminate", 0, nullptr, nullptr, whatMsg);
    }

    if (s_prevTerminate) {
        s_prevTerminate();
    }
    abort();
}

void CacheDeviceInfo() {
    char brand[PROP_VALUE_MAX] = {};
    char model[PROP_VALUE_MAX] = {};
    char release[PROP_VALUE_MAX] = {};
    char sdk[PROP_VALUE_MAX] = {};
    char abi[PROP_VALUE_MAX] = {};

    __system_property_get("ro.product.manufacturer", brand);
    __system_property_get("ro.product.model", model);
    __system_property_get("ro.build.version.release", release);
    __system_property_get("ro.build.version.sdk", sdk);
    __system_property_get("ro.product.cpu.abi", abi);

    SafeWriter w { s_deviceInfo, sizeof(s_deviceInfo), 0 };
    w.PutStr(brand[0] ? brand : "Unknown");
    w.PutChar(' ');
    w.PutStr(model[0] ? model : "Device");
    w.PutStr(" | Android ");
    w.PutStr(release[0] ? release : "?");
    w.PutStr(" (API ");
    w.PutStr(sdk[0] ? sdk : "?");
    w.PutStr(") | ");
    w.PutStr(abi[0] ? abi : "arm64-v8a");
}

bool ExportViaMediaStore(JNIEnv* env, const std::string& filename, const std::string& content) {
    if (!env) return false;

    auto clearEx = [&]() -> bool {
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            return true;
        }
        return false;
    };

    // Check Build.VERSION.SDK_INT >= 29 (MediaStore.Downloads + RELATIVE_PATH)
    jclass buildVerCls = env->FindClass("android/os/Build$VERSION");
    if (clearEx() || !buildVerCls) return false;
    jfieldID sdkFid = env->GetStaticFieldID(buildVerCls, "SDK_INT", "I");
    int sdkInt = sdkFid ? env->GetStaticIntField(buildVerCls, sdkFid) : 0;
    env->DeleteLocalRef(buildVerCls);
    if (clearEx() || sdkInt < 29) return false;

    // Get Application context via ActivityThread.currentApplication()
    jclass atCls = env->FindClass("android/app/ActivityThread");
    if (clearEx() || !atCls) return false;
    jmethodID curAppMid = env->GetStaticMethodID(atCls, "currentApplication", "()Landroid/app/Application;");
    jobject appObj = curAppMid ? env->CallStaticObjectMethod(atCls, curAppMid) : nullptr;
    env->DeleteLocalRef(atCls);
    if (clearEx() || !appObj) return false;

    // ContentResolver resolver = app.getContentResolver();
    jclass ctxCls = env->FindClass("android/content/Context");
    jmethodID getCrMid = ctxCls ? env->GetMethodID(ctxCls, "getContentResolver", "()Landroid/content/ContentResolver;") : nullptr;
    jobject resolverObj = (appObj && getCrMid) ? env->CallObjectMethod(appObj, getCrMid) : nullptr;
    if (ctxCls) env->DeleteLocalRef(ctxCls);
    env->DeleteLocalRef(appObj);
    if (clearEx() || !resolverObj) return false;

    // Uri downloadsUri = Uri.parse("content://media/external/downloads");
    jclass uriCls = env->FindClass("android/net/Uri");
    jmethodID parseMid = uriCls ? env->GetStaticMethodID(uriCls, "parse", "(Ljava/lang/String;)Landroid/net/Uri;") : nullptr;
    jstring uriStr = env->NewStringUTF("content://media/external/downloads");
    jobject downloadsUri = (uriCls && parseMid && uriStr) ? env->CallStaticObjectMethod(uriCls, parseMid, uriStr) : nullptr;
    if (uriStr) env->DeleteLocalRef(uriStr);
    if (uriCls) env->DeleteLocalRef(uriCls);
    if (clearEx() || !downloadsUri) {
        env->DeleteLocalRef(resolverObj);
        return false;
    }

    // ContentValues values = new ContentValues();
    jclass cvCls = env->FindClass("android/content/ContentValues");
    jmethodID cvCtor = cvCls ? env->GetMethodID(cvCls, "<init>", "()V") : nullptr;
    jmethodID cvPutStr = cvCls ? env->GetMethodID(cvCls, "put", "(Ljava/lang/String;Ljava/lang/String;)V") : nullptr;
    jobject cvObj = (cvCls && cvCtor) ? env->NewObject(cvCls, cvCtor) : nullptr;
    if (clearEx() || !cvObj || !cvPutStr) {
        if (cvCls) env->DeleteLocalRef(cvCls);
        if (cvObj) env->DeleteLocalRef(cvObj);
        env->DeleteLocalRef(downloadsUri);
        env->DeleteLocalRef(resolverObj);
        return false;
    }

    auto putCV = [&](const char* k, const char* v) {
        jstring jk = env->NewStringUTF(k);
        jstring jv = env->NewStringUTF(v);
        if (jk && jv) env->CallVoidMethod(cvObj, cvPutStr, jk, jv);
        if (jk) env->DeleteLocalRef(jk);
        if (jv) env->DeleteLocalRef(jv);
    };
    putCV("_display_name", filename.c_str());
    putCV("mime_type", "text/plain");
    putCV("relative_path", "Download/Sicko Crash Logs");
    env->DeleteLocalRef(cvCls);
    if (clearEx()) {
        env->DeleteLocalRef(cvObj);
        env->DeleteLocalRef(downloadsUri);
        env->DeleteLocalRef(resolverObj);
        return false;
    }

    // Uri itemUri = resolver.insert(downloadsUri, values);
    jclass crCls = env->FindClass("android/content/ContentResolver");
    jmethodID insertMid = crCls ? env->GetMethodID(crCls, "insert", "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;") : nullptr;
    jmethodID openOutMid = crCls ? env->GetMethodID(crCls, "openOutputStream", "(Landroid/net/Uri;)Ljava/io/OutputStream;") : nullptr;
    jobject itemUri = (crCls && insertMid) ? env->CallObjectMethod(resolverObj, insertMid, downloadsUri, cvObj) : nullptr;
    env->DeleteLocalRef(cvObj);
    env->DeleteLocalRef(downloadsUri);
    if (clearEx() || !itemUri || !openOutMid) {
        if (itemUri) env->DeleteLocalRef(itemUri);
        if (crCls) env->DeleteLocalRef(crCls);
        env->DeleteLocalRef(resolverObj);
        return false;
    }

    // OutputStream out = resolver.openOutputStream(itemUri);
    jobject outStream = env->CallObjectMethod(resolverObj, openOutMid, itemUri);
    env->DeleteLocalRef(itemUri);
    if (crCls) env->DeleteLocalRef(crCls);
    env->DeleteLocalRef(resolverObj);
    if (clearEx() || !outStream) {
        if (outStream) env->DeleteLocalRef(outStream);
        return false;
    }

    bool ok = false;
    jclass osCls = env->FindClass("java/io/OutputStream");
    jmethodID writeMid = osCls ? env->GetMethodID(osCls, "write", "([B)V") : nullptr;
    jmethodID flushMid = osCls ? env->GetMethodID(osCls, "flush", "()V") : nullptr;
    jmethodID closeMid = osCls ? env->GetMethodID(osCls, "close", "()V") : nullptr;

    if (writeMid && closeMid) {
        jbyteArray arr = env->NewByteArray(static_cast<jsize>(content.size()));
        if (arr && !clearEx()) {
            env->SetByteArrayRegion(arr, 0, static_cast<jsize>(content.size()),
                reinterpret_cast<const jbyte*>(content.data()));
            env->CallVoidMethod(outStream, writeMid, arr);
            if (!clearEx()) {
                if (flushMid) {
                    env->CallVoidMethod(outStream, flushMid);
                    clearEx();
                }
                ok = true;
            }
            env->DeleteLocalRef(arr);
        }
        env->CallVoidMethod(outStream, closeMid);
        clearEx();
    }

    if (osCls) env->DeleteLocalRef(osCls);
    env->DeleteLocalRef(outStream);
    return ok;
}

} // namespace

void RefreshModuleBases() {
    // Own library base via dladdr of our own function
    Dl_info selfInfo {};
    if (dladdr(reinterpret_cast<void*>(&RefreshModuleBases), &selfInfo) && selfInfo.dli_fbase) {
        s_baseSickoMenu.store(reinterpret_cast<uintptr_t>(selfInfo.dli_fbase), std::memory_order_relaxed);
    }
    if (auto b = FindLibraryBase("libil2cpp.so")) {
        s_baseIl2cpp.store(b, std::memory_order_relaxed);
    }
    if (auto b = FindLibraryBase("libunity.so")) {
        s_baseUnity.store(b, std::memory_order_relaxed);
    }
}

void RecordLogLine(const char* line, size_t len) {
    if (!line || len == 0) return;
    uint32_t slot = s_logRingWriteIdx.fetch_add(1, std::memory_order_relaxed) % kLogRingSlots;
    size_t copyLen = len < (kLogRingLineLen - 1) ? len : (kLogRingLineLen - 1);
    memcpy(s_logRing[slot], line, copyLen);
    s_logRing[slot][copyLen] = '\0';
}

void Install() {
    bool expected = false;
    if (!s_installed.compare_exchange_strong(expected, true)) {
        return;
    }

    CacheDeviceInfo();
    RefreshModuleBases();

    // Prepare app-private staging directory for Scoped Storage fallback
    const char* appDir = Android_GetAppDataDir();
    if (appDir && appDir[0]) {
        SafeWriter w { s_pendingDir, sizeof(s_pendingDir), 0 };
        w.PutStr(appDir);
        w.PutStr("/SickoMenu/pending_crash_logs");
        mkdir(s_pendingDir, 0755);
    }

    // Install alternate signal stack so stack overflows can still be caught
    stack_t ss {};
    ss.ss_sp = s_altStackMem;
    ss.ss_size = sizeof(s_altStackMem);
    ss.ss_flags = 0;
    sigaltstack(&ss, nullptr);

    struct sigaction sa {};
    sa.sa_sigaction = SignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;

    for (int sig : kHandledSignals) {
        sigaction(sig, &sa, &s_prevActions[sig]);
    }

    s_prevTerminate = std::set_terminate(TerminateHandler);

    __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
        "Crash handler installed (folder: Download/%s, staging: %s)",
        kCrashFolderName, s_pendingDir);
}

int FlushPendingToDownloads() {
    if (!s_pendingDir[0]) return 0;

    std::error_code ec;
    if (!std::filesystem::exists(s_pendingDir, ec)) return 0;

    std::vector<std::filesystem::path> pendingFiles;
    for (const auto& entry : std::filesystem::directory_iterator(s_pendingDir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".txt") {
            pendingFiles.push_back(entry.path());
        }
    }
    if (pendingFiles.empty()) return 0;

    JNIEnv* env = nullptr;
    bool didAttach = false;
    if (g_androidJvm) {
        jint st = g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (st == JNI_EDETACHED) {
            if (g_androidJvm->AttachCurrentThread(&env, nullptr) == JNI_OK) {
                didAttach = true;
            }
        }
    }

    int exportedCount = 0;
    for (const auto& filePath : pendingFiles) {
        std::ifstream in(filePath, std::ios::binary);
        if (!in.is_open()) continue;
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        if (content.empty()) {
            std::filesystem::remove(filePath, ec);
            continue;
        }

        std::string filename = filePath.filename().string();
        bool exported = false;

        // Try MediaStore.Downloads first (works without storage permissions on Android 10-16)
        if (env) {
            exported = ExportViaMediaStore(env, filename, content);
        }

        // Fallback to direct Downloads path (Android <= 9)
        if (!exported) {
            mkdir(kDirectDownloadsDir, 0775);
            std::string directTarget = std::string(kDirectDownloadsDir) + "/" + filename;
            exported = WriteAllToFile(directTarget.c_str(), content.data(), content.size());
        }

        if (exported) {
            std::filesystem::remove(filePath, ec);
            ++exportedCount;
            __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
                "Exported crash log to Download/%s/%s", kCrashFolderName, filename.c_str());
        } else {
            __android_log_print(ANDROID_LOG_WARN, "SickoMenu",
                "Failed to export pending crash log %s (will retry next launch)", filename.c_str());
        }
    }

    if (didAttach && g_androidJvm) {
        g_androidJvm->DetachCurrentThread();
    }

    return exportedCount;
}

} // namespace AndroidCrashLog

#endif // __ANDROID__
