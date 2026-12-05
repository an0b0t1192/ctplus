#ifdef __ANDROID__

#include "pch-il2cpp.h"
#include "DirectX.h"
#include "Renderer.hpp"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"
#include "imgui_impl_opengl3.h"
#include "android_input.h"
#include "keybinds.h"
#include "menu.hpp"
#include "radar.hpp"
#include "replay.hpp"
#include "esp.hpp"
#include "toasts.hpp"
#include "state.hpp"
#include "theme.hpp"
#include "logger.h"
#include "resource_data.h"
#include "game.h"
#include "console.hpp"
#include "profiler.h"
#include "utility.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <chrono>
#include <filesystem>
#include <string>

HWND DirectX::window = nullptr;
HANDLE DirectX::hRenderSemaphore = nullptr;
constexpr DWORD MAX_RENDER_THREAD_COUNT = 5;

std::vector<MapTexture> maps = std::vector<MapTexture>();
std::unordered_map<ICON_TYPES, IconTexture> icons;

using EglSwapBuffersFn = EGLBoolean (*)(EGLDisplay dpy, EGLSurface surface);
using EglSwapBuffersWithDamageFn = EGLBoolean (*)(EGLDisplay dpy, EGLSurface surface, const EGLint* rects, EGLint n_rects);
static EglSwapBuffersFn oEglSwapBuffers = nullptr;
static EglSwapBuffersWithDamageFn oEglSwapBuffersWithDamage = nullptr;
static int g_surfaceWidth = 1920;
static int g_surfaceHeight = 1080;
static std::chrono::steady_clock::time_point g_lastFrameTime;
static std::string g_imguiIniPath;

typedef struct Cache {
    ImGuiWindow* Window = nullptr;
    ImVec2 Winsize;
} cache_t;
static cache_t s_Cache;


// CoreTools launcher overlay. This is additive: the original SickoMenu UI and
// its rendering path remain unchanged.
static bool g_coreToolsOpen = false;

static void BanEveryoneFromCoreTools() {
    if (!IsInMultiplayerGame()) return;
    if (!Game::pAmongUsClient || *Game::pAmongUsClient == nullptr) return;
    if (!Game::pLocalPlayer || *Game::pLocalPlayer == nullptr) return;

    const auto hostId = ((app::InnerNetClient*)(*Game::pAmongUsClient))->fields.HostId;

    State.selectedPlayer = {};
    State.selectedPlayers.clear();

    for (auto pc : GetAllPlayerControl()) {
        if (pc == nullptr || pc == *Game::pLocalPlayer) continue;
        if (pc->fields._.NetId == hostId) continue;
        auto pd = GetPlayerData(pc);
        if (pd == nullptr || pd->fields.Disconnected) continue;

        State.rpcQueue.push(new AttemptToBan(pc));
    }
}

static void RenderCoreToolsOverlay() {
    ImGuiIO& io = ImGui::GetIO();
    const float scale = std::clamp(State.dpiScale, 0.75f, 2.5f);
    const float buttonSize = 54.0f * scale;
    const float margin = 16.0f * scale;

    // CoreTools watermark - always visible
ImGui::SetNextWindowPos(
    ImVec2(12.0f * scale, 12.0f * scale),
    ImGuiCond_Always
);

ImGui::SetNextWindowBgAlpha(0.0f);

if (ImGui::Begin(
    "##CoreToolsWatermark",
    nullptr,
    ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoInputs |
    ImGuiWindowFlags_NoBackground |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_AlwaysAutoResize
)) {
    ImGui::TextColored(
        ImVec4(1.0f, 0.15f, 0.15f, 0.55f),
        "CoreTools by Wldv v0.2 Alpha"
    );
}
ImGui::End();

    // Persistent translucent D launcher in the lower-left corner.
    ImGui::SetNextWindowPos(ImVec2(margin, io.DisplaySize.y - buttonSize - margin), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(buttonSize, buttonSize), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    const ImGuiWindowFlags launcherFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoBackground;
    if (ImGui::Begin("##CoreToolsDLauncher", nullptr, launcherFlags)) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, buttonSize * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.08f, 0.08f, 0.52f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.18f, 0.18f, 0.72f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.25f, 0.25f, 0.25f, 0.82f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 0.92f));
        if (ImGui::Button("D", ImVec2(buttonSize, buttonSize))) {
            g_coreToolsOpen = !g_coreToolsOpen;
        }
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    if (!g_coreToolsOpen) return;

    const float panelW = std::min(io.DisplaySize.x - 2.0f * margin, 390.0f * scale);
    const float panelH = std::min(io.DisplaySize.y - 2.0f * margin, 290.0f * scale);
    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - panelW) * 0.5f,
                                   (io.DisplaySize.y - panelH) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * scale, 14.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * scale);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.36f, 0.36f, 0.36f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.10f, 0.10f, 0.10f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.93f, 0.20f, 0.18f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.29f, 0.26f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.76f, 0.13f, 0.12f, 1.0f));

    if (ImGui::Begin("##CoreToolsPanel", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const float headerH = 64.0f * scale;
        draw->AddRectFilled(p, ImVec2(p.x + panelW, p.y + headerH),
                            IM_COL32(0, 0, 0, 255));
        ImGui::SetCursorPosY(5.0f * scale);
        ImGui::SetWindowFontScale(1.55f);
        ImGui::SetCursorPosX((panelW - ImGui::CalcTextSize("CoreTools").x * 1.55f) * 0.5f);
        ImGui::TextUnformatted("CoreTools");
        ImGui::SetWindowFontScale(0.90f);
        ImGui::SetCursorPosX((panelW - ImGui::CalcTextSize("By Wldv").x * 0.90f) * 0.5f);
        ImGui::TextColored(ImVec4(1.0f, 0.12f, 0.16f, 1.0f), "By Wldv");
        ImGui::SetWindowFontScale(1.0f);

        ImGui::SetCursorPosY(headerH + 18.0f * scale);
        if (ImGui::Button("Open SickoMenu", ImVec2(-1.0f, 50.0f * scale))) {
            g_coreToolsOpen = false;
            State.ShowMenu = true;
            State.PanicMode = false;
        }

        ImGui::Dummy(ImVec2(0.0f, 8.0f * scale));

        const bool canBanEveryone = IsInMultiplayerGame();
        if (!canBanEveryone) {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.45f);
        }
        if (ImGui::Button("Ban Everyone", ImVec2(-1.0f, 50.0f * scale))) {
            if (canBanEveryone) {
                BanEveryoneFromCoreTools();
            }
        }
        if (!canBanEveryone) {
            ImGui::PopStyleVar();
        }

        ImGui::SetCursorPosY(panelH - 34.0f * scale);
        ImGui::SetCursorPosX(panelW - 58.0f * scale);
        if (ImGui::SmallButton("Close")) {
            g_coreToolsOpen = false;
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);
}

ImVec2 DirectX::GetWindowSize(bool /*fullScreenCheck*/) {
    // Always return the actual OpenGL ES surface dimensions matching ImGui's DisplaySize
    if (g_surfaceWidth > 0 && g_surfaceHeight > 0) {
        return { static_cast<float>(g_surfaceWidth), static_cast<float>(g_surfaceHeight) };
    }
    if (app::Screen_get_width != nullptr && app::Screen_get_height != nullptr) {
        int w = app::Screen_get_width(nullptr);
        int h = app::Screen_get_height(nullptr);
        if (w > 0 && h > 0) {
            return { static_cast<float>(w), static_cast<float>(h) };
        }
    }
    return { 1145.0f, 540.0f };
}

static bool CanDrawEsp() {
    return (!State.PanicMode && IsInGame() || IsInLobby()) && State.ShowEsp &&
           ((!State.InMeeting && !State.InExileUI) || !State.HideEsp_During_Meetings);
}

static bool CanDrawRadar() {
    return !State.PanicMode && IsInGame() && State.ShowRadar &&
           (!State.InMeeting || !State.HideRadar_During_Meetings);
}

static bool CanDrawReplay() {
    return !State.PanicMode && IsInGame() && State.ShowReplay;
}

static void RebuildFontAndroid() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const char* candidateFonts[] = {
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/NotoSans-Regular.ttf",
        "/system/fonts/DroidSans.ttf"
    };

    // Rasterize at custom MenuFontDpi supersampling (1.0x in Low-End Mode to cut font VRAM by 75%)
    float supersample = State.LowEndMode ? 1.0f : std::clamp(State.MenuFontDpi, 1.0f, 3.0f);
    float rawFontSize = 16.0f * State.dpiScale * supersample;
    float fontSize = std::round(std::clamp(rawFontSize, 16.0f, State.LowEndMode ? 48.0f : 128.0f));
    float effectiveScale = (16.0f * State.dpiScale) / fontSize;

    ImFontConfig cfg;
    cfg.OversampleH = State.LowEndMode ? 1 : 2;
    cfg.OversampleV = State.LowEndMode ? 1 : 2;
    cfg.PixelSnapH = true;

    bool loaded = false;
    for (const char* fontPath : candidateFonts) {
        if (std::filesystem::exists(fontPath)) {
            if (io.Fonts->AddFontFromFileTTF(fontPath, fontSize, &cfg) != nullptr) {
                loaded = true;
                break;
            }
        }
    }
    if (!loaded) {
        cfg.SizePixels = fontSize;
        io.Fonts->AddFontDefault(&cfg);
    }

    io.FontGlobalScale = effectiveScale;
    io.Fonts->Build();
    ImGui_ImplOpenGL3_DestroyFontsTexture();
    ImGui_ImplOpenGL3_CreateFontsTexture();
}

static bool g_mapTexturesLoaded = false;
static void EnsureMapTexturesLoaded() {
    if (g_mapTexturesLoaded) return;
    g_mapTexturesLoaded = true;

    maps.clear();
    maps.push_back({ D3D11Image(Resource(IDB_PNG1), nullptr), 277.F, 77.F, 11.5F });
    maps.push_back({ D3D11Image(Resource(IDB_PNG2), nullptr), 115.F, 240.F, 9.25F });
    maps.push_back({ D3D11Image(Resource(IDB_PNG3), nullptr), 8.F, 21.F, 10.F });
    maps.push_back({ D3D11Image(Resource(IDB_PNG4), nullptr), 162.F, 107.F, 6.F });
    maps.push_back({ D3D11Image(Resource(IDB_PNG15), nullptr), 237.F, 140.F, 8.5F });

    icons.clear();
    icons.insert({ ICON_TYPES::VENT_IN, { D3D11Image(Resource(IDB_PNG5), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::VENT_OUT, { D3D11Image(Resource(IDB_PNG6), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::KILL, { D3D11Image(Resource(IDB_PNG7), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::REPORT, { D3D11Image(Resource(IDB_PNG8), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::TASK, { D3D11Image(Resource(IDB_PNG9), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::PLAYER, { D3D11Image(Resource(IDB_PNG10), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::CROSS, { D3D11Image(Resource(IDB_PNG11), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::DEAD, { D3D11Image(Resource(IDB_PNG12), nullptr), 0.02f } });
    icons.insert({ ICON_TYPES::PLAY, { D3D11Image(Resource(IDB_PNG13), nullptr), 0.55f } });
    icons.insert({ ICON_TYPES::PAUSE, { D3D11Image(Resource(IDB_PNG14), nullptr), 0.55f } });
    icons.insert({ ICON_TYPES::PLAYERVISOR, { D3D11Image(Resource(IDB_PNG16), nullptr), 0.02f } });
}

static bool InitImGuiAndroid() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    g_imguiIniPath = std::string(Android_GetAppDataDir()) + "/SickoMenu/imgui.ini";
    io.IniFilename = g_imguiIniPath.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    io.KeyMap[ImGuiKey_Tab] = VK_TAB;
    io.KeyMap[ImGuiKey_LeftArrow] = VK_LEFT;
    io.KeyMap[ImGuiKey_RightArrow] = VK_RIGHT;
    io.KeyMap[ImGuiKey_UpArrow] = VK_UP;
    io.KeyMap[ImGuiKey_DownArrow] = VK_DOWN;
    io.KeyMap[ImGuiKey_Home] = VK_HOME;
    io.KeyMap[ImGuiKey_End] = VK_END;
    io.KeyMap[ImGuiKey_Delete] = VK_DELETE;
    io.KeyMap[ImGuiKey_Backspace] = VK_BACK;
    io.KeyMap[ImGuiKey_Space] = VK_SPACE;
    io.KeyMap[ImGuiKey_Enter] = VK_RETURN;
    io.KeyMap[ImGuiKey_Escape] = VK_ESCAPE;

    // Auto-scale ImGui layout to fit the GL surface height comfortably on mobile
    float autoScale = static_cast<float>(g_surfaceHeight) / 620.0f;
    if (autoScale < 0.75f) autoScale = 0.75f;
    if (autoScale > 1.5f) autoScale = 1.5f;
    State.dpiScale = autoScale;

    ImGui_ImplOpenGL3_Init("#version 300 es");
    RebuildFontAndroid();

    // Map & icon PNGs are lazy-loaded in EnsureMapTexturesLoaded() only when Radar/Replay opens (saves VRAM on low-end devices)

    DirectX::hRenderSemaphore = CreateSemaphore(
        nullptr,
        MAX_RENDER_THREAD_COUNT,
        MAX_RENDER_THREAD_COUNT,
        nullptr);

    g_lastFrameTime = std::chrono::steady_clock::now();
    return true;
}

static void RenderImGuiFrameAndroid(EGLDisplay dpy, EGLSurface surface) {
    static thread_local bool s_il2cppAttached = false;
    if (!s_il2cppAttached && il2cpp_domain_get && il2cpp_thread_attach) {
        Il2CppDomain* dom = il2cpp_domain_get();
        if (dom) {
            il2cpp_thread_attach(dom);
            s_il2cppAttached = true;
            __android_log_print(ANDROID_LOG_INFO, "SickoMenu", "RenderThread attached to IL2CPP domain");
        }
    }

    eglQuerySurface(dpy, surface, EGL_WIDTH, &g_surfaceWidth);
    eglQuerySurface(dpy, surface, EGL_HEIGHT, &g_surfaceHeight);
    if (g_surfaceWidth <= 0 || g_surfaceHeight <= 0) return;

    if (!State.ImGuiInitialized) {
        if (InitImGuiAndroid()) {
            State.ImGuiInitialized = true;
            __android_log_print(ANDROID_LOG_INFO, "SickoMenu",
                                "OpenGL ES 3 ImGui initialized! Surface: %dx%d",
                                g_surfaceWidth, g_surfaceHeight);
        } else {
            return;
        }
    }

    if (!Profiler::HasInitialized) {
        Profiler::InitProfiling();
    }

    WaitForSingleObject(DirectX::hRenderSemaphore, INFINITE);

    if (State.dpiChanged) {
        State.dpiChanged = false;
        RebuildFontAndroid();
    }

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(g_surfaceWidth), static_cast<float>(g_surfaceHeight));
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - g_lastFrameTime).count();
    g_lastFrameTime = now;
    io.DeltaTime = (dt > 0.0f && dt < 0.5f) ? dt : (1.0f / 60.0f);

    AndroidInput::PollUnityTouch(io.DisplaySize.x, io.DisplaySize.y);

    ApplyTheme();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();

    if (State.PanicMode && State.TempPanicMode && Game::pAmongUsClient && *Game::pAmongUsClient == nullptr) {
        State.PanicMode = false;
        State.TempPanicMode = false;
    }

    if (!State.InnerslothAccountVerified) {
        State.PanicMode = false;
        State.ShowMenu = true;
    }

    if (!State.PanicMode && State.ShowMenu) {
        ImGuiRenderer::Submit([]() { Menu::Render(); });
    }

    if (!State.PanicMode && State.ShowConsole) {
        ImGuiRenderer::Submit([]() { ConsoleGui::Render(); });
    }

    if (!State.PanicMode) {
        ImGuiRenderer::Submit([]() { Toasts::Render(); });
    }

    if (CanDrawEsp()) {
        ImGuiRenderer::Submit([&]() {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f * State.dpiScale);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, { 0.0f, 0.0f, 0.0f, 0.0f });
            ImGui::Begin("BackBuffer", reinterpret_cast<bool*>(true),
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollbar);

            s_Cache.Winsize = DirectX::GetWindowSize();
            s_Cache.Window = ImGui::GetCurrentWindow();
            ImGui::SetWindowPos({ 0.f, 0.f }, ImGuiCond_Always);
            ImGui::SetWindowSize(s_Cache.Winsize, ImGuiCond_Always);

            Esp::Render();
            s_Cache.Window->DrawList->PushClipRectFullScreen();

            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
            ImGui::End();
        });
    }

    if (CanDrawRadar()) {
        EnsureMapTexturesLoaded();
        ImGuiRenderer::Submit([]() { Radar::Render(); });
    }
    State.HoveringOverAnyWindowButRadar = false;

    if (CanDrawReplay()) {
        EnsureMapTexturesLoaded();
        ImGuiRenderer::Submit([]() { Replay::Render(); });
    }

    ImGuiRenderer::ExecuteQueue();

    // Render customizable floating HUD buttons and the draggable circle toggle on top
    AndroidInput::RenderHudButtons();
    AndroidInput::RenderFloatingToggle();
    RenderCoreToolsOverlay();

    ImGui::EndFrame();
    AndroidInput::UpdateInteractiveRects(io.DisplaySize.x, io.DisplaySize.y);
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    ReleaseSemaphore(DirectX::hRenderSemaphore, 1, nullptr);
}

static thread_local bool g_inSwap = false;

static EGLBoolean dEglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    if (!g_inSwap) {
        g_inSwap = true;
        RenderImGuiFrameAndroid(dpy, surface);
        EGLBoolean res = oEglSwapBuffers(dpy, surface);
        g_inSwap = false;
        return res;
    }
    return oEglSwapBuffers(dpy, surface);
}

static EGLBoolean dEglSwapBuffersWithDamage(EGLDisplay dpy, EGLSurface surface, const EGLint* rects, EGLint n_rects) {
    if (!g_inSwap) {
        g_inSwap = true;
        RenderImGuiFrameAndroid(dpy, surface);
        EGLBoolean res = oEglSwapBuffersWithDamage(dpy, surface, rects, n_rects);
        g_inSwap = false;
        return res;
    }
    return oEglSwapBuffersWithDamage(dpy, surface, rects, n_rects);
}

// Exported hooks used by hooks/_hooks.cpp on Android
void* Android_GetEglSwapBuffersTarget() {
    void* libEgl = dlopen("libEGL.so", RTLD_NOW | RTLD_NOLOAD);
    if (!libEgl) libEgl = dlopen("libEGL.so", RTLD_NOW);
    if (!libEgl) return nullptr;
    oEglSwapBuffers = reinterpret_cast<EglSwapBuffersFn>(dlsym(libEgl, "eglSwapBuffers"));
    __android_log_print(ANDROID_LOG_INFO, "SickoMenu", "eglSwapBuffers = %p", reinterpret_cast<void*>(oEglSwapBuffers));
    return reinterpret_cast<void*>(oEglSwapBuffers);
}

void** Android_GetEglSwapBuffersOriginalPtr() {
    return reinterpret_cast<void**>(&oEglSwapBuffers);
}

void* Android_GetEglSwapBuffersDetour() {
    return reinterpret_cast<void*>(&dEglSwapBuffers);
}

void* Android_GetEglSwapBuffersWithDamageTarget() {
    void* libEgl = dlopen("libEGL.so", RTLD_NOW | RTLD_NOLOAD);
    if (!libEgl) libEgl = dlopen("libEGL.so", RTLD_NOW);
    if (!libEgl) return nullptr;
    void* fn = dlsym(libEgl, "eglSwapBuffersWithDamageKHR");
    if (!fn) fn = reinterpret_cast<void*>(eglGetProcAddress("eglSwapBuffersWithDamageKHR"));
    oEglSwapBuffersWithDamage = reinterpret_cast<EglSwapBuffersWithDamageFn>(fn);
    __android_log_print(ANDROID_LOG_INFO, "SickoMenu", "eglSwapBuffersWithDamageKHR = %p", fn);
    return fn;
}

void** Android_GetEglSwapBuffersWithDamageOriginalPtr() {
    return reinterpret_cast<void**>(&oEglSwapBuffersWithDamage);
}

void* Android_GetEglSwapBuffersWithDamageDetour() {
    return reinterpret_cast<void*>(&dEglSwapBuffersWithDamage);
}

void DirectX::Shutdown() {
    if (!hRenderSemaphore) return;
    for (uint8_t i = 0; i < MAX_RENDER_THREAD_COUNT; i++) {
        WaitForSingleObject(hRenderSemaphore, INFINITE);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    CloseHandle(hRenderSemaphore);
    hRenderSemaphore = nullptr;
}

#endif // __ANDROID__
