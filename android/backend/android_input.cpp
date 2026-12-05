#ifdef __ANDROID__

#include "pch-il2cpp.h"
#include "android_input.h"
#include "state.hpp"
#include "keybinds.h"
#include "resources.h"
#include "game.h"
#include "utility.h"
#include "_rpc.h"
#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>
#include <GLES3/gl3.h>
#include <stb_image.h>
#include <jni.h>
#include <mutex>
#include <atomic>
#include <vector>
#include <cfloat>
#include <chrono>
#include <thread>

extern JavaVM* g_androidJvm;
extern jclass g_activityClass;
extern jmethodID g_showKeyboardMid;
extern jmethodID g_openUrlMid;
extern jmethodID g_getClipboardTextMid;
extern jmethodID g_restartAppMid;

extern jclass g_microGClass;
extern jmethodID g_microGIsInstalledMid;
extern jmethodID g_microGGetPkgMid;
extern jmethodID g_microGOpenAppMid;
extern jmethodID g_microGFetchTokenMid;
extern jmethodID g_microGGetEmailMid;
extern jmethodID g_microGGetErrorMid;

namespace {

struct RectF {
    float x1, y1, x2, y2;
    bool scrollable;
};

struct TouchState {
    std::mutex mtx;
    bool hasJniEvents = false;
    bool isNormalized = false;
    bool touchDown = false;
    bool justReleased = false;
    bool capturedByUi = false;
    bool uiScrollable = false;
    bool uiScrolling = false;
    float uiDragStartX = 0.0f;
    float uiDragStartY = 0.0f;
    float uiLastY = 0.0f;
    float pendingScrollY = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
    float surfaceW = 1145.0f;
    float surfaceH = 540.0f;
    std::vector<RectF> uiRects;
    std::vector<unsigned int> pendingChars;
    int pendingBackspace = 0;
    int pendingEnter = 0;
    std::chrono::steady_clock::time_point lastGameTapTime {};
    float lastGameTapX = 0.0f;
    float lastGameTapY = 0.0f;
    bool hasLastGameTap = false;
    bool pendingDoubleTap = false;
    float doubleTapNormX = 0.0f;
    float doubleTapNormY = 0.0f;
    std::chrono::steady_clock::time_point lastGameHudTouchTime {};
    bool pinchActive = false;
    float lastPinchDist = 0.0f;
};

TouchState g_touch;
static bool g_lastWantTextInput = false;

static void RequestAndroidKeyboard(bool show) {
    if (!g_androidJvm || !g_activityClass || !g_showKeyboardMid) {
        __android_log_print(ANDROID_LOG_WARN, "SickoMenu",
                            "RequestAndroidKeyboard(%d) skipped: jvm=%p cls=%p mid=%p",
                            show ? 1 : 0, g_androidJvm, g_activityClass, g_showKeyboardMid);
        return;
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return;
        attached = true;
    }
    __android_log_print(ANDROID_LOG_INFO, "SickoMenu", "RequestAndroidKeyboard(%d)", show ? 1 : 0);
    env->CallStaticVoidMethod(g_activityClass, g_showKeyboardMid, show ? JNI_TRUE : JNI_FALSE);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    if (attached) g_androidJvm->DetachCurrentThread();
}

// Dynamically resolved UnityEngine.Input functions (avoid hard-failing if stripped)
using GetMousePosFn = app::Vector3 (*)(MethodInfo*);
using GetMouseButtonFn = bool (*)(int32_t button, MethodInfo*);

GetMousePosFn g_Input_get_mousePosition = nullptr;
GetMouseButtonFn g_Input_GetMouseButton = nullptr;
bool g_inputResolved = false;

void ResolveUnityInputOnce() {
    if (g_inputResolved) return;
    g_inputResolved = true;

    auto domain = il2cpp_domain_get();
    if (!domain) return;
    auto assembly = il2cpp_domain_assembly_open(domain, "UnityEngine.InputLegacyModule");
    if (!assembly) assembly = il2cpp_domain_assembly_open(domain, "UnityEngine.CoreModule");
    if (!assembly || !assembly->image) return;

    auto klass = il2cpp_class_from_name(assembly->image, "UnityEngine", "Input");
    if (!klass) return;

    const MethodInfo* mPos = il2cpp_class_get_method_from_name(klass, "get_mousePosition", 0);
    const MethodInfo* mBtn = il2cpp_class_get_method_from_name(klass, "GetMouseButton", 1);
    if (mPos) g_Input_get_mousePosition = reinterpret_cast<GetMousePosFn>(mPos->methodPointer);
    if (mBtn) g_Input_GetMouseButton = reinterpret_cast<GetMouseButtonFn>(mBtn->methodPointer);
}

} // namespace

void AndroidInput::HandleTouchEvent(int action, float x, float y) {
    // Android MotionEvent actions: ACTION_DOWN = 0, ACTION_UP = 1, ACTION_MOVE = 2, ACTION_CANCEL = 3
    std::lock_guard<std::mutex> lock(g_touch.mtx);
    g_touch.hasJniEvents = true;
    g_touch.isNormalized = (x >= -0.1f && x <= 1.1f && y >= -0.1f && y <= 1.1f);
    g_touch.x = x;
    g_touch.y = y;

    float px = g_touch.isNormalized ? (x * g_touch.surfaceW) : x;
    float py = g_touch.isNormalized ? (y * g_touch.surfaceH) : y;

    int masked = action & 0xFF;
    if (masked == 5) { // ACTION_POINTER_DOWN (e.g. tapping map with 2nd finger while holding joystick)
        bool hitUi = false;
        for (const auto& r : g_touch.uiRects) {
            if (px >= r.x1 && px <= r.x2 && py >= r.y1 && py <= r.y2) {
                hitUi = true;
                break;
            }
        }
        if (!hitUi && g_touch.surfaceW > 1.0f && g_touch.surfaceH > 1.0f) {
            auto now = std::chrono::steady_clock::now();
            if (g_touch.hasLastGameTap) {
                auto dtMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_touch.lastGameTapTime).count();
                float dx = px - g_touch.lastGameTapX;
                float dy = py - g_touch.lastGameTapY;
                float maxDist = g_touch.surfaceH * 0.14f;
                if (dtMs > 30 && dtMs <= 380 && (dx * dx + dy * dy) <= (maxDist * maxDist)) {
                    g_touch.pendingDoubleTap = true;
                    g_touch.doubleTapNormX = px / g_touch.surfaceW;
                    g_touch.doubleTapNormY = py / g_touch.surfaceH;
                    g_touch.hasLastGameTap = false;
                } else {
                    g_touch.lastGameTapTime = now;
                    g_touch.lastGameTapX = px;
                    g_touch.lastGameTapY = py;
                }
            } else {
                g_touch.hasLastGameTap = true;
                g_touch.lastGameTapTime = now;
                g_touch.lastGameTapX = px;
                g_touch.lastGameTapY = py;
            }
        }
        return;
    }

    if (masked == 0) { // ACTION_DOWN
        bool hitUi = false;
        bool hitScrollable = false;
        bool hitFloating = false;
        for (const auto& r : g_touch.uiRects) {
            if (px >= r.x1 && px <= r.x2 && py >= r.y1 && py <= r.y2) {
                hitUi = true;
                if (r.scrollable) {
                    // Don't hijack drags on the top title bar so user can still move the menu window
                    if (py > r.y1 + 32.0f * State.dpiScale) {
                        hitScrollable = true;
                    }
                } else {
                    hitFloating = true;
                }
            }
        }
        g_touch.capturedByUi = hitUi;
        g_touch.uiScrollable = false;
        g_touch.uiScrolling = false;
        g_touch.uiDragStartX = px;
        g_touch.uiDragStartY = py;
        g_touch.uiLastY = py;
        g_touch.touchDown = hitUi;
        g_touch.justReleased = false;
        if (!hitUi && g_touch.surfaceW > 1.0f && g_touch.surfaceH > 1.0f) {
            auto now = std::chrono::steady_clock::now();
            if (g_touch.hasLastGameTap) {
                auto dtMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_touch.lastGameTapTime).count();
                float dx = px - g_touch.lastGameTapX;
                float dy = py - g_touch.lastGameTapY;
                float maxDist = g_touch.surfaceH * 0.12f;
                if (dtMs > 30 && dtMs <= 350 && (dx * dx + dy * dy) <= (maxDist * maxDist)) {
                    g_touch.pendingDoubleTap = true;
                    g_touch.doubleTapNormX = px / g_touch.surfaceW;
                    g_touch.doubleTapNormY = py / g_touch.surfaceH;
                    g_touch.hasLastGameTap = false;
                } else {
                    g_touch.lastGameTapTime = now;
                    g_touch.lastGameTapX = px;
                    g_touch.lastGameTapY = py;
                }
            } else {
                g_touch.hasLastGameTap = true;
                g_touch.lastGameTapTime = now;
                g_touch.lastGameTapX = px;
                g_touch.lastGameTapY = py;
            }
        }
        __android_log_print(ANDROID_LOG_DEBUG, "SickoMenu", "Touch DOWN (%.1f, %.1f) hitUi=%d rects=%zu", px, py, hitUi ? 1 : 0, g_touch.uiRects.size());
    } else if (masked == 2) { // ACTION_MOVE
        if (g_touch.capturedByUi) {
            if (g_touch.uiScrollable) {
                float dy = py - g_touch.uiLastY;
                float totalDx = std::abs(px - g_touch.uiDragStartX);
                float totalDy = std::abs(py - g_touch.uiDragStartY);
                if (!g_touch.uiScrolling && totalDy > 8.0f && totalDy > totalDx * 1.15f) {
                    g_touch.uiScrolling = true;
                    g_touch.touchDown = false; // Cancel click so scrolling won't accidentally toggle widgets
                    g_touch.justReleased = false;
                }
                if (g_touch.uiScrolling) {
                    g_touch.pendingScrollY += dy;
                    g_touch.touchDown = false;
                } else {
                    g_touch.touchDown = true;
                }
                g_touch.uiLastY = py;
            } else {
                g_touch.touchDown = true;
            }
        }
    } else if (masked == 1 || masked == 3) { // ACTION_UP / ACTION_CANCEL
        if (g_touch.capturedByUi) {
            bool wasScrolling = g_touch.uiScrolling;
            g_touch.touchDown = false;
            g_touch.justReleased = !wasScrolling;
        }
        g_touch.capturedByUi = false;
        g_touch.uiScrollable = false;
        g_touch.uiScrolling = false;
    }
}

void AndroidInput::UpdateInteractiveRects(float surfaceWidth, float surfaceHeight) {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;

    std::vector<RectF> rects;
    rects.reserve(8);
    for (int i = 0; i < ctx->Windows.Size; ++i) {
        ImGuiWindow* win = ctx->Windows[i];
        if (!win || !win->Active || win->Hidden) continue;
        if (win->LastFrameActive != ctx->FrameCount) continue;
        if (win->Flags & ImGuiWindowFlags_NoInputs) continue;
        if (win->Flags & ImGuiWindowFlags_NoMouseInputs) continue;
        if (win->Size.x <= 1.0f || win->Size.y <= 1.0f) continue;
        if (std::strcmp(win->Name, "BackBuffer") == 0) continue;
        if (std::strcmp(win->Name, "Debug##Default") == 0) continue;
        bool isFloatingBtn = (std::strncmp(win->Name, "##SickoCircleToggle", 19) == 0) ||
                             (std::strncmp(win->Name, "##SickoHudBtn_", 14) == 0) ||
                             (std::strcmp(win->Name, "Radar") == 0);
        bool scrollable = !isFloatingBtn && ((win->Flags & ImGuiWindowFlags_NoScrollWithMouse) == 0);
        rects.push_back({ win->Pos.x, win->Pos.y, win->Pos.x + win->Size.x, win->Pos.y + win->Size.y, scrollable });
    }

    std::lock_guard<std::mutex> lock(g_touch.mtx);
    g_touch.surfaceW = surfaceWidth;
    g_touch.surfaceH = surfaceHeight;
    g_touch.uiRects = std::move(rects);
}

void AndroidInput::HandleKeyEvent(int androidKeyCode, bool isDown) {
    // Map common Android hardware/BT keyboard codes to Win32 VK codes for KeyBinds
    uint8_t vk = 0;
    if (androidKeyCode >= 29 && androidKeyCode <= 54) { // A..Z
        vk = static_cast<uint8_t>('A' + (androidKeyCode - 29));
    } else if (androidKeyCode >= 7 && androidKeyCode <= 16) { // 0..9
        vk = static_cast<uint8_t>('0' + (androidKeyCode - 7));
    } else if (androidKeyCode == 112) { // KEYCODE_FORWARD_DEL
        vk = VK_DELETE;
    } else if (androidKeyCode == 111) { // KEYCODE_ESCAPE
        vk = VK_ESCAPE;
    } else if (androidKeyCode == 62) { // KEYCODE_SPACE
        vk = VK_SPACE;
    }
    if (vk != 0) {
        KeyBinds::WndProc(isDown ? WM_KEYDOWN : WM_KEYUP, vk, 0);
    }
}

void AndroidInput::PollUnityTouch(float screenWidth, float screenHeight) {
    ImGuiIO& io = ImGui::GetIO();

    bool useJni = false;
    {
        std::lock_guard<std::mutex> lock(g_touch.mtx);
        if (g_touch.hasJniEvents) {
            useJni = true;
            if (g_touch.touchDown || g_touch.justReleased || g_touch.uiScrolling) {
                if (g_touch.isNormalized) {
                    io.MousePos = ImVec2(g_touch.x * screenWidth, g_touch.y * screenHeight);
                } else {
                    io.MousePos = ImVec2(g_touch.x, g_touch.y);
                }
                io.MouseDown[0] = g_touch.touchDown;
                if (g_touch.justReleased) {
                    g_touch.justReleased = false;
                }
            } else {
                io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
                io.MouseDown[0] = false;
            }
            if (std::abs(g_touch.pendingScrollY) > 0.01f) {
                float scrollScale = 36.0f * (State.dpiScale > 0.5f ? State.dpiScale : 1.0f);
                io.MouseWheel = g_touch.pendingScrollY / scrollScale;
                g_touch.pendingScrollY = 0.0f;
            }
        }

        // Drain pending keyboard input from Android IME
        for (unsigned int ch : g_touch.pendingChars) {
            io.AddInputCharacter(ch);
        }
        g_touch.pendingChars.clear();

        io.KeysDown[VK_BACK] = (g_touch.pendingBackspace > 0);
        if (g_touch.pendingBackspace > 0) --g_touch.pendingBackspace;
        io.KeysDown[VK_RETURN] = (g_touch.pendingEnter > 0);
        if (g_touch.pendingEnter > 0) --g_touch.pendingEnter;
    }

    // Show/hide Android soft keyboard when entering/leaving ImGui text boxes
    if (io.WantTextInput != g_lastWantTextInput) {
        g_lastWantTextInput = io.WantTextInput;
        RequestAndroidKeyboard(io.WantTextInput);
    }

    if (!useJni) {
        ResolveUnityInputOnce();
        if (g_Input_get_mousePosition && g_Input_GetMouseButton) {
            app::Vector3 pos = g_Input_get_mousePosition(nullptr);
            bool down = g_Input_GetMouseButton(0, nullptr);
            // Unity's mousePosition has origin at bottom-left; ImGui uses top-left
            io.MousePos = ImVec2(pos.x, screenHeight - pos.y);
            io.MouseDown[0] = down;
        }
    }
    (void)screenWidth;
}

void AndroidInput::RenderFloatingToggle() {
    float logoScale = std::clamp(State.FloatingToggleScale, 0.5f, 2.0f);
    float logoAlpha = std::clamp(State.FloatingToggleOpacity, 0.2f, 1.0f);
    const float radius = 26.0f * State.dpiScale * logoScale;
    const float diameter = radius * 2.0f;

    static ImVec2 circlePos = ImVec2(24.0f, 80.0f);
    static bool circlePosInitialized = false;
    static bool dragging = false;
    static ImVec2 dragStartMouse = ImVec2(0.0f, 0.0f);
    static ImVec2 dragStartPos = ImVec2(0.0f, 0.0f);
    static bool movedDuringDrag = false;

    if (State.FloatingToggleResetRequested) {
        circlePos = ImVec2(24.0f, 80.0f);
        State.FloatingTogglePosX = -1.0f;
        State.FloatingTogglePosY = -1.0f;
        State.FloatingToggleScale = 1.0f;
        State.FloatingToggleOpacity = 1.0f;
        State.FloatingToggleLocked = false;
        State.FloatingToggleResetRequested = false;
        State.Save();
    }

    ImGuiIO& io = ImGui::GetIO();
    if (!circlePosInitialized && io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f) {
        if (State.FloatingTogglePosX >= 0.0f && State.FloatingTogglePosY >= 0.0f) {
            circlePos = ImVec2(State.FloatingTogglePosX * io.DisplaySize.x, State.FloatingTogglePosY * io.DisplaySize.y);
        }
        circlePosInitialized = true;
    }
    // Clamp position inside screen bounds
    if (io.DisplaySize.x > diameter && io.DisplaySize.y > diameter) {
        if (circlePos.x < 10.0f) circlePos.x = 10.0f;
        if (circlePos.y < 10.0f) circlePos.y = 10.0f;
        if (circlePos.x > io.DisplaySize.x - diameter - 10.0f) circlePos.x = io.DisplaySize.x - diameter - 10.0f;
        if (circlePos.y > io.DisplaySize.y - diameter - 10.0f) circlePos.y = io.DisplaySize.y - diameter - 10.0f;
    }

    ImGui::SetNextWindowPos(circlePos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(diameter, diameter), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                             ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing;

    if (ImGui::Begin("##SickoCircleToggle", nullptr, flags)) {
        ImGui::InvisibleButton("##SickoCircleBtn", ImVec2(diameter, diameter));

        if (ImGui::IsItemActive()) {
            if (!dragging) {
                dragging = true;
                movedDuringDrag = false;
                dragStartMouse = io.MousePos;
                dragStartPos = circlePos;
            } else if (!State.FloatingToggleLocked) {
                ImVec2 delta = ImVec2(io.MousePos.x - dragStartMouse.x, io.MousePos.y - dragStartMouse.y);
                if (delta.x * delta.x + delta.y * delta.y > 144.0f) { // > 12px drag
                    movedDuringDrag = true;
                }
                if (movedDuringDrag) {
                    circlePos = ImVec2(dragStartPos.x + delta.x, dragStartPos.y + delta.y);
                }
            }
        } else if (dragging) {
            dragging = false;
            if (movedDuringDrag) {
                if (io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f) {
                    State.FloatingTogglePosX = circlePos.x / io.DisplaySize.x;
                    State.FloatingTogglePosY = circlePos.y / io.DisplaySize.y;
                    State.Save();
                }
            } else {
                if (!State.InnerslothAccountVerified) {
                    State.ShowMenu = true;
                    State.PanicMode = false;
                } else {
                    State.ShowMenu = !State.ShowMenu;
                    if (State.ShowMenu) {
                        State.PanicMode = false;
                    }
                }
            }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 center = ImVec2(circlePos.x + radius, circlePos.y + radius);
        int a255 = static_cast<int>(255.0f * logoAlpha);
        int aBg  = static_cast<int>(235.0f * logoAlpha);
        ImU32 borderCol = State.ShowMenu ? IM_COL32(255, 255, 255, a255) : IM_COL32(220, 45, 70, a255);

        // Lazy-load animated SickoMenu GIF logo (embedded resource ID 117)
        struct GifAnimState {
            bool tried = false;
            std::vector<GLuint> textures;
            std::vector<float> delaysSec;
            int currentFrame = 0;
            float timer = 0.0f;
        };
        static GifAnimState g_logoGif;
        if (!g_logoGif.tried) {
            g_logoGif.tried = true;
            Resource gifRes(117);
            if (gifRes.pointerToResource && gifRes.sizeOfResource > 0) {
                int* delaysMs = nullptr;
                int w = 0, h = 0, frames = 0, comp = 0;
                stbi_uc* pixels = stbi_load_gif_from_memory(
                    reinterpret_cast<const stbi_uc*>(gifRes.pointerToResource),
                    static_cast<int>(gifRes.sizeOfResource),
                    &delaysMs, &w, &h, &frames, &comp, 4);
                if (pixels && w > 0 && h > 0 && frames > 0) {
                    const size_t frameStride = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
                    // Cap uploaded GIF frames (max 16) to save GPU VRAM on low-end Android devices
                    int step = (frames > 16) ? ((frames + 15) / 16) : 1;
                    g_logoGif.textures.reserve((frames + step - 1) / step);
                    g_logoGif.delaysSec.reserve((frames + step - 1) / step);
                    GLint prevTex = 0;
                    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    for (int i = 0; i < frames; i += step) {
                        GLuint tex = 0;
                        glGenTextures(1, &tex);
                        glBindTexture(GL_TEXTURE_2D, tex);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                                     pixels + static_cast<size_t>(i) * frameStride);
                        g_logoGif.textures.push_back(tex);
                        int ms = (delaysMs && delaysMs[i] > 0) ? delaysMs[i] : 33;
                        if (ms < 25) ms = 33;
                        g_logoGif.delaysSec.push_back(static_cast<float>(ms * step) / 1000.0f);
                    }
                    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex));
                    __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
                                        "Loaded animated logo GIF: %dx%d (%d frames)", w, h, frames);
                }
                if (pixels) stbi_image_free(pixels);
                if (delaysMs) free(delaysMs);
            }
        }

        if (!g_logoGif.textures.empty()) {
            if (State.LowEndMode) {
                g_logoGif.currentFrame = 0;
            } else {
                g_logoGif.timer += io.DeltaTime;
                float frameDur = g_logoGif.delaysSec[g_logoGif.currentFrame];
                if (g_logoGif.timer >= frameDur) {
                    g_logoGif.timer = fmodf(g_logoGif.timer, frameDur);
                    g_logoGif.currentFrame = (g_logoGif.currentFrame + 1) % static_cast<int>(g_logoGif.textures.size());
                }
            }
            float r = radius - 2.0f;
            ImVec2 imgMin(center.x - r, center.y - r);
            ImVec2 imgMax(center.x + r, center.y + r);
            dl->AddCircleFilled(center, r, IM_COL32(18, 18, 24, aBg), 32);
            dl->AddImageRounded(
                reinterpret_cast<ImTextureID>(static_cast<uintptr_t>(g_logoGif.textures[g_logoGif.currentFrame])),
                imgMin, imgMax, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                IM_COL32(255, 255, 255, a255), r, ImDrawCornerFlags_All);
            dl->AddCircle(center, r, borderCol, 32, 2.5f);
        } else {
            ImU32 bgCol = State.ShowMenu ? IM_COL32(220, 45, 70, aBg) : IM_COL32(25, 25, 32, aBg);
            dl->AddCircleFilled(center, radius - 2.0f, bgCol, 32);
            dl->AddCircle(center, radius - 2.0f, borderCol, 32, 3.0f);

            const char* glyph = "S";
            ImVec2 textSize = ImGui::CalcTextSize(glyph);
            dl->AddText(ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
                        IM_COL32(255, 255, 255, a255), glyph);
        }
    }
    ImGui::End();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void AndroidInput::RenderHudButtons() {
    if (!State.InnerslothAccountVerified || !State.HudButtonsEnabled || State.PanicMode || State.HudButtonsMask == 0 || (!IsInGame() && !IsInLobby())) {
        return;
    }

    struct HudBtnDef {
        int bit;
        const char* label;
        bool isDanger;
    };

    static constexpr HudBtnDef kDefs[] = {
        { 0,  "NoClip", false },
        { 1,  "Zoom",   false },
        { 2,  "Cam",    false },
        { 3,  "Radar",  false },
        { 4,  "Log",    false },
        { 5,  "Replay", false },
        { 6,  "Chat",   false },
        { 7,  "Ghost",  false },
        { 8,  "HUD",    false },
        { 9,  "Fix",    false },
        { 10, "Tasks",  false },
        { 11, "Doors",  false },
        { 12, "Room",   false },
        { 13, "Mix",    false },
        { 14, "Reset",  false },
        { 15, "Stop",   false },
        { 16, "Leave",  true  },
        { 17, "Panic",  true  },
    };
    static constexpr int kCount = static_cast<int>(sizeof(kDefs) / sizeof(kDefs[0]));

    struct BtnRuntime {
        bool initialized = false;
        ImVec2 pos = ImVec2(0.0f, 0.0f);
        bool dragging = false;
        bool movedDuringDrag = false;
        ImVec2 dragStartMouse = ImVec2(0.0f, 0.0f);
        ImVec2 dragStartPos = ImVec2(0.0f, 0.0f);
    };
    static BtnRuntime s_rt[kCount];

    ImGuiIO& io = ImGui::GetIO();
    float scale = State.dpiScale * State.HudButtonScale;
    if (scale < 0.5f) scale = 0.5f;
    float radius = 26.0f * scale;
    float diameter = radius * 2.0f;
    float spacing = 10.0f * scale;

    if (State.HudButtonsResetRequested) {
        for (int i = 0; i < kCount; ++i) {
            s_rt[i].initialized = false;
            State.HudButtonPosX[i] = -1.0f;
            State.HudButtonPosY[i] = -1.0f;
        }
        State.HudButtonsResetRequested = false;
        State.Save();
    }

    auto isBtnActive = [](int bit) -> bool {
        switch (bit) {
            case 0: return State.NoClip;
            case 1: return State.EnableZoom;
            case 2: return State.FreeCam;
            case 3: return State.ShowRadar;
            case 4: return State.ShowConsole;
            case 5: return State.ShowReplay;
            case 6: return State.ChatAlwaysActive;
            case 7: return State.ReadGhostMessages;
            case 8: return State.DisableHud;
            case 17: return State.PanicMode;
            default: return false;
        }
    };

    auto triggerBtn = [](int bit) {
        switch (bit) {
            case 0:
                if (IsInGame() || IsInLobby()) { State.NoClip = !State.NoClip; State.HotkeyNoClip = true; }
                break;
            case 1:
                if (IsInGame() || IsInLobby()) {
                    State.EnableZoom = !State.EnableZoom;
                    if (!State.EnableZoom && Game::HudManager.IsInstanceExists()) {
                        auto hud = Game::HudManager.GetInstance();
                        bool isKillOverlayActive = hud->fields.KillOverlay != NULL &&
                            KillOverlay_get_IsOpen((KillOverlay*)hud->fields.KillOverlay, NULL);
                        if (isKillOverlayActive) State.EnableZoom = true;
                    }
                    State.HasRefreshedUI = false;
                }
                break;
            case 2:
                if (IsInGame() || IsInLobby()) {
                    State.FreeCam = !State.FreeCam;
                    State.playerToFollow = {};
                }
                break;
            case 3:
                State.ShowRadar = !State.ShowRadar;
                break;
            case 4:
                State.ShowConsole = !State.ShowConsole;
                break;
            case 5:
                State.ShowReplay = !State.ShowReplay;
                break;
            case 6:
                if (IsInGame() || IsInLobby()) State.ChatAlwaysActive = !State.ChatAlwaysActive;
                break;
            case 7:
                if (IsInGame() || IsInLobby()) State.ReadGhostMessages = !State.ReadGhostMessages;
                break;
            case 8:
                if (IsInGame()) State.DisableHud = !State.DisableHud;
                break;
            case 9:
                if (IsInGame() && Game::pLocalPlayer && *Game::pLocalPlayer) RepairSabotage(*Game::pLocalPlayer);
                break;
            case 10:
                if (IsInGame()) CompleteAllTasks();
                break;
            case 11:
                if (IsInGame()) State.CloseAllDoors = true;
                break;
            case 12:
                if (IsInGame() && Game::pLocalPlayer && *Game::pLocalPlayer) {
                    State.rpcQueue.push(new RpcCloseDoorsOfType(GetSystemTypes(GetTrueAdjustedPosition(*Game::pLocalPlayer)), false));
                }
                break;
            case 13:
                if (IsInGame() || IsInLobby()) ControlAppearance(true);
                break;
            case 14:
                if (IsInGame() || IsInLobby()) ControlAppearance(false);
                break;
            case 15:
                if (IsInLobby() && IsHost()) State.CancelingStartGame = true;
                break;
            case 16:
                if ((IsInGame() || IsInLobby()) && Game::pAmongUsClient && *Game::pAmongUsClient) {
                    app::AmongUsClient_ExitGame(*Game::pAmongUsClient, DisconnectReasons__Enum::ExitGame, NULL);
                }
                break;
            case 17:
                State.PanicMode = !State.PanicMode;
                State.MIG_ThemeChanged = true;
                if (State.ControlPet) State.DisableControlPetHand = true;
                ReloadCurrentSceneIfNeeded();
                break;
        }
    };

    int visibleIndex = 0;
    for (int i = 0; i < kCount; ++i) {
        if ((State.HudButtonsMask & (1u << kDefs[i].bit)) == 0) continue;

        BtnRuntime& rt = s_rt[i];
        if (!rt.initialized && io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f) {
            if (State.HudButtonPosX[i] >= 0.0f && State.HudButtonPosY[i] >= 0.0f) {
                rt.pos = ImVec2(State.HudButtonPosX[i] * io.DisplaySize.x, State.HudButtonPosY[i] * io.DisplaySize.y);
            } else {
                int col = visibleIndex % 2;
                int row = visibleIndex / 2;
                float startX = io.DisplaySize.x - (diameter * 2.0f + spacing + 18.0f * scale);
                float startY = 70.0f * scale;
                rt.pos = ImVec2(startX + col * (diameter + spacing), startY + row * (diameter + spacing));
            }
            rt.initialized = true;
        }
        ++visibleIndex;

        if (io.DisplaySize.x > diameter && io.DisplaySize.y > diameter) {
            if (rt.pos.x < 6.0f) rt.pos.x = 6.0f;
            if (rt.pos.y < 6.0f) rt.pos.y = 6.0f;
            if (rt.pos.x > io.DisplaySize.x - diameter - 6.0f) rt.pos.x = io.DisplaySize.x - diameter - 6.0f;
            if (rt.pos.y > io.DisplaySize.y - diameter - 6.0f) rt.pos.y = io.DisplaySize.y - diameter - 6.0f;
        }

        char winId[40];
        snprintf(winId, sizeof(winId), "##SickoHudBtn_%d", i);
        char btnId[40];
        snprintf(btnId, sizeof(btnId), "##SickoHudHit_%d", i);

        ImGui::SetNextWindowPos(rt.pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(diameter, diameter), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse |
                                 ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing;

        if (ImGui::Begin(winId, nullptr, flags)) {
            ImGui::InvisibleButton(btnId, ImVec2(diameter, diameter));

            if (ImGui::IsItemActive()) {
                if (!rt.dragging) {
                    rt.dragging = true;
                    rt.movedDuringDrag = false;
                    rt.dragStartMouse = io.MousePos;
                    rt.dragStartPos = rt.pos;
                } else if (!State.HudButtonsLocked) {
                    ImVec2 delta = ImVec2(io.MousePos.x - rt.dragStartMouse.x, io.MousePos.y - rt.dragStartMouse.y);
                    if (delta.x * delta.x + delta.y * delta.y > 100.0f) {
                        rt.movedDuringDrag = true;
                    }
                    if (rt.movedDuringDrag) {
                        rt.pos = ImVec2(rt.dragStartPos.x + delta.x, rt.dragStartPos.y + delta.y);
                    }
                }
            } else if (rt.dragging) {
                rt.dragging = false;
                if (rt.movedDuringDrag) {
                    if (io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f) {
                        State.HudButtonPosX[i] = rt.pos.x / io.DisplaySize.x;
                        State.HudButtonPosY[i] = rt.pos.y / io.DisplaySize.y;
                        State.Save();
                    }
                } else {
                    triggerBtn(kDefs[i].bit);
                }
            }

            bool active = isBtnActive(kDefs[i].bit);
            float alpha = State.HudButtonOpacity;
            ImU32 bgCol = active
                ? IM_COL32(25, 110, 55, static_cast<int>(alpha * 230.0f))
                : (kDefs[i].isDanger
                    ? IM_COL32(110, 22, 32, static_cast<int>(alpha * 220.0f))
                    : IM_COL32(18, 18, 26, static_cast<int>(alpha * 220.0f)));
            ImU32 borderCol = active
                ? IM_COL32(60, 235, 115, static_cast<int>(alpha * 255.0f))
                : (kDefs[i].isDanger
                    ? IM_COL32(235, 65, 75, static_cast<int>(alpha * 255.0f))
                    : IM_COL32(220, 45, 95, static_cast<int>(alpha * 255.0f)));

            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 center = ImVec2(rt.pos.x + radius, rt.pos.y + radius);
            float drawR = radius - 2.0f * scale;
            dl->AddCircleFilled(center, drawR, bgCol, 32);
            dl->AddCircle(center, drawR, borderCol, 32, 2.2f * scale);

            ImVec2 txtSize = ImGui::CalcTextSize(kDefs[i].label);
            ImVec2 txtPos = ImVec2(
                center.x - txtSize.x * 0.5f,
                center.y - txtSize.y * 0.5f
            );
            dl->AddText(txtPos, IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.0f)), kDefs[i].label);
        }
        ImGui::End();

        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
}

void AndroidInput::OpenUrl(const std::string& url) {
    if (!g_androidJvm || !g_activityClass || !g_openUrlMid || url.empty()) {
        __android_log_print(ANDROID_LOG_WARN, "SickoMenu",
                            "AndroidInput::OpenUrl skipped: jvm=%p cls=%p mid=%p",
                            g_androidJvm, g_activityClass, g_openUrlMid);
        return;
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return;
        attached = true;
    }
    jstring jUrl = env->NewStringUTF(url.c_str());
    if (jUrl) {
        env->CallStaticVoidMethod(g_activityClass, g_openUrlMid, jUrl);
        env->DeleteLocalRef(jUrl);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    if (attached) g_androidJvm->DetachCurrentThread();
}

std::string AndroidInput::GetClipboardText() {
    if (!g_androidJvm || !g_activityClass || !g_getClipboardTextMid) {
        return "";
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return "";
        attached = true;
    }
    std::string result;
    jstring jText = reinterpret_cast<jstring>(env->CallStaticObjectMethod(g_activityClass, g_getClipboardTextMid));
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    } else if (jText) {
        const char* utf = env->GetStringUTFChars(jText, nullptr);
        if (utf) {
            result = utf;
            env->ReleaseStringUTFChars(jText, utf);
        }
        env->DeleteLocalRef(jText);
    }
    if (attached) g_androidJvm->DetachCurrentThread();
    return result;
}

void AndroidInput::RestartApp() {
    if (!g_androidJvm || !g_activityClass || !g_restartAppMid) {
        __android_log_print(ANDROID_LOG_WARN, "SickoMenu",
                            "RestartApp skipped: jvm=%p cls=%p mid=%p",
                            g_androidJvm, g_activityClass, g_restartAppMid);
        return;
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return;
        attached = true;
    }
    env->CallStaticVoidMethod(g_activityClass, g_restartAppMid);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    if (attached) g_androidJvm->DetachCurrentThread();
}

namespace {
std::mutex g_microGMtx;
std::atomic<bool> g_microGRefreshing { false };
std::string g_microGLastError;
std::string g_microGLastStatus;

std::string JStringToStdString(JNIEnv* env, jstring jstr) {
    if (!env || !jstr) return "";
    const char* utf = env->GetStringUTFChars(jstr, nullptr);
    std::string out = utf ? utf : "";
    if (utf) env->ReleaseStringUTFChars(jstr, utf);
    env->DeleteLocalRef(jstr);
    return out;
}
} // namespace

bool AndroidInput::IsMicroGInstalled() {
    if (!g_androidJvm || !g_microGClass || !g_microGIsInstalledMid) return false;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return false;
        attached = true;
    }
    jboolean ok = env->CallStaticBooleanMethod(g_microGClass, g_microGIsInstalledMid);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ok = JNI_FALSE;
    }
    if (attached) g_androidJvm->DetachCurrentThread();
    return ok == JNI_TRUE;
}

std::string AndroidInput::GetMicroGPackage() {
    if (!g_androidJvm || !g_microGClass || !g_microGGetPkgMid) return "";
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return "";
        attached = true;
    }
    jstring jPkg = reinterpret_cast<jstring>(env->CallStaticObjectMethod(g_microGClass, g_microGGetPkgMid));
    std::string result;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    } else {
        result = JStringToStdString(env, jPkg);
    }
    if (attached) g_androidJvm->DetachCurrentThread();
    return result;
}

bool AndroidInput::OpenMicroGApp() {
    if (!g_androidJvm || !g_microGClass || !g_microGOpenAppMid) {
        OpenUrl("https://github.com/ReVanced/GmsCore/releases/latest");
        return false;
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return false;
        attached = true;
    }
    jboolean ok = env->CallStaticBooleanMethod(g_microGClass, g_microGOpenAppMid);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        ok = JNI_FALSE;
    }
    if (attached) g_androidJvm->DetachCurrentThread();
    return ok == JNI_TRUE;
}

std::string AndroidInput::FetchMicroGIdToken(bool forceRefresh, std::string* emailOut, std::string* errorOut) {
    if (!g_androidJvm || !g_microGClass || !g_microGFetchTokenMid) {
        const std::string err = "MicroGAuth bridge not loaded in APK.";
        {
            std::lock_guard<std::mutex> lock(g_microGMtx);
            g_microGLastError = err;
        }
        if (errorOut) *errorOut = err;
        return "";
    }
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_androidJvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_androidJvm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return "";
        attached = true;
    }
    std::string token;
    std::string email;
    std::string err;

    jstring jTok = reinterpret_cast<jstring>(
        env->CallStaticObjectMethod(g_microGClass, g_microGFetchTokenMid, forceRefresh ? JNI_TRUE : JNI_FALSE));
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        err = "JNI exception while calling microG.";
    } else {
        token = JStringToStdString(env, jTok);
    }

    if (g_microGGetEmailMid) {
        jstring jEmail = reinterpret_cast<jstring>(env->CallStaticObjectMethod(g_microGClass, g_microGGetEmailMid));
        if (env->ExceptionCheck()) env->ExceptionClear();
        else email = JStringToStdString(env, jEmail);
    }
    if (g_microGGetErrorMid) {
        jstring jErr = reinterpret_cast<jstring>(env->CallStaticObjectMethod(g_microGClass, g_microGGetErrorMid));
        if (env->ExceptionCheck()) env->ExceptionClear();
        else {
            std::string javaErr = JStringToStdString(env, jErr);
            if (!javaErr.empty()) err = javaErr;
        }
    }

    if (attached) g_androidJvm->DetachCurrentThread();

    {
        std::lock_guard<std::mutex> lock(g_microGMtx);
        g_microGLastError = token.empty() ? err : "";
        if (!token.empty()) {
            g_microGLastStatus = email.empty()
                ? "Signed in permanently via microG!"
                : ("Signed in via microG (" + email + ") - auto-refresh enabled.");
        }
    }
    if (emailOut) *emailOut = email;
    if (errorOut) *errorOut = err;
    return token;
}

void AndroidInput::RefreshMicroGTokenAsync(bool forceRefresh, bool triggerReloginOnSuccess, bool restartOnSuccess) {
    bool expected = false;
    if (!g_microGRefreshing.compare_exchange_strong(expected, true)) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_microGMtx);
        g_microGLastError.clear();
        g_microGLastStatus = "Connecting to microG (ReVanced GmsCore)...";
    }
    std::thread([forceRefresh, triggerReloginOnSuccess, restartOnSuccess]() {
        std::string email;
        std::string err;
        std::string token = AndroidInput::FetchMicroGIdToken(forceRefresh, &email, &err);
        if (!token.empty()) {
            State.ItchioToken = token;
            State.InnerslothAccountLink.clear();
            State.UseMicroGLogin = true;
            if (!email.empty()) State.MicroGAccountEmail = email;
            State.InnerslothAccountVerified = true;
            if (triggerReloginOnSuccess) {
                State.PendingInnerslothLogin = true;
            }
            State.Save();
            __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
                                "microG async token refresh succeeded (email=%s, len=%zu)",
                                email.c_str(), token.size());
            if (restartOnSuccess) {
                g_microGRefreshing.store(false);
                AndroidInput::RestartApp();
                return;
            }
        } else {
            __android_log_print(ANDROID_LOG_WARN, "SickoMenu",
                                "microG async token refresh failed: %s", err.c_str());
        }
        g_microGRefreshing.store(false);
    }).detach();
}

bool AndroidInput::IsMicroGRefreshInProgress() {
    return g_microGRefreshing.load();
}

std::string AndroidInput::GetLastMicroGError() {
    std::lock_guard<std::mutex> lock(g_microGMtx);
    return g_microGLastError;
}

std::string AndroidInput::GetLastMicroGStatus() {
    std::lock_guard<std::mutex> lock(g_microGMtx);
    return g_microGLastStatus;
}

bool AndroidInput::ConsumeDoubleTap(float& normX, float& normY) {
    std::lock_guard<std::mutex> lock(g_touch.mtx);
    if (!g_touch.pendingDoubleTap) return false;
    auto sinceHudMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - g_touch.lastGameHudTouchTime).count();
    g_touch.pendingDoubleTap = false;
    if (sinceHudMs >= 0 && sinceHudMs < 400) {
        return false;
    }
    normX = g_touch.doubleTapNormX;
    normY = g_touch.doubleTapNormY;
    return true;
}

void AndroidInput::NotifyGameHudTouch() {
    std::lock_guard<std::mutex> lock(g_touch.mtx);
    g_touch.hasLastGameTap = false;
    g_touch.pendingDoubleTap = false;
    g_touch.lastGameHudTouchTime = std::chrono::steady_clock::now();
}

// Optional JNI bridge entry points for APK smali / Java integration
extern "C" JNIEXPORT jboolean JNICALL
Java_com_sickomenu_SickoBridge_onTouchEvent(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    bool wasCaptured = false;
    {
        std::lock_guard<std::mutex> lock(g_touch.mtx);
        wasCaptured = g_touch.capturedByUi;
    }
    AndroidInput::HandleTouchEvent(action, x, y);
    bool isCaptured = false;
    {
        std::lock_guard<std::mutex> lock(g_touch.mtx);
        isCaptured = g_touch.capturedByUi;
    }
    // Consume the event ONLY if this touch gesture started inside an interactive SickoMenu window
    return (isCaptured || wasCaptured) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_sickomenu_SickoBridge_onPinchEvent(JNIEnv*, jclass, jint action, jfloat normDist) {
    std::lock_guard<std::mutex> lock(g_touch.mtx);
    if (action != 0 || normDist <= 0.01f) {
        g_touch.pinchActive = false;
        return;
    }

    if (State.PanicMode || State.ShowMenu || State.InMeeting || !State.EnableZoom || (!IsInGame() && !IsInLobby())) {
        g_touch.pinchActive = false;
        return;
    }

    if (!g_touch.pinchActive) {
        g_touch.pinchActive = true;
        g_touch.lastPinchDist = normDist;
        return;
    }

    float delta = normDist - g_touch.lastPinchDist;
    g_touch.lastPinchDist = normDist;
    if (std::abs(delta) > 0.025f && std::abs(delta) < 0.5f) {
        // Suppress double-tap TP only when user is actively pinching/spreading
        g_touch.hasLastGameTap = false;
        g_touch.pendingDoubleTap = false;
        g_touch.lastGameHudTouchTime = std::chrono::steady_clock::now();
        // Pinch OUT (fingers apart, delta > 0) = zoom IN (smaller CameraHeight)
        // Pinch IN (fingers together, delta < 0) = zoom OUT (larger CameraHeight)
        State.CameraHeight -= delta * 6.0f;
        if (State.CameraHeight < 1.0f) State.CameraHeight = 1.0f;
        if (State.CameraHeight > 6.0f) State.CameraHeight = 6.0f;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_sickomenu_SickoBridge_onKeyEvent(JNIEnv*, jclass, jint keyCode, jboolean isDown) {
    AndroidInput::HandleKeyEvent(keyCode, isDown == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_sickomenu_SickoBridge_toggleMenu(JNIEnv*, jclass) {
    if (!State.InnerslothAccountVerified) {
        State.ShowMenu = true;
        State.PanicMode = false;
        return;
    }
    State.ShowMenu = !State.ShowMenu;
    if (State.ShowMenu) State.PanicMode = false;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_sickomenu_SickoBridge_onKeyChar(JNIEnv*, jclass, jint keyCode, jint unicodeChar) {
    if (!State.ImGuiInitialized || !g_lastWantTextInput) {
        return JNI_FALSE;
    }
    std::lock_guard<std::mutex> lock(g_touch.mtx);
    if (keyCode == 67) { // KEYCODE_DEL (Backspace)
        g_touch.pendingBackspace = 2;
        return JNI_TRUE;
    }
    if (keyCode == 66) { // KEYCODE_ENTER
        g_touch.pendingEnter = 2;
        return JNI_TRUE;
    }
    if (unicodeChar >= 32 && unicodeChar < 0x10000) {
        g_touch.pendingChars.push_back(static_cast<unsigned int>(unicodeChar));
        return JNI_TRUE;
    }
    return JNI_FALSE;
}

#endif // __ANDROID__
