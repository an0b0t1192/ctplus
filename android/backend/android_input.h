#pragma once

#ifdef __ANDROID__

#include <cstdint>
#include <string>

namespace AndroidInput {
    // Called once per frame on the render thread to sync touch/pointer state into ImGuiIO
    void PollUnityTouch(float screenWidth, float screenHeight);

    // Optional direct injection from JNI MotionEvent / KeyEvent
    void HandleTouchEvent(int action, float x, float y);
    void HandleKeyEvent(int androidKeyCode, bool isDown);

    // Draws a compact, draggable floating toggle button so mobile users can open/close SickoMenu
    void RenderFloatingToggle();

    // Draws customizable, draggable floating HUD action buttons (Android replacement for PC keybinds)
    void RenderHudButtons();

    // Snapshots interactive ImGui window bounds at the end of each frame for exact touch hit-testing
    void UpdateInteractiveRects(float surfaceWidth, float surfaceHeight);

    // Opens a URL in the Android system browser via Intent.ACTION_VIEW
    void OpenUrl(const std::string& url);

    // Reads plain text from the Android system clipboard
    std::string GetClipboardText();

    // Restarts the Android application cleanly
    void RestartApp();

    // microG / ReVanced GmsCore permanent Google ID Token login helpers
    bool IsMicroGInstalled();
    std::string GetMicroGPackage();
    bool OpenMicroGApp();
    // Synchronous token fetch (call from background thread or EOS login hook, never UI thread)
    std::string FetchMicroGIdToken(bool forceRefresh, std::string* emailOut = nullptr, std::string* errorOut = nullptr);
    // Asynchronous token fetch/refresh (safe to call from ImGui/render thread or Unity main thread)
    void RefreshMicroGTokenAsync(bool forceRefresh, bool triggerReloginOnSuccess = false, bool restartOnSuccess = false);
    bool IsMicroGRefreshInProgress();
    std::string GetLastMicroGError();
    std::string GetLastMicroGStatus();

    // Consumes a pending game-world double-tap (normalized 0..1 top-left coordinates)
    bool ConsumeDoubleTap(float& normX, float& normY);

    // Cancels any pending double-tap when the user taps an Among Us HUD button
    void NotifyGameHudTouch();
}

#endif // __ANDROID__
