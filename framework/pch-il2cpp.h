#pragma once
#ifdef __ANDROID__
#include "win32_compat.h"
#endif
#include "il2cpp-appdata.h"
#ifndef __ANDROID__
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

using namespace app;