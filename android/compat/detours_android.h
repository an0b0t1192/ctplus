#pragma once

#ifdef __ANDROID__

#include "win32_compat.h"

// Microsoft Detours-compatible transaction API backed by ARM64/ARM32 inline hooking
LONG DetourTransactionBegin();
LONG DetourUpdateThread(HANDLE hThread);
LONG DetourAttach(PVOID* ppPointer, PVOID pDetour);
LONG DetourDetach(PVOID* ppPointer, PVOID pDetour);
LONG DetourTransactionCommit();
LONG DetourTransactionAbort();

#endif // __ANDROID__
