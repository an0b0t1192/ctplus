#ifdef __ANDROID__

#include "pch-il2cpp.h"
#include "main.h"
#include "android_crashlog.h"
#include <jni.h>
#include <dlfcn.h>
#include <thread>
#include <chrono>
#include <atomic>
#include <android/log.h>

namespace {

std::atomic<bool> g_started { false };

void AndroidInitThread() {
    __android_log_print(ANDROID_LOG_INFO, "SickoMenu", "Waiting for libil2cpp.so to load...");

    void* il2cppHandle = nullptr;
    for (int attempt = 0; attempt < 300; ++attempt) { // wait up to ~30 seconds
        il2cppHandle = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
        if (il2cppHandle && dlsym(il2cppHandle, "il2cpp_domain_get") != nullptr) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (!il2cppHandle) {
        __android_log_print(ANDROID_LOG_ERROR, "SickoMenu", "Timed out waiting for libil2cpp.so!");
        return;
    }

    // Give Unity / IL2CPP time to finish il2cpp_init() before calling into IL2CPP APIs
    std::this_thread::sleep_for(std::chrono::seconds(4));

    // Refresh cached module base addresses (now that libil2cpp.so / libunity.so are loaded)
    // and export any pending crash logs from a previous crash into Downloads/Sicko Crash Logs
    AndroidCrashLog::RefreshModuleBases();
    AndroidCrashLog::FlushPendingToDownloads();

    __android_log_print(ANDROID_LOG_INFO, "SickoMenu", "libil2cpp.so detected (%p), starting SickoMenu...", il2cppHandle);

    Run(il2cppHandle);
}

} // namespace

void StartSickoMenuOnce() {
    AndroidCrashLog::Install();
    bool expected = false;
    if (g_started.compare_exchange_strong(expected, true)) {
        std::thread(AndroidInitThread).detach();
    }
}

JavaVM* g_androidJvm = nullptr;
jclass g_activityClass = nullptr;
jmethodID g_showKeyboardMid = nullptr;
jmethodID g_openUrlMid = nullptr;
jmethodID g_getClipboardTextMid = nullptr;
jmethodID g_restartAppMid = nullptr;

jclass g_microGClass = nullptr;
jmethodID g_microGIsInstalledMid = nullptr;
jmethodID g_microGGetPkgMid = nullptr;
jmethodID g_microGOpenAppMid = nullptr;
jmethodID g_microGFetchTokenMid = nullptr;
jmethodID g_microGGetEmailMid = nullptr;
jmethodID g_microGGetErrorMid = nullptr;

// Entry point for runtime injection (Zygisk, Frida, dlopen, LD_PRELOAD)
__attribute__((constructor))
static void SickoMenu_OnLoad() {
    std::thread([]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (g_androidJvm == nullptr) {
            StartSickoMenuOnce();
        }
    }).detach();
}

// Entry point for Java/Smali APK injection (System.loadLibrary("SickoMenu"))
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_androidJvm = vm;
    JNIEnv* env = nullptr;
    if (vm && vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK && env) {
        jclass localCls = env->FindClass("com/innersloth/spacemafia/EosUnityPlayerActivity");
        if (localCls) {
            g_activityClass = reinterpret_cast<jclass>(env->NewGlobalRef(localCls));
            g_showKeyboardMid = env->GetStaticMethodID(g_activityClass, "showKeyboard", "(Z)V");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_openUrlMid = env->GetStaticMethodID(g_activityClass, "openUrl", "(Ljava/lang/String;)V");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_getClipboardTextMid = env->GetStaticMethodID(g_activityClass, "getClipboardText", "()Ljava/lang/String;");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_restartAppMid = env->GetStaticMethodID(g_activityClass, "restartApp", "()V");
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteLocalRef(localCls);
            __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
                                "JNI_OnLoad cached EosUnityPlayerActivity=%p showKeyboard=%p openUrl=%p clipboard=%p restart=%p",
                                g_activityClass, g_showKeyboardMid, g_openUrlMid, g_getClipboardTextMid, g_restartAppMid);
        } else {
            __android_log_print(ANDROID_LOG_WARN, "SickoMenu", "JNI_OnLoad: EosUnityPlayerActivity not found");
        }
        if (env->ExceptionCheck()) env->ExceptionClear();

        jclass mgCls = env->FindClass("com/sickomenu/MicroGAuth");
        if (mgCls) {
            g_microGClass = reinterpret_cast<jclass>(env->NewGlobalRef(mgCls));
            g_microGIsInstalledMid = env->GetStaticMethodID(g_microGClass, "isMicroGInstalled", "()Z");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_microGGetPkgMid = env->GetStaticMethodID(g_microGClass, "getDetectedMicroGPackage", "()Ljava/lang/String;");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_microGOpenAppMid = env->GetStaticMethodID(g_microGClass, "openMicroGApp", "()Z");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_microGFetchTokenMid = env->GetStaticMethodID(g_microGClass, "fetchGoogleIdToken", "(Z)Ljava/lang/String;");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_microGGetEmailMid = env->GetStaticMethodID(g_microGClass, "getLastEmail", "()Ljava/lang/String;");
            if (env->ExceptionCheck()) env->ExceptionClear();
            g_microGGetErrorMid = env->GetStaticMethodID(g_microGClass, "getLastError", "()Ljava/lang/String;");
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteLocalRef(mgCls);
            __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
                                "JNI_OnLoad cached MicroGAuth=%p fetchToken=%p",
                                g_microGClass, g_microGFetchTokenMid);
        } else {
            __android_log_print(ANDROID_LOG_WARN, "SickoMenu", "JNI_OnLoad: com/sickomenu/MicroGAuth not found");
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    StartSickoMenuOnce();
    return JNI_VERSION_1_6;
}

#endif // __ANDROID__
