#ifdef __ANDROID__

#include "win32_compat.h"
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <string>
#include <fstream>
#include <sys/stat.h>

namespace {

enum class SyncHandleType {
    Semaphore,
    Event
};

struct SyncHandle {
    SyncHandleType type;
    std::mutex mtx;
    std::condition_variable cv;
    LONG count = 0;
    LONG maxCount = 1;
    bool manualReset = false;
    bool signaled = false;
};

} // namespace

HANDLE CreateSemaphore(void*, LONG lInitialCount, LONG lMaximumCount, const char*) {
    auto* h = new SyncHandle();
    h->type = SyncHandleType::Semaphore;
    h->count = lInitialCount;
    h->maxCount = lMaximumCount;
    return static_cast<HANDLE>(h);
}

BOOL ReleaseSemaphore(HANDLE hSemaphore, LONG lReleaseCount, LONG* lpPreviousCount) {
    if (!hSemaphore || lReleaseCount <= 0) return FALSE;
    auto* h = static_cast<SyncHandle*>(hSemaphore);
    std::lock_guard<std::mutex> lock(h->mtx);
    if (lpPreviousCount) *lpPreviousCount = h->count;
    if (h->count + lReleaseCount > h->maxCount) {
        h->count = h->maxCount;
    } else {
        h->count += lReleaseCount;
    }
    for (LONG i = 0; i < lReleaseCount; ++i) {
        h->cv.notify_one();
    }
    return TRUE;
}

HANDLE CreateEvent(void*, BOOL bManualReset, BOOL bInitialState, const char*) {
    auto* h = new SyncHandle();
    h->type = SyncHandleType::Event;
    h->manualReset = (bManualReset != FALSE);
    h->signaled = (bInitialState != FALSE);
    return static_cast<HANDLE>(h);
}

BOOL SetEvent(HANDLE hEvent) {
    if (!hEvent) return FALSE;
    auto* h = static_cast<SyncHandle*>(hEvent);
    std::lock_guard<std::mutex> lock(h->mtx);
    h->signaled = true;
    if (h->manualReset)
        h->cv.notify_all();
    else
        h->cv.notify_one();
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds) {
    if (!hHandle) return WAIT_FAILED;
    auto* h = static_cast<SyncHandle*>(hHandle);
    std::unique_lock<std::mutex> lock(h->mtx);

    auto predicate = [&]() -> bool {
        if (h->type == SyncHandleType::Semaphore) {
            return h->count > 0;
        }
        return h->signaled;
    };

    if (dwMilliseconds == INFINITE) {
        h->cv.wait(lock, predicate);
    } else {
        if (!h->cv.wait_for(lock, std::chrono::milliseconds(dwMilliseconds), predicate)) {
            return WAIT_TIMEOUT;
        }
    }

    if (h->type == SyncHandleType::Semaphore) {
        --h->count;
    } else if (!h->manualReset) {
        h->signaled = false;
    }
    return WAIT_OBJECT_0;
}

BOOL CloseHandle(HANDLE hObject) {
    if (!hObject) return FALSE;
    delete static_cast<SyncHandle*>(hObject);
    return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency) {
    if (!lpFrequency) return FALSE;
    lpFrequency->QuadPart = 1000000000LL; // nanoseconds
    return TRUE;
}

BOOL QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount) {
    if (!lpPerformanceCount) return FALSE;
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    lpPerformanceCount->QuadPart = static_cast<LONGLONG>(ts.tv_sec) * 1000000000LL + static_cast<LONGLONG>(ts.tv_nsec);
    return TRUE;
}

int MessageBoxA(HWND, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    int prio = ANDROID_LOG_INFO;
    if (uType & MB_ICONERROR) prio = ANDROID_LOG_ERROR;
    else if (uType & MB_ICONWARNING) prio = ANDROID_LOG_WARN;
    __android_log_print(prio, lpCaption ? lpCaption : "SickoMenu", "%s", lpText ? lpText : "");
    return IDOK;
}

int MessageBoxW(HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType) {
    std::string text;
    std::string caption;
    if (lpText) {
        for (const wchar_t* p = lpText; *p; ++p) {
            text.push_back(*p < 128 ? static_cast<char>(*p) : '?');
        }
    }
    if (lpCaption) {
        for (const wchar_t* p = lpCaption; *p; ++p) {
            caption.push_back(*p < 128 ? static_cast<char>(*p) : '?');
        }
    }
    return MessageBoxA(hWnd, text.c_str(), caption.empty() ? "SickoMenu" : caption.c_str(), uType);
}

const char* Android_GetAppDataDir() {
    static std::string s_dir;
    if (!s_dir.empty()) return s_dir.c_str();

    std::string pkgName = "com.innersloth.spacemafia";
    std::ifstream cmdline("/proc/self/cmdline", std::ios::binary);
    if (cmdline.is_open()) {
        std::string line;
        std::getline(cmdline, line, '\0');
        if (!line.empty()) {
            // Strip any ":process" suffix
            auto colon = line.find(':');
            if (colon != std::string::npos) line = line.substr(0, colon);
            pkgName = line;
        }
    }

    s_dir = "/data/data/" + pkgName + "/files";
    mkdir(s_dir.c_str(), 0755);
    std::string sickoDir = s_dir + "/SickoMenu";
    mkdir(sickoDir.c_str(), 0755);
    std::string cfgDir = sickoDir + "/sicko-config";
    mkdir(cfgDir.c_str(), 0755);
    return s_dir.c_str();
}

#endif // __ANDROID__
