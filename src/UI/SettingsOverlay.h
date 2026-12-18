#pragma once

namespace Fluggegecheimen::UI
{
    class SettingsOverlay
    {
    public:
        static SettingsOverlay& GetSingleton();

        bool InstallRenderHook();
#if defined(EXCLUSIVE_SKYRIM_VR)
        // GPU mesh readback depends on the render hook. If the Renderer::End call site is wrong or never runs,
        // these fall back to IDXGISwapChain::Present, which needs no game address.
        static void EnsureRenderHook();                      // at kDataLoaded
        static void CheckRenderHook(float deltaSeconds);     // once, after 10 s of main updates
#endif
        void Shutdown();

        static void OnRendererEnd();

        [[nodiscard]] bool IsOpen() const noexcept { return isOpen_; }
        void SetOpen(bool open);
        void Toggle();

    private:
        SettingsOverlay() = default;

        static LRESULT CALLBACK WndProcHook(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

        void RenderFrame();
        bool EnsureImGuiInitialized();
        void DrawMainWindow();
        void DrawHighlightMarks();
        void DrawTabGeneral();
        void DrawTabFractureAndTrees();
        void DrawTabPhysicsAndGameplay();
        void DrawTabFilteringAndDiagnostics();

        bool  initialized_{ false };
        bool  isOpen_{ false };
        bool  capturingHotkey_{ false };
        HWND  hwnd_{ nullptr };
        WNDPROC prevWndProc_{ nullptr };
    };
}
