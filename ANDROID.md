# SickoMenu Android Compatibility Layer

This repository adds a native **Android compatibility layer** on top of [g0aty/SickoMenu](https://github.com/g0aty/SickoMenu) so the mod menu can be cross-compiled into a native Android shared library (`libSickoMenu.so`) while keeping the original Windows PC `.dll` build (`SickoMenu.sln`) intact.

---

## What the Compatibility Layer Provides

| PC / Windows Component | Android Replacement | Location |
|---|---|---|
| `Windows.h` / Win32 APIs / MSVC CRT | POSIX/Android Win32 shim (semaphores, events, QPC, logcat `MessageBox`, `sprintf_s`/`strncpy_s`/`localtime_s`/`gmtime_s`) | `android/compat/win32_compat.h`, `android/compat/win32_compat.cpp` |
| Microsoft Detours (`detours.h`) | Detours-compatible API backed by an **ARM64 (`arm64-v8a`) & ARM32 (`armeabi-v7a`) inline hooking engine** with PC-relative instruction relocation | `android/compat/detours_android.h`, `android/compat/detours_android.cpp` |
| `GameAssembly.dll` (`GetModuleHandleW` / `GetProcAddress`) | `libil2cpp.so` (`dlopen` / `dlsym`) | `framework/il2cpp-init.cpp` |
| DirectX 11 (`IDXGISwapChain::Present` + `imgui_impl_dx11`) | **OpenGL ES 3.0** (`eglSwapBuffers` hook + `imgui_impl_opengl3`) | `android/backend/android_opengl.cpp`, `android/backend/imgui_impl_opengl3.cpp` |
| Win32 `WndProc` / Keyboard | **Touch input bridge** (polls `UnityEngine.Input` automatically + optional JNI `MotionEvent` bridge + draggable floating `SickoMenu` toggle button) | `android/backend/android_input.cpp` |
| `.rc` Embedded PNG Resources | CMake-generated C++ byte arrays uploaded as OpenGL ES 2D textures | `android/cmake/embed_resources.cmake`, `user/resources.cpp` |
| `DllMain` / `version.dll` proxy | `__attribute__((constructor))` + `JNI_OnLoad` waiting thread | `android/android_main.cpp` |
| Local directory config & logs | App sandbox directory `/data/data/<package>/files/SickoMenu/` + Android `logcat` | `user/utility.cpp`, `user/logger.cpp` |

---

## Building `libSickoMenu.so`

### Prerequisites
- **Android NDK** (tested with NDK `29.0.14206865`, Clang 21, API 26+)
- **CMake** 3.22+
- **Ninja**

### Quick Build (Windows PowerShell)
```powershell
# Build 64-bit ARM (recommended for modern Android devices)
.\build_android.ps1 -Abi arm64-v8a -BuildType Release

# Build 32-bit ARM (for older 32-bit Among Us APKs)
.\build_android.ps1 -Abi armeabi-v7a -BuildType Release
```

Output binary:
- `build-android/arm64-v8a/libSickoMenu.so`

### Manual CMake Build (Linux / macOS / Windows)
```bash
cmake -S . -B build-android/arm64-v8a -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-26 \
  -DANDROID_STL=c++_static \
  -DCMAKE_BUILD_TYPE=Release

cmake --build build-android/arm64-v8a --parallel
```

---

## Loading on Android

`libSickoMenu.so` supports both **APK injection** and **runtime injection**:

### Option 1: APK Injection (No Root)
1. Decompile your matching Among Us APK (e.g. with `apktool`).
2. Copy `libSickoMenu.so` into `lib/arm64-v8a/libSickoMenu.so` (matching the APK's ABI).
3. In the main Unity Activity smali (`UnityPlayerActivity.smali`), load the library in `onCreate`:
   ```smali
   const-string v0, "SickoMenu"
   invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V
   ```
4. Rebuild, zipalign, and sign the APK.

### Option 2: Runtime Injection (Root / Zygisk / Frida)
Inject `libSickoMenu.so` into the `com.innersloth.spacemafia` process. The `__attribute__((constructor))` entry point automatically waits for `libil2cpp.so` to load and initializes SickoMenu on a background thread.

### Optional JNI Touch Forwarding
By default, SickoMenu polls `UnityEngine.Input` automatically on every frame and displays a draggable floating **SickoMenu** button so you can open/close the menu on touchscreens.

If you are patching the APK and want ImGui to consume touch events before Unity receives them, you can forward `MotionEvent`s to the exported JNI bridge:
```java
package com.sickomenu;

public final class SickoBridge {
    public static native boolean onTouchEvent(int action, float x, float y);
    public static native void onKeyEvent(int keyCode, boolean isDown);
    public static native void toggleMenu();
}
```

---

## Debugging & Notes
- **View logs**: `adb logcat -s SickoMenu`
- **Config & log files**: stored in `/data/data/com.innersloth.spacemafia/files/SickoMenu/`
- **Among Us version compatibility**: Like PC SickoMenu, IL2CPP class/field layouts in `appdata/il2cpp-types.h` must match the target Among Us build version. If Among Us updates change struct field offsets on Android, regenerate `appdata/il2cpp-types.h` from the Android APK's `libil2cpp.so` + `global-metadata.dat` using Il2CppInspector / Il2CppDumper.
