#ifdef __ANDROID__

#include <jni.h>
#include <GLES3/gl3.h>
#include <imgui/imgui.h>
#include "imgui_impl_opengl3.h"
#include <android/log.h>
#include <mutex>
#include <string>
#include <cmath>
#include <algorithm>
#include <chrono>

// Implemented in android_main.cpp
extern void StartSickoMenuOnce();

namespace {

struct LauncherTouchEvent {
    int action; // 0=DOWN, 1=UP, 2=MOVE, 3=CANCEL
    float x;
    float y;
};

struct LauncherState {
    std::mutex mtx;
    ImGuiContext* ctx = nullptr;
    bool glInitialized = false;
    int width = 1080;
    int height = 2400;
    float density = 2.75f;
    std::chrono::steady_clock::time_point lastFrameTime = std::chrono::steady_clock::now();
    bool hasLastFrame = false;

    // Touch state
    bool pointerDown = false;
    float pointerX = -1.0f;
    float pointerY = -1.0f;
    bool pendingRelease = false;
    int framesSinceRelease = 0;
};

LauncherState g_launcher;

void ApplyLauncherTheme(float scale) {
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    style.WindowRounding = 18.0f * scale;
    style.ChildRounding = 14.0f * scale;
    style.FrameRounding = 14.0f * scale;
    style.GrabRounding = 10.0f * scale;
    style.WindowBorderSize = 1.5f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(22.0f * scale, 22.0f * scale);
    style.FramePadding = ImVec2(16.0f * scale, 14.0f * scale);
    style.ItemSpacing = ImVec2(12.0f * scale, 14.0f * scale);

    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg]        = ImVec4(0.086f, 0.102f, 0.145f, 0.96f);
    c[ImGuiCol_ChildBg]         = ImVec4(0.110f, 0.133f, 0.188f, 0.90f);
    c[ImGuiCol_Border]          = ImVec4(0.220f, 0.265f, 0.360f, 0.65f);
    c[ImGuiCol_Text]            = ImVec4(0.950f, 0.965f, 0.990f, 1.00f);
    c[ImGuiCol_TextDisabled]    = ImVec4(0.580f, 0.630f, 0.720f, 1.00f);
    c[ImGuiCol_Separator]       = ImVec4(0.250f, 0.300f, 0.400f, 0.55f);
    c[ImGuiCol_Button]          = ImVec4(0.160f, 0.200f, 0.285f, 1.00f);
    c[ImGuiCol_ButtonHovered]   = ImVec4(0.210f, 0.260f, 0.365f, 1.00f);
    c[ImGuiCol_ButtonActive]    = ImVec4(0.130f, 0.165f, 0.235f, 1.00f);
}

void DrawCenteredText(const char* text, ImVec4 color, float fontScale = 1.0f) {
    ImGui::SetWindowFontScale(fontScale);
    float textW = ImGui::CalcTextSize(text).x;
    float availW = ImGui::GetContentRegionAvail().x;
    if (textW < availW) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availW - textW) * 0.5f);
    }
    ImGui::TextColored(color, "%s", text);
    ImGui::SetWindowFontScale(1.0f);
}

bool DrawActionCardButton(const char* id, const char* title, const char* subtitle,
                          ImVec4 bg, ImVec4 bgActive, ImVec4 border,
                          float height, float scale) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 size(w, height);

    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, bgActive);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    bool clicked = ImGui::Button(id, size);
    ImGui::PopStyleColor(4);

    // Draw custom centered title + subtitle inside the button
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    float titleSize = font->FontSize * 1.15f;
    float subSize = font->FontSize * 0.78f;

    ImVec2 tSz = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, title);
    ImVec2 sSz = font->CalcTextSizeA(subSize, FLT_MAX, 0.0f, subtitle);

    float totalH = tSz.y + (4.0f * scale) + sSz.y;
    float startY = pos.y + (height - totalH) * 0.5f;

    dl->AddText(font, titleSize,
                ImVec2(pos.x + (w - tSz.x) * 0.5f, startY),
                IM_COL32(255, 255, 255, 255), title);
    dl->AddText(font, subSize,
                ImVec2(pos.x + (w - sSz.x) * 0.5f, startY + tSz.y + 4.0f * scale),
                IM_COL32(225, 232, 245, 215), subtitle);

    return clicked;
}

void CleanupLauncherLocked() {
    if (g_launcher.ctx) {
        ImGuiContext* prev = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(g_launcher.ctx);
        if (g_launcher.glInitialized) {
            ImGui_ImplOpenGL3_Shutdown();
            g_launcher.glInitialized = false;
        }
        ImGui::DestroyContext(g_launcher.ctx);
        g_launcher.ctx = nullptr;
        if (prev != g_launcher.ctx) {
            ImGui::SetCurrentContext(prev);
        }
    }
}

} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_sickomenu_SickoLauncherActivity_nativeStartSickoMod(JNIEnv*, jclass) {
    __android_log_print(ANDROID_LOG_INFO, "SickoLauncher", "nativeStartSickoMod() called -> starting SickoMenu");
    StartSickoMenuOnce();
}

JNIEXPORT void JNICALL
Java_com_sickomenu_SickoLauncherActivity_nativeLauncherInit(JNIEnv*, jclass, jfloat density) {
    std::lock_guard<std::mutex> lock(g_launcher.mtx);
    CleanupLauncherLocked();

    g_launcher.density = (density > 0.5f && density < 8.0f) ? density : 2.75f;
    g_launcher.ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_launcher.ctx);

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    // Build crisp scaled default font for portrait mobile screens
    ImFontConfig cfg;
    cfg.SizePixels = std::round(15.0f * g_launcher.density);
    if (cfg.SizePixels < 24.0f) cfg.SizePixels = 24.0f;
    if (cfg.SizePixels > 64.0f) cfg.SizePixels = 64.0f;
    io.Fonts->AddFontDefault(&cfg);
    io.Fonts->Build();

    ApplyLauncherTheme(g_launcher.density * 0.55f);

    g_launcher.glInitialized = ImGui_ImplOpenGL3_Init("#version 300 es");
    g_launcher.hasLastFrame = false;
    g_launcher.pointerDown = false;
    g_launcher.pendingRelease = false;

    __android_log_print(ANDROID_LOG_INFO, "SickoLauncher",
                        "ImGui portrait launcher initialized (density=%.2f, fontPx=%.1f, gl=%d)",
                        g_launcher.density, cfg.SizePixels, g_launcher.glInitialized ? 1 : 0);
}

JNIEXPORT void JNICALL
Java_com_sickomenu_SickoLauncherActivity_nativeLauncherResize(JNIEnv*, jclass, jint width, jint height) {
    std::lock_guard<std::mutex> lock(g_launcher.mtx);
    if (width > 0 && height > 0) {
        g_launcher.width = width;
        g_launcher.height = height;
    }
    glViewport(0, 0, g_launcher.width, g_launcher.height);
}

JNIEXPORT void JNICALL
Java_com_sickomenu_SickoLauncherActivity_nativeLauncherTouch(JNIEnv*, jclass, jint action, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lock(g_launcher.mtx);
    g_launcher.pointerX = x;
    g_launcher.pointerY = y;
    if (action == 0 || action == 2) { // ACTION_DOWN / ACTION_MOVE
        g_launcher.pointerDown = true;
        g_launcher.pendingRelease = false;
    } else if (action == 1 || action == 3) { // ACTION_UP / ACTION_CANCEL
        g_launcher.pendingRelease = true;
    }
}

JNIEXPORT jint JNICALL
Java_com_sickomenu_SickoLauncherActivity_nativeLauncherRender(
    JNIEnv* env, jclass, jboolean microGInstalled, jstring jMicroGPkg, jboolean hasAccountsPerm) {
    std::lock_guard<std::mutex> lock(g_launcher.mtx);
    if (!g_launcher.ctx || !g_launcher.glInitialized) return 0;

    std::string microGPkg;
    if (jMicroGPkg) {
        const char* utf = env->GetStringUTFChars(jMicroGPkg, nullptr);
        if (utf) {
            microGPkg = utf;
            env->ReleaseStringUTFChars(jMicroGPkg, utf);
        }
    }

    ImGui::SetCurrentContext(g_launcher.ctx);
    ImGuiIO& io = ImGui::GetIO();

    auto now = std::chrono::steady_clock::now();
    float dt = 1.0f / 60.0f;
    if (g_launcher.hasLastFrame) {
        dt = std::chrono::duration<float>(now - g_launcher.lastFrameTime).count();
        if (dt <= 0.0001f || dt > 0.25f) dt = 1.0f / 60.0f;
    }
    g_launcher.lastFrameTime = now;
    g_launcher.hasLastFrame = true;

    io.DeltaTime = dt;
    io.DisplaySize = ImVec2(static_cast<float>(g_launcher.width), static_cast<float>(g_launcher.height));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

    if (g_launcher.pointerX >= 0.0f && g_launcher.pointerY >= 0.0f) {
        io.MousePos = ImVec2(g_launcher.pointerX, g_launcher.pointerY);
    }
    io.MouseDown[0] = g_launcher.pointerDown;
    if (g_launcher.pendingRelease) {
        g_launcher.pointerDown = false;
        g_launcher.pendingRelease = false;
        g_launcher.framesSinceRelease = 1;
    } else if (g_launcher.framesSinceRelease > 0) {
        g_launcher.framesSinceRelease++;
        if (g_launcher.framesSinceRelease > 2) {
            io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
            g_launcher.framesSinceRelease = 0;
        }
    }

    glViewport(0, 0, g_launcher.width, g_launcher.height);
    glClearColor(0.047f, 0.055f, 0.082f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    const float W = static_cast<float>(g_launcher.width);
    const float H = static_cast<float>(g_launcher.height);
    const float scale = g_launcher.density * 0.55f;

    // Subtle background radial accent glow
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    bg->AddRectFilledMultiColor(
        ImVec2(0, 0), ImVec2(W, H),
        IM_COL32(18, 12, 24, 255),
        IM_COL32(10, 14, 24, 255),
        IM_COL32(10, 12, 18, 255),
        IM_COL32(22, 10, 18, 255)
    );
    bg->AddCircleFilled(ImVec2(W * 0.5f, H * 0.16f), W * 0.45f, IM_COL32(215, 42, 68, 22), 48);

    // Portrait centered launcher card
    float cardW = std::min(W * 0.90f, 520.0f * scale);
    float cardH = std::min(H * 0.82f, 640.0f * scale);
    float cardX = (W - cardW) * 0.5f;
    float cardY = (H - cardH) * 0.5f;

    ImGui::SetNextWindowPos(ImVec2(cardX, cardY), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(cardW, cardH), ImGuiCond_Always);

    int actionOut = 0;
    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##SickoLauncherCard", nullptr, flags)) {
        ImGui::Dummy(ImVec2(0, 10.0f * scale));
        DrawCenteredText("SICKOMENU", ImVec4(1.0f, 0.29f, 0.36f, 1.0f), 1.65f);
        DrawCenteredText("AMONG US  •  ANDROID LAUNCHER", ImVec4(0.66f, 0.71f, 0.82f, 1.0f), 0.78f);

        ImGui::Dummy(ImVec2(0, 10.0f * scale));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 10.0f * scale));

        // microG Status box
        float statusH = 66.0f * scale;
        if (ImGui::BeginChild("##MicroGStatusBox", ImVec2(0, statusH), true, ImGuiWindowFlags_NoScrollbar)) {
            if (microGInstalled == JNI_TRUE) {
                DrawCenteredText("microG Detected (Permanent Google Login Ready)",
                                 ImVec4(0.32f, 0.92f, 0.54f, 1.0f), 0.84f);
                std::string detail = microGPkg + (hasAccountsPerm == JNI_TRUE
                    ? "  •  Accounts OK"
                    : "  •  Tap Modded to grant Accounts");
                DrawCenteredText(detail.c_str(), ImVec4(0.68f, 0.75f, 0.86f, 1.0f), 0.72f);
            } else {
                DrawCenteredText("microG (ReVanced GmsCore) Not Installed",
                                 ImVec4(1.0f, 0.72f, 0.28f, 1.0f), 0.84f);
                DrawCenteredText("Install GmsCore for permanent Google login",
                                 ImVec4(0.68f, 0.75f, 0.86f, 1.0f), 0.72f);
            }
        }
        ImGui::EndChild();

        ImGui::Dummy(ImVec2(0, 14.0f * scale));

        // Primary Button: Modded
        if (DrawActionCardButton(
                "##PlayModdedBtn",
                "PLAY WITH SICKOMENU",
                "Modded mode  •  ImGui overlay, HUD & microG",
                ImVec4(0.79f, 0.16f, 0.25f, 1.0f),
                ImVec4(0.64f, 0.11f, 0.19f, 1.0f),
                ImVec4(1.00f, 0.42f, 0.48f, 0.90f),
                86.0f * scale, scale)) {
            actionOut = 1;
        }

        ImGui::Dummy(ImVec2(0, 8.0f * scale));

        // Secondary Button: Vanilla
        if (DrawActionCardButton(
                "##PlayVanillaBtn",
                "PLAY VANILLA",
                "Clean Among Us  •  No mod, no hooks",
                ImVec4(0.15f, 0.21f, 0.33f, 1.0f),
                ImVec4(0.11f, 0.16f, 0.26f, 1.0f),
                ImVec4(0.30f, 0.42f, 0.64f, 0.85f),
                82.0f * scale, scale)) {
            actionOut = 2;
        }

        ImGui::Dummy(ImVec2(0, 8.0f * scale));

        // Utility Button: microG
        if (DrawActionCardButton(
                "##MicroGBtn",
                microGInstalled == JNI_TRUE ? "OPEN MICROG SETTINGS" : "INSTALL REVANCED GMSCORE",
                microGInstalled == JNI_TRUE
                    ? "Manage your Google account in microG"
                    : "Download official ReVanced GmsCore APK",
                ImVec4(0.11f, 0.14f, 0.20f, 1.0f),
                ImVec4(0.08f, 0.10f, 0.15f, 1.0f),
                ImVec4(0.24f, 0.29f, 0.40f, 0.75f),
                70.0f * scale, scale)) {
            actionOut = 3;
        }

        // Bottom footer pinned near bottom of card
        float remY = ImGui::GetContentRegionAvail().y;
        if (remY > 28.0f * scale) {
            ImGui::Dummy(ImVec2(0, remY - 26.0f * scale));
        }
        DrawCenteredText("SickoMenu Android v1.0.1  •  arm64-v8a  •  ImGui",
                         ImVec4(0.45f, 0.50f, 0.60f, 0.90f), 0.72f);
    }
    ImGui::End();

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    return actionOut;
}

JNIEXPORT void JNICALL
Java_com_sickomenu_SickoLauncherActivity_nativeLauncherShutdown(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(g_launcher.mtx);
    CleanupLauncherLocked();
    __android_log_print(ANDROID_LOG_INFO, "SickoLauncher", "ImGui portrait launcher shut down cleanly");
}

} // extern "C"

#endif // __ANDROID__
