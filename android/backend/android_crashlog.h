#pragma once

#ifdef __ANDROID__

#include <cstddef>

namespace AndroidCrashLog {

// Installs POSIX signal handlers (SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGTRAP),
// alternate signal stack, and std::terminate handler. Safe to call multiple times.
void Install();

// Updates cached module base addresses (call after libil2cpp.so is loaded).
void RefreshModuleBases();

// Records a recent SickoMenu log line into a fixed ring buffer included in crash reports.
void RecordLogLine(const char* line, size_t len);

// Exports any pending crash logs from app private storage into:
//   Downloads/Sicko Crash Logs/
// via Android MediaStore.Downloads (Android 10+) or direct filesystem (Android <= 9).
// Returns the number of crash logs exported.
int FlushPendingToDownloads();

} // namespace AndroidCrashLog

#endif // __ANDROID__
