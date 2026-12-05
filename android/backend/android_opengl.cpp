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

    // Persistent translucent D launcher in the lower-left corner (ОРИГИНАЛ).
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

    // ====== НОВЫЙ ДИЗАЙН ПАНЕЛИ CORETOOLS ======
    const float panelW = std::min(io.DisplaySize.x - 2.0f * margin, 380.0f * scale);
    const float pad    = 18.0f * scale;
    const float titleH = 64.0f * scale;
    const float rowH   = 48.0f * scale;
    const float rowGap = 12.0f * scale;
    const float footH  = 48.0f * scale;
    const float panelH = titleH + pad + rowH * 2.0f + rowGap + pad + footH;

    ImGui::SetNextWindowPos(ImVec2((io.DisplaySize.x - panelW) * 0.5f,
                                   (io.DisplaySize.y - panelH) * 0.5f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.07f, 0.09f, 0.98f));

    if (ImGui::Begin("##CoreToolsPanel", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();

        const ImU32 colBorder  = IM_COL32(38, 38, 46, 255);
        const ImU32 colSurface = IM_COL32(22, 22, 28, 255);
        const ImU32 colAccent  = IM_COL32(255, 51, 68, 255);
        const ImU32 colTextDim = IM_COL32(130, 130, 140, 255);
        const ImU32 colTextOff = IM_COL32(90, 90, 100, 255);

        // Shadow & Outline
        dl->AddRectFilled(ImVec2(wp.x + 4, wp.y + 8), ImVec2(wp.x + panelW + 4, wp.y + panelH + 8), IM_COL32(0, 0, 0, 120), 16.0f);
        dl->AddRect(wp, ImVec2(wp.x + panelW, wp.y + panelH), colBorder, 16.0f, 0, 1.5f);

        // Header Background & Divider (ИСПРАВЛЕНО ДЛЯ ТВОЕЙ ВЕРСИИ IMGUI)
        dl->AddRectFilled(wp, ImVec2(wp.x + panelW, wp.y + titleH), colSurface, 16.0f);
        dl->AddRectFilled(ImVec2(wp.x, wp.y + titleH - 16.0f), ImVec2(wp.x + panelW, wp.y + titleH), colSurface, 0.0f);
        dl->AddLine(ImVec2(wp.x + pad, wp.y + titleH), ImVec2(wp.x + panelW - pad, wp.y + titleH), colBorder, 1.0f);

        // Title "CoreTools"
        ImGui::SetWindowFontScale(1.4f);
        const char* title = "CoreTools";
        const ImVec2 tsz = ImGui::CalcTextSize(title);
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    ImVec2(wp.x + pad, wp.y + (titleH - tsz.y) * 0.5f - 4.0f * scale),
                    IM_COL32(240, 240, 245, 255), title);
        ImGui::SetWindowFontScale(1.0f);

        // Close button (Top Right)
        const ImVec2 closeS(28.0f * scale, 28.0f * scale);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + panelW - pad - closeS.x, wp.y + (titleH - closeS.y) * 0.5f));
        const ImVec2 cp = ImGui::GetCursorScreenPos();
        const bool closeHov = ImGui::IsMouseHoveringRect(cp, ImVec2(cp.x + closeS.x, cp.y + closeS.y));
        dl->AddCircleFilled(ImVec2(cp.x + closeS.x * 0.5f, cp.y + closeS.y * 0.5f), closeS.x * 0.5f, closeHov ? IM_COL32(50, 50, 60, 255) : IM_COL32(38, 38, 46, 255), 24);
        dl->AddText(ImVec2(cp.x + closeS.x * 0.5f - 4.0f * scale, cp.y + closeS.y * 0.5f - 8.0f * scale), closeHov ? IM_COL32(255,255,255,255) : colTextDim, "x");
        ImGui::InvisibleButton("##close", closeS);
        if (ImGui::IsItemClicked()) g_coreToolsOpen = false;

        // Buttons
        const float btnW = panelW - pad * 2.0f;
        const float row1Y = wp.y + titleH + pad;
        
        // Button 1: Open SickoMenu
        ImGui::SetCursorScreenPos(ImVec2(wp.x + pad, row1Y));
        const ImVec2 p1 = ImGui::GetCursorScreenPos();
        const bool hov1 = ImGui::IsMouseHoveringRect(p1, ImVec2(p1.x + btnW, p1.y + rowH));
        dl->AddRectFilled(p1, ImVec2(p1.x + btnW, p1.y + rowH), hov1 ? IM_COL32(255, 75, 90, 255) : colAccent, rowH * 0.5f);
        const char* txt1 = "Open SickoMenu";
        const ImVec2 ts1 = ImGui::CalcTextSize(txt1);
        dl->AddText(ImVec2(p1.x + 20.0f * scale, p1.y + (rowH - ts1.y) * 0.5f), IM_COL32(255, 255, 255, 255), txt1);
        dl->AddText(ImVec2(p1.x + btnW - 24.0f * scale, p1.y + (rowH - ts1.y) * 0.5f), IM_COL32(255, 220, 220, 220), "->");
        ImGui::InvisibleButton("##btn1", ImVec2(btnW, rowH));
        if (ImGui::IsItemClicked()) {
            g_coreToolsOpen = false;
            State.ShowMenu = true;
            State.PanicMode = false;
        }

        // Button 2: Ban Everyone
        const float row2Y = row1Y + rowH + rowGap;
        ImGui::SetCursorScreenPos(ImVec2(wp.x + pad, row2Y));
        const bool canBan = IsInMultiplayerGame();
        if (!canBan) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.4f);
        
        const ImVec2 p2 = ImGui::GetCursorScreenPos();
        const bool hov2 = ImGui::IsMouseHoveringRect(p2, ImVec2(p2.x + btnW, p2.y + rowH)) && canBan;
        dl->AddRectFilled(p2, ImVec2(p2.x + btnW, p2.y + rowH), hov2 ? IM_COL32(34, 34, 42, 255) : colSurface, rowH * 0.5f);
        dl->AddRect(p2, ImVec2(p2.x + btnW, p2.y + rowH), colBorder, rowH * 0.5f, 0, 1.0f);
        const char* txt2 = "Ban Everyone";
        const ImVec2 ts2 = ImGui::CalcTextSize(txt2);
        dl->AddText(ImVec2(p2.x + 20.0f * scale, p2.y + (rowH - ts2.y) * 0.5f), canBan ? IM_COL32(240, 240, 245, 255) : colTextOff, txt2);
        dl->AddText(ImVec2(p2.x + btnW - 24.0f * scale, p2.y + (rowH - ts2.y) * 0.5f), canBan ? colTextDim : colTextOff, "!");
        ImGui::InvisibleButton("##btn2", ImVec2(btnW, rowH));
        if (ImGui::IsItemClicked() && canBan) BanEveryoneFromCoreTools();
        if (!canBan) ImGui::PopStyleVar();

        // Footer (Status + Close)
        const float footY = wp.y + panelH - footH;
        dl->AddLine(ImVec2(wp.x + pad, footY), ImVec2(wp.x + panelW - pad, footY), colBorder, 1.0f);
        
        dl->AddCircleFilled(ImVec2(wp.x + pad + 6.0f * scale, footY + footH * 0.5f), 5.0f * scale, canBan ? colAccent : colTextOff, 16);
        dl->AddText(ImVec2(wp.x + pad + 18.0f * scale, footY + (footH - ImGui::GetFontSize()) * 0.5f), canBan ? IM_COL32(240, 240, 245, 255) : colTextDim, canBan ? "Connected" : "Offline");

        const ImVec2 mbS(72.0f * scale, 32.0f * scale);
        ImGui::SetCursorScreenPos(ImVec2(wp.x + panelW - pad - mbS.x, footY + (footH - mbS.y) * 0.5f));
        const ImVec2 mp = ImGui::GetCursorScreenPos();
        const bool mHov = ImGui::IsMouseHoveringRect(mp, ImVec2(mp.x + mbS.x, mp.y + mbS.y));
        dl->AddRectFilled(mp, ImVec2(mp.x + mbS.x, mp.y + mbS.y), mHov ? IM_COL32(50, 50, 60, 255) : IM_COL32(34, 34, 42, 255), 8.0f);
        dl->AddRect(mp, ImVec2(mp.x + mbS.x, mp.y + mbS.y), colBorder, 8.0f, 0, 1.0f);
        const char* ml = "Close";
        const ImVec2 mts = ImGui::CalcTextSize(ml);
        dl->AddText(ImVec2(mp.x + (mbS.x - mts.x) * 0.5f, mp.y + (mbS.y - mts.y) * 0.5f), mHov ? IM_COL32(255, 255, 255, 255) : colTextDim, ml);
        ImGui::InvisibleButton("##mclose", mbS);
        if (ImGui::IsItemClicked()) g_coreToolsOpen = false;
    }
    ImGui::End();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

ImVec2 DirectX::GetWindowSize(bool /*fullScreenCheck*/) {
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

    float autoScale = static_cast<float>(g_surfaceHeight) / 620.0f;
    if (autoScale < 0.75f) autoScale = 0.75f;
    if (autoScale > 1.5f) autoScale = 1.5f;
    State.dpiScale = autoScale;

    ImGui_ImplOpenGL3_Init("#version 300 es");
    RebuildFontAndroid();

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

    AndroidInput::RenderHudButtons();
    // AndroidInput::RenderFloatingToggle(); // УБРАНА КРУГЛАЯ КНОПКА SICKOMENU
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
