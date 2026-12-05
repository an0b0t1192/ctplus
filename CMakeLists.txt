cmake_minimum_required(VERSION 3.22)
project(SickoMenu LANGUAGES CXX)

if(NOT ANDROID)
    message(WARNING "CMakeLists.txt is configured for Android NDK cross-compilation. On Windows PC, use SickoMenu.sln.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Generate embedded_resources.h from resources/*.png
include(${CMAKE_CURRENT_SOURCE_DIR}/android/cmake/embed_resources.cmake)

# Gather cross-platform SickoMenu source files
file(GLOB EVENT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/events/*.cpp")
file(GLOB GUI_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/gui/*.cpp")
file(GLOB GUI_TAB_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/gui/tabs/*.cpp")
file(GLOB HOOK_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/hooks/*.cpp")
file(GLOB RPC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/rpc/*.cpp")
file(GLOB USER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/user/*.cpp")

# Exclude Windows-only DirectX hook (replaced by android/backend/android_opengl.cpp)
list(REMOVE_ITEM HOOK_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/hooks/DirectX.cpp")

set(FRAMEWORK_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/framework/il2cpp-helpers.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/framework/il2cpp-init.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/framework/pch-il2cpp.cpp"
)

set(IMGUI_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/imgui/imgui.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/imgui/imgui_draw.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/imgui/imgui_widgets.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/crc32.cpp"
)

set(ANDROID_COMPAT_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/android/compat/win32_compat.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/compat/detours_android.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/backend/imgui_impl_opengl3.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/backend/android_input.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/backend/android_opengl.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/backend/android_launcher_imgui.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/backend/android_crashlog.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/android_main.cpp"
)

add_library(SickoMenu SHARED
    ${EVENT_SOURCES}
    ${GUI_SOURCES}
    ${GUI_TAB_SOURCES}
    ${HOOK_SOURCES}
    ${RPC_SOURCES}
    ${USER_SOURCES}
    ${FRAMEWORK_SOURCES}
    ${IMGUI_SOURCES}
    ${ANDROID_COMPAT_SOURCES}
)

target_include_directories(SickoMenu PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/compat"
    "${CMAKE_CURRENT_SOURCE_DIR}/android/backend"
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/appdata"
    "${CMAKE_CURRENT_SOURCE_DIR}/events"
    "${CMAKE_CURRENT_SOURCE_DIR}/framework"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/tabs"
    "${CMAKE_CURRENT_SOURCE_DIR}/hooks"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes"
    "${CMAKE_CURRENT_SOURCE_DIR}/includes/imgui"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    "${CMAKE_CURRENT_SOURCE_DIR}/rpc"
    "${CMAKE_CURRENT_SOURCE_DIR}/user"
)

target_compile_definitions(SickoMenu PRIVATE
    NOMINMAX
    IMGUI_IMPL_OPENGL_ES3
)

target_compile_options(SickoMenu PRIVATE
    -O3
    -ffunction-sections
    -fdata-sections
    -fexceptions
    -frtti
    -fvisibility=hidden
    -Wno-deprecated-declarations
    -Wno-invalid-offsetof
    -Wno-switch
    -Wno-format-security
    -Wno-writable-strings
    -Wno-c++11-narrowing
    -Wno-reorder
    -Wno-unused-value
    -Wno-parentheses
    -Wno-null-arithmetic
    -Wno-delete-incomplete
    -Wno-unknown-pragmas
    -Wno-attributes
    -Wno-sign-compare
    -Wno-macro-redefined
    -Wno-expansion-to-defined
)

# Force-include win32_compat.h on Android so even non-PCH files (like Renderer.cpp) see Win32 types
target_compile_options(SickoMenu PRIVATE
    -include "${CMAKE_CURRENT_SOURCE_DIR}/android/compat/win32_compat.h"
)

target_link_options(SickoMenu PRIVATE
    -Wl,--gc-sections
    -Wl,-z,max-page-size=16384
    -Wl,-z,common-page-size=16384
)

target_link_libraries(SickoMenu PRIVATE
    EGL
    GLESv3
    log
    android
    dl
)
