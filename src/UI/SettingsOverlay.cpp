#include "UI/SettingsOverlay.h"
#include "Debug/FreezeWatch.h"

#include "Config/Config.h"
#include "Destruction/DestructionController.h"
#include "Destruction/PersistenceStore.h"
#include "Engine/Addresses.h"
#include "Engine/MeshExtractor.h"
#include "Physics/ShardManager.h"
#include "UI/Dx11ImGuiBackend.h"
#include "RE/S/SendHUDMessage.h"
#include "RE/M/Main.h"

#include <cmath>

#include <d3d11.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cstring>
#include <format>
#include <string>

namespace Fluggegecheimen::UI
{
    namespace
    {
        struct EndFrameHook
        {
            static void thunk(std::uint32_t windowID);
            static inline REL::Relocation<decltype(thunk)> orig;
        };

        struct ScopedImGuiContext
        {
            explicit ScopedImGuiContext(ImGuiContext* ours) noexcept
            {
                prev = ImGui::GetCurrentContext();
                if (ours && prev != ours) {
                    ImGui::SetCurrentContext(ours);
                    switched = true;
                }
            }
            ~ScopedImGuiContext() noexcept
            {
                if (switched) {
                    ImGui::SetCurrentContext(prev);
                }
            }
            ImGuiContext* prev{ nullptr };
            bool switched{ false };
        };

        ImGuiContext* g_imguiCtx{ nullptr };
        ID3D11Device* g_device{ nullptr };
        ID3D11DeviceContext* g_context{ nullptr };
        Settings g_editSettings{};
        bool g_editInitialized{ false };
        bool g_hotkeyWasDown{ false };
        bool g_blacklistKeyWasDown{ false };

        void NotifyInGame(std::string text)
        {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([t = std::move(text)]() { RE::SendHUDMessage::ShowHUDMessage(t.c_str()); });
            }
        }

        void BlacklistModel(const std::string& model, bool ru)
        {
            if (model.empty()) {
                NotifyInGame(ru ? "Fluggegecheimen: нет объекта" : "Fluggegecheimen: no object");
                return;
            }
            const bool added = Config::GetSingleton().AddToBlacklist(model);
            spdlog::info("Blacklist: {} '{}'", added ? "added" : "already listed", model);
            NotifyInGame(std::string(added ? (ru ? "Fluggegecheimen: в чёрном списке: " : "Fluggegecheimen: blacklisted: ")
                                           : (ru ? "Fluggegecheimen: уже в списке: " : "Fluggegecheimen: already listed: ")) + model);
        }
        std::chrono::steady_clock::time_point g_lastFrameTime{};
        bool g_hasLastTime{ false };

        const char* Tr(bool ru, const char* en, const char* ruStr) noexcept
        {
            return ru ? ruStr : en;
        }

        void HelpMarker(const char* text)
        {
            if (!text || !*text) {
                return;
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(360.0f);
                ImGui::TextUnformatted(text);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }

        void ApplyFluggegecheimenStyle(ImGuiStyle& s) noexcept
        {
            s.WindowRounding = 3.0f;
            s.FrameRounding = 3.0f;
            s.TabRounding = 3.0f;
            s.WindowBorderSize = 1.5f;
            s.FrameBorderSize = 1.0f;
            s.WindowPadding = ImVec2(14.0f, 12.0f);
            s.ItemSpacing = ImVec2(8.0f, 6.0f);
            s.FramePadding = ImVec2(8.0f, 4.0f);

            auto* c = s.Colors;
            c[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.05f, 0.045f, 0.94f);
            c[ImGuiCol_Border] = ImVec4(0.72f, 0.56f, 0.30f, 0.85f);
            c[ImGuiCol_Text] = ImVec4(0.95f, 0.90f, 0.80f, 1.0f);
            c[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.075f, 0.055f, 0.96f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.18f, 0.13f, 0.08f, 0.98f);
            c[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.095f, 0.08f, 0.90f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.24f, 0.18f, 0.11f, 0.95f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.34f, 0.24f, 0.14f, 0.98f);
            c[ImGuiCol_CheckMark] = ImVec4(0.94f, 0.76f, 0.38f, 1.0f);
            c[ImGuiCol_SliderGrab] = ImVec4(0.70f, 0.53f, 0.27f, 0.92f);
            c[ImGuiCol_SliderGrabActive] = ImVec4(0.90f, 0.70f, 0.38f, 1.0f);
            c[ImGuiCol_Button] = ImVec4(0.14f, 0.105f, 0.085f, 0.90f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.38f, 0.27f, 0.12f, 0.94f);
            c[ImGuiCol_ButtonActive] = ImVec4(0.54f, 0.38f, 0.16f, 0.98f);
            c[ImGuiCol_Tab] = ImVec4(0.13f, 0.10f, 0.08f, 0.90f);
            c[ImGuiCol_TabHovered] = ImVec4(0.36f, 0.26f, 0.13f, 0.94f);
            c[ImGuiCol_TabSelected] = ImVec4(0.28f, 0.20f, 0.11f, 0.98f);
        }

        std::string FormatHotkey(const Settings& s)
        {
            std::string out;
            if (s.menuRequireCtrl) out += "Ctrl + ";
            if (s.menuRequireShift) out += "Shift + ";
            if (s.menuRequireAlt) out += "Alt + ";
            if (s.menuVK >= VK_F1 && s.menuVK <= VK_F12) {
                out += "F" + std::to_string(1 + (s.menuVK - VK_F1));
            } else if (s.menuVK >= 'A' && s.menuVK <= 'Z') {
                out.push_back(static_cast<char>(s.menuVK));
            } else {
                out += "VK(" + std::to_string(s.menuVK) + ")";
            }
            return out;
        }

        void SetGameplayCameraLocked(bool locked)
        {
            if (auto* cm = RE::ControlMap::GetSingleton()) {
                using Flag = RE::ControlMap::UEFlag;
                cm->ToggleControls(Flag::kLooking, !locked, true);
                cm->ToggleControls(Flag::kFighting, !locked, true);
            }
        }
    }

    namespace
    {
        bool                       g_endHookInstalled{ false };
        std::atomic<std::uint64_t> g_endFrames{ 0 };
    }

    void EndFrameHook::thunk(std::uint32_t windowID)
    {
        g_endFrames.fetch_add(1, std::memory_order_relaxed);
        SettingsOverlay::OnRendererEnd();
        orig(windowID);
    }

    void SettingsOverlay::OnRendererEnd()
    {
        const Debug::FreezeWatch::Scope watch(Debug::FreezeWatch::Place::Render, "render hook");
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        if (renderer) {
            auto& rd = renderer->GetRuntimeData();
            auto* dev = reinterpret_cast<ID3D11Device*>(rd.forwarder);
            auto* ctx = reinterpret_cast<ID3D11DeviceContext*>(rd.context);
            if (dev && ctx) {
                Engine::MeshExtractor::GetSingleton().PumpGpuReadbacks(dev, ctx);
            }
        }
        Physics::ShardManager::GetSingleton().TickRenderThreadRetire();
        GetSingleton().RenderFrame();
    }

    SettingsOverlay& SettingsOverlay::GetSingleton()
    {
        static SettingsOverlay instance;
        return instance;
    }

    bool SettingsOverlay::InstallRenderHook()
    {
        const std::uintptr_t target = Addr::RendererEnd.address() + Addr::RendererEndCall();
#if defined(EXCLUSIVE_SKYRIM_VR)
        {
            // Logged before hooking: shows where the calls inside Renderer::End really are
            const auto* code = reinterpret_cast<const std::uint8_t*>(Addr::RendererEnd.address());
            std::string hex;
            for (std::size_t i = 0; i < 0x7B; ++i) {
                hex += std::format("{:02X} ", code[i]);
            }
            spdlog::info("SettingsOverlay: Renderer::End bytes: {}", hex);
        }
#endif
        const auto           opcode = *reinterpret_cast<const std::uint8_t*>(target);
        if (opcode != 0xE8) {
            spdlog::warn("SettingsOverlay: unexpected opcode 0x{:02X} at Renderer::End call site 0x{:X}; render hook skipped.", opcode, target);
            return false;
        }
        EndFrameHook::orig = SKSE::GetTrampoline().write_call<5>(target, EndFrameHook::thunk);
        g_endHookInstalled = true;
        spdlog::info("SettingsOverlay: hooked BSGraphics::Renderer::End call (0x{:X}).", target);
        return true;
    }

#if defined(EXCLUSIVE_SKYRIM_VR)
    namespace
    {
        using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
        PresentFn                  g_origPresent{ nullptr };
        IDXGISwapChain*            g_gameSwapChain{ nullptr };
        std::atomic<std::uint64_t> g_presentFrames{ 0 };
        std::atomic<DWORD>         g_presentThread{ 0 };

        HRESULT __stdcall PresentThunk(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags)
        {
            if (swapChain == g_gameSwapChain && !(flags & DXGI_PRESENT_TEST) && g_endFrames.load(std::memory_order_relaxed) == 0) {
                g_presentThread.store(::GetCurrentThreadId());
                g_presentFrames.fetch_add(1);
                SettingsOverlay::OnRendererEnd();
            }
            return g_origPresent(swapChain, syncInterval, flags);
        }

        void InstallPresentHook()
        {
            if (g_origPresent) {
                return;
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* chain = renderer ? reinterpret_cast<IDXGISwapChain*>(renderer->GetRuntimeData().renderWindows[0].swapChain) : nullptr;
            if (!chain) {
                spdlog::error("Render hook fallback: no swap chain. Meshes cannot be read from the GPU; many objects will not break.");
                return;
            }
            constexpr std::size_t kPresentSlot = 8;
            void** slot = *reinterpret_cast<void***>(chain) + kPresentSlot;
            DWORD  oldProtect = 0;
            if (!::VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
                spdlog::error("Render hook fallback: VirtualProtect failed ({}).", ::GetLastError());
                return;
            }
            g_gameSwapChain = chain;
            g_origPresent = reinterpret_cast<PresentFn>(*slot);
            *slot = reinterpret_cast<void*>(&PresentThunk);
            ::VirtualProtect(slot, sizeof(void*), oldProtect, &oldProtect);
            spdlog::warn("Render hook fallback: hooked IDXGISwapChain::Present.");
        }
    }

    void SettingsOverlay::EnsureRenderHook()
    {
        if (!g_endHookInstalled) {
            InstallPresentHook();
        }
    }

    void SettingsOverlay::CheckRenderHook(float deltaSeconds)
    {
        static float elapsed = 0.0f;
        static int   checks = 0;
        if (checks >= 2 || (elapsed += deltaSeconds) < 10.0f) {
            return;
        }
        elapsed = 0.0f;
        const auto ends = g_endFrames.load();
        const auto presents = g_presentFrames.load();
        if (ends > 0 || presents > 0) {
            checks = 2;
            spdlog::info("Render hook OK: Renderer::End frames={}, Present frames={} (present thread {}, main thread {}).",
                         ends, presents, g_presentThread.load(), ::GetCurrentThreadId());
        } else if (++checks == 1) {
            spdlog::warn("Render hook: no frames seen in 10 s.");
            InstallPresentHook();
        } else {
            spdlog::error("Render hook: the fallback saw no frames either. Many objects will not break.");
        }
    }
#endif

    void SettingsOverlay::Shutdown()
    {
        SetOpen(false);
        if (!initialized_) {
            return;
        }
        ScopedImGuiContext ctx(g_imguiCtx);
        Dx11ImGuiBackend::Shutdown();
        ImGui::DestroyContext(g_imguiCtx);
        g_imguiCtx = nullptr;
        initialized_ = false;
    }

    void SettingsOverlay::SetOpen(bool open)
    {
        if (isOpen_ == open) {
            return;
        }
        isOpen_ = open;
        SetGameplayCameraLocked(open);
        if (open) {
            g_editSettings = Config::GetSingleton().GetSettings();
            g_editInitialized = true;
        }
    }

    void SettingsOverlay::Toggle()
    {
        SetOpen(!isOpen_);
    }

    bool SettingsOverlay::EnsureImGuiInitialized()
    {
        if (initialized_) {
            return true;
        }
        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        if (!renderer) {
            return false;
        }
        auto& rd = renderer->GetRuntimeData();
        g_device = reinterpret_cast<ID3D11Device*>(rd.forwarder);
        g_context = reinterpret_cast<ID3D11DeviceContext*>(rd.context);
        hwnd_ = reinterpret_cast<HWND>(rd.renderWindows[0].hWnd);
        if (!g_device || !g_context || !hwnd_) {
            return false;
        }

        g_imguiCtx = ImGui::CreateContext();
        ScopedImGuiContext ctx(g_imguiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;

        if (::GetFileAttributesA("C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES) {
            io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f, nullptr, io.Fonts->GetGlyphRangesCyrillic());
        } else {
            io.Fonts->AddFontDefault();
        }
        ApplyFluggegecheimenStyle(ImGui::GetStyle());

        if (!Dx11ImGuiBackend::Init(g_device, g_context)) {
            ImGui::DestroyContext(g_imguiCtx);
            g_imguiCtx = nullptr;
            return false;
        }
        initialized_ = true;
        return true;
    }

    void SettingsOverlay::RenderFrame()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) {
            if (isOpen_) {
                SetOpen(false);
            }
            return;
        }

        const auto cfg = Config::GetSingleton().GetSettings();
        const bool focused = (hwnd_ ? (::GetForegroundWindow() == hwnd_) : true);

        if (focused && cfg.menuVK > 0 && cfg.menuVK <= 255) {
            const bool keyDown = (::GetAsyncKeyState(cfg.menuVK) & 0x8000) != 0;
            const bool shiftOk = (((::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) == cfg.menuRequireShift);
            const bool ctrlOk = (((::GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) == cfg.menuRequireCtrl);
            const bool altOk = (((::GetAsyncKeyState(VK_MENU) & 0x8000) != 0) == cfg.menuRequireAlt);
            const bool combo = keyDown && shiftOk && ctrlOk && altOk;
            if (combo && !g_hotkeyWasDown && !ui->IsMenuOpen(RE::Console::MENU_NAME)) {
                Toggle();
            }
            g_hotkeyWasDown = combo;
        } else {
            g_hotkeyWasDown = false;
        }

        // Shift + Delete (iBlacklistVK): never break the model under the crosshair again
        if (focused && cfg.blacklistVK > 0 && !ui->IsMenuOpen(RE::Console::MENU_NAME)) {
            const bool combo = ((::GetAsyncKeyState(cfg.blacklistVK) & 0x8000) != 0) &&
                               ((::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
            if (combo && !g_blacklistKeyWasDown) {
                BlacklistModel(DestructionController::GetSingleton().InspectCrosshairTarget().modelPath, cfg.language == 1);
            }
            g_blacklistKeyWasDown = combo;
        } else {
            g_blacklistKeyWasDown = false;
        }

        const bool highlight = DestructionController::GetSingleton().IsHighlightEnabled();
        if (!isOpen_) {
            return;
        }

        if (!EnsureImGuiInitialized()) {
            return;
        }

        auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
        if (!renderer) {
            return;
        }

        ID3D11RenderTargetView* boundRTV = nullptr;
        ID3D11DepthStencilView* boundDSV = nullptr;
        g_context->OMGetRenderTargets(1, &boundRTV, &boundDSV);

        ID3D11RenderTargetView* activeRTV = boundRTV;
        if (!activeRTV) {
            activeRTV = reinterpret_cast<ID3D11RenderTargetView*>(renderer->GetRuntimeData().renderWindows[0].renderView);
        }
        if (!activeRTV) {
            if (boundDSV) boundDSV->Release();
            return;
        }

        UINT width = 1920, height = 1080;
        {
            ID3D11Resource* res = nullptr;
            activeRTV->GetResource(&res);
            if (res) {
                ID3D11Texture2D* tex = nullptr;
                if (SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex))) && tex) {
                    D3D11_TEXTURE2D_DESC td{};
                    tex->GetDesc(&td);
                    width = td.Width;
                    height = td.Height;
                    tex->Release();
                }
                res->Release();
            }
        }

        ScopedImGuiContext ctx(g_imguiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));

        const auto now = std::chrono::steady_clock::now();
        io.DeltaTime = g_hasLastTime
                           ? std::clamp(std::chrono::duration<float>(now - g_lastFrameTime).count(), 1.0f / 240.0f, 0.1f)
                           : (1.0f / 60.0f);
        g_lastFrameTime = now;
        g_hasLastTime = true;

        io.MouseDrawCursor = focused && isOpen_;
        if (focused && isOpen_ && hwnd_) {
            POINT pt{};
            RECT rc{};
            if (::GetCursorPos(&pt) && ::ScreenToClient(hwnd_, &pt) && ::GetClientRect(hwnd_, &rc)) {
                const float cw = static_cast<float>(rc.right - rc.left);
                const float ch = static_cast<float>(rc.bottom - rc.top);
                if (cw > 0.0f && ch > 0.0f) {
                    io.AddMousePosEvent(pt.x * (static_cast<float>(width) / cw), pt.y * (static_cast<float>(height) / ch));
                }
            }
            io.AddMouseButtonEvent(0, (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
        }

        Dx11ImGuiBackend::NewFrame();
        ImGui::NewFrame();
        if (highlight) {
            DrawHighlightMarks();
        }
        if (isOpen_) {
            DrawMainWindow();
        }
        ImGui::Render();

        if (const auto* drawData = ImGui::GetDrawData(); drawData && drawData->TotalVtxCount > 0) {
            if (!boundRTV) {
                g_context->OMSetRenderTargets(1, &activeRTV, nullptr);
            }
            Dx11ImGuiBackend::RenderDrawData(const_cast<ImDrawData*>(drawData));
            if (!boundRTV) {
                g_context->OMSetRenderTargets(0, nullptr, boundDSV);
            }
        }

        if (boundRTV) boundRTV->Release();
        if (boundDSV) boundDSV->Release();
    }

    namespace
    {
        RE::FormID g_selectedRef = 0;  // object picked by clicking its marker
    }

    void SettingsOverlay::DrawHighlightMarks()
    {
        // The objects themselves are tinted on the main thread (BreakHighlighter). Here only: click an
        // object on screen (menu open, cursor not over the window) to select it.
        auto* cam = RE::Main::WorldRootCamera();
        const ImGuiIO& io = ImGui::GetIO();
        if (!cam || !isOpen_ || !ImGui::IsMouseClicked(0) || io.WantCaptureMouse || ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) {
            return;
        }
        const RE::NiPoint3 camPos = cam->world.translate;
        float              bestDist = 1e30f;
        RE::FormID         picked = 0;
        for (const auto& m : DestructionController::GetSingleton().GetHighlightMarks()) {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (!cam->WorldPtToScreenPt3(m.pos, x, y, z, 1e-5f) || z < 0.0f) {
                continue;
            }
            float ex = 0.0f, ey = 0.0f, ez = 0.0f;
            const RE::NiPoint3 edge{ m.pos.x, m.pos.y, m.pos.z + std::max(m.radius, 8.0f) };
            if (!cam->WorldPtToScreenPt3(edge, ex, ey, ez, 1e-5f)) {
                continue;
            }
            const ImVec2 p{ x * io.DisplaySize.x, (1.0f - y) * io.DisplaySize.y };
            const float  rPix = std::max(12.0f, std::hypot((ex - x) * io.DisplaySize.x, (ey - y) * io.DisplaySize.y) * 0.8f);
            const float  dPix = std::hypot(io.MousePos.x - p.x, io.MousePos.y - p.y);
            if (dPix > rPix) {
                continue;
            }
            // Nearest object under the cursor wins; small objects in front of big ones are preferred
            const float dist = (m.pos - camPos).Length() + dPix / rPix * 50.0f;
            if (dist < bestDist) {
                bestDist = dist;
                picked = m.refFormID;
            }
        }
        if (picked != 0) {
            g_selectedRef = picked;
            DestructionController::GetSingleton().SetSelectedRef(picked);
        }
    }

    void SettingsOverlay::DrawMainWindow()
    {
        if (!g_editInitialized) {
            g_editSettings = Config::GetSingleton().GetSettings();
            g_editInitialized = true;
        }
        const bool ru = (g_editSettings.language == 1);

        ImGui::SetNextWindowSize(ImVec2(760.0f, 470.0f), ImGuiCond_FirstUseEver);
        bool open = isOpen_;
        if (!ImGui::Begin(ru ? "Fluggegecheimen — процедурные разрушения###fluggegecheimen_menu" : "Fluggegecheimen — Procedural 3D Destruction###fluggegecheimen_menu", &open, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            if (!open) SetOpen(false);
            return;
        }
        if (!open) {
            ImGui::End();
            SetOpen(false);
            return;
        }

        // Language switch always visible at the top
        if (ImGui::RadioButton("English", g_editSettings.language == 0)) {
            g_editSettings.language = 0;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Русский", g_editSettings.language == 1)) {
            g_editSettings.language = 1;
        }
        ImGui::Separator();

        if (ImGui::BeginTabBar("FluggegecheimenTabs")) {
            if (ImGui::BeginTabItem(Tr(ru, "General & Categories", "Общее и категории"))) {
                DrawTabGeneral();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(Tr(ru, "Fracture & Trees", "Раскол и деревья"))) {
                DrawTabFractureAndTrees();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(Tr(ru, "Physics & Gameplay", "Физика и геймплей"))) {
                DrawTabPhysicsAndGameplay();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem(Tr(ru, "Safety & Diagnostics", "Фильтры и отладка"))) {
                DrawTabFilteringAndDiagnostics();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::Separator();
        bool changed = false;
        if (ImGui::Button(Tr(ru, "Save INI", "Сохранить INI"), ImVec2(125, 0))) {
            Config::GetSingleton().SetSettings(g_editSettings);
            Config::GetSingleton().SaveToDisk();
        }
        ImGui::SameLine();
        if (ImGui::Button(Tr(ru, "Reload INI", "Перечитать INI"), ImVec2(125, 0))) {
            Config::GetSingleton().LoadFromDisk();
            g_editSettings = Config::GetSingleton().GetSettings();
        }
        ImGui::SameLine();
        if (ImGui::Button(Tr(ru, "Defaults", "Сброс"), ImVec2(105, 0))) {
            Config::GetSingleton().ResetToDefaults();
            g_editSettings = Config::GetSingleton().GetSettings();
        }
        ImGui::SameLine();
        if (ImGui::Button(Tr(ru, "Clear Shards", "Очистить осколки"), ImVec2(145, 0))) {
            DestructionController::GetSingleton().ClearAllActiveShards();
        }
        ImGui::SameLine();
        if (ImGui::Button(Tr(ru, "Restore Broken", "Восстановить мир"), ImVec2(145, 0))) {
            DestructionController::GetSingleton().RestoreAllBrokenObjects();
        }
        (void)changed;

        // Hot-apply every edit immediately!
        Config::GetSingleton().SetSettings(g_editSettings);
        Debug::FreezeWatch::SetEnabled(g_editSettings.freezeWatch);
        ImGui::End();
    }

    void SettingsOverlay::DrawTabGeneral()
    {
        const bool ru = (g_editSettings.language == 1);
        ImGui::Columns(2, nullptr, false);

        ImGui::Checkbox(Tr(ru, "Enable Mod", "Включить мод"), &g_editSettings.enabled);
        HelpMarker(Tr(ru, "Master toggle for procedural destruction.", "Главный переключатель процедурного разрушения."));

        ImGui::Checkbox(Tr(ru, "Enable in Exteriors", "Внешние локации"), &g_editSettings.enableInExteriors);
        ImGui::Checkbox(Tr(ru, "Enable in Interiors", "Интерьеры"), &g_editSettings.enableInInteriors);
        ImGui::Checkbox(Tr(ru, "Player Hits Only", "Только удары игрока"), &g_editSettings.playerOnly);
        ImGui::Checkbox(Tr(ru, "Debug: break with 1 shot", "Отладка: 1 выстрел (всё ломается сразу)"), &g_editSettings.oneHitBreak);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Tr(ru, "Off: every object has its own health (hits to break)", "Выключено: у каждого предмета свой запас прочности"));
        ImGui::Checkbox(Tr(ru, "Recursive Shard Breaking", "Повторное дробление осколков"), &g_editSettings.recursiveShardBreaking);
        HelpMarker(Tr(ru, "Allows smashing dynamic debris chunks and felled tree trunks into smaller pieces.", "Позволяет дробить уже отколовшиеся куски и поваленные стволы на поленья."));
        ImGui::SliderInt(Tr(ru, "Max Recursion Depth", "Глубина дробления"), &g_editSettings.maxRecursionDepth, 0, 4);

        ImGui::NextColumn();

        ImGui::Checkbox(Tr(ru, "Trees", "Деревья"), &g_editSettings.destroyTrees);
        ImGui::Checkbox(Tr(ru, "Bushes, Shrubs & Flora", "Кусты и растения"), &g_editSettings.destroyBushes);
        ImGui::Checkbox(Tr(ru, "Rocks & Boulders", "Камни и валуны"), &g_editSettings.destroyRocks);
        ImGui::Checkbox(Tr(ru, "Furniture (Tables/Chairs)", "Мебель (столы/стулья)"), &g_editSettings.destroyFurniture);
        ImGui::Checkbox(Tr(ru, "Containers (Barrels/Crates)", "Бочки и ящики"), &g_editSettings.destroyContainers);
        ImGui::Checkbox(Tr(ru, "Pottery & Clutter", "Урны, горшки, посуда"), &g_editSettings.destroyClutter);
        ImGui::Checkbox(Tr(ru, "Generic Props", "Прочие статики"), &g_editSettings.destroyGenericStatics);
        ImGui::Checkbox(Tr(ru, "Fences & Railings", "Заборы и ограды"), &g_editSettings.destroyFences);
        ImGui::Checkbox(Tr(ru, "Carts, Wagons & Boats", "Телеги, тачки и лодки"), &g_editSettings.destroyCarts);
        ImGui::Checkbox(Tr(ru, "Sacks, Baskets & Racks", "Мешки, корзины и стойки"), &g_editSettings.destroyHouseholdProps);
        ImGui::Checkbox(Tr(ru, "Lanterns, Braziers & Signs", "Фонари, жаровни и вывески"), &g_editSettings.destroyLightsAndSigns);
        ImGui::Checkbox(Tr(ru, "Logs, Stumps, Mushrooms, Bones, Icicles", "Брёвна, пни, грибы, кости, сосульки"), &g_editSettings.destroyNatureDebris);
        ImGui::Checkbox(Tr(ru, "Dwemer Pipes & Grates", "Двемерские трубы и решётки"), &g_editSettings.destroyDungeonProps);

        ImGui::Columns(1);
        ImGui::Separator();
#if defined(EXCLUSIVE_SKYRIM_VR)
        ImGui::Checkbox(Tr(ru, "VR: break objects with real swings", "VR: ломать взмахами контроллеров"), &g_editSettings.vrPhysicalSwings);
        ImGui::SliderFloat(Tr(ru, "VR: swing speed needed", "VR: нужная скорость взмаха"), &g_editSettings.vrSwingSpeed, 1.0f, 12.0f, "%.1f m/s");
        ImGui::SliderFloat(Tr(ru, "VR: weapon length", "VR: длина оружия"), &g_editSettings.vrWeaponLengthScale, 0.5f, 2.0f, "%.2fx");
        ImGui::Separator();
#endif
        ImGui::SliderFloat(Tr(ru, "Global HP Multiplier", "Общий множитель прочности"), &g_editSettings.healthMultiplier, 0.1f, 5.0f, "%.2fx");
        ImGui::TextDisabled("%s", Tr(ru, "Health before breaking (arrow ~50 dmg, melee ~25)", "Запас прочности до разрушения (стрела ~50 урона, удар ~25)"));
        ImGui::SliderFloat(Tr(ru, "Tree HP", "ХП деревьев"), &g_editSettings.treeHP, 1.0f, 1000.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Bush HP", "ХП кустов"), &g_editSettings.bushHP, 1.0f, 500.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Rock HP per chip", "ХП камня на один скол"), &g_editSettings.rockChipHP, 1.0f, 500.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Furniture HP", "ХП мебели"), &g_editSettings.furnitureHP, 1.0f, 1000.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Container HP", "ХП контейнеров"), &g_editSettings.containerHP, 1.0f, 1000.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Pottery HP", "ХП керамики"), &g_editSettings.potteryHP, 1.0f, 500.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Other props HP", "ХП прочих предметов"), &g_editSettings.genericHP, 1.0f, 1000.0f, "%.0f");

        ImGui::Separator();
        ImGui::Checkbox(Tr(ru, "Break plants along their branches", "Ломать растения по веткам"), &g_editSettings.branchBreak);
        ImGui::SliderFloat(Tr(ru, "Min plant height to break (0 = off)", "Мин. высота растения для ломания (0 = выкл)"), &g_editSettings.plantMinHeight, 0.0f, 200.0f, "%.0f");
        ImGui::Checkbox(Tr(ru, "Items standing on a broken object fall", "Предметы на разрушенном объекте падают"), &g_editSettings.dropSupportedItems);
        ImGui::Checkbox(Tr(ru, "Breakable statics standing on it break too", "Ломаемая статика на нём ломается вместе с ним"), &g_editSettings.breakSupportedStatics);
        ImGui::Checkbox(Tr(ru, "Signs break only together with their post", "Вывески ломаются только вместе со столбом"), &g_editSettings.signsHangOnPost);
        ImGui::Checkbox(Tr(ru, "Torches and candles break with what holds them", "Факелы и свечи ломаются вместе с опорой"), &g_editSettings.lightsBreakWithSupport);
        ImGui::Checkbox(Tr(ru, "Small objects on a broken one fall whole", "Мелкие предметы падают целыми"), &g_editSettings.supportedObjectsFall);
        ImGui::Checkbox(Tr(ru, "Felled tree: boughs sink into the ground", "Срубленное дерево: ветки уходят под землю"), &g_editSettings.treeBranchesSink);
        HelpMarker(Tr(ru, "Bushes fly apart as real boughs and leaf clusters, and a felled tree sheds part of its crown, instead of being cut by planes.", "Кусты разлетаются настоящими ветками и пучками листвы, а поваленное дерево теряет часть кроны, вместо нарезки плоскостями."));
        ImGui::SliderInt(Tr(ru, "Max branch pieces", "Макс. веток с растения"), &g_editSettings.maxBranchPieces, 1, 48);
        ImGui::SliderFloat(Tr(ru, "Crown shed on felling", "Доля кроны, отлетающая при падении"), &g_editSettings.treeBranchShare, 0.0f, 1.0f, "%.2f");
    }

    void SettingsOverlay::DrawTabFractureAndTrees()
    {
        const bool ru = (g_editSettings.language == 1);
        ImGui::SliderInt(Tr(ru, "Min Shards", "Мин. осколков"), &g_editSettings.minShards, 2, 32);
        ImGui::SliderInt(Tr(ru, "Max Shards", "Макс. осколков"), &g_editSettings.maxShards, g_editSettings.minShards, 32);
        ImGui::SliderInt(Tr(ru, "Sub-Break Shards", "Осколков при дроблении"), &g_editSettings.subBreakShards, 2, 6);
        ImGui::SliderInt(Tr(ru, "Max Triangles / Shard", "Макс. полигонов/осколок"), &g_editSettings.maxShardTriangles, 500, 12000);
        ImGui::SliderFloat(Tr(ru, "Cut Plane Jitter", "Шероховатость среза"), &g_editSettings.cutJitter, 0.0f, 0.25f, "%.3f");
        HelpMarker(Tr(ru, "Organic tilt/jaggedness on fracture cut planes.", "Неровность и органический скос плоскостей разлома."));
        ImGui::SliderFloat(Tr(ru, "Cap UV Scale", "Масштаб текстуры среза"), &g_editSettings.capUVScale, 0.005f, 0.15f, "%.3f");

        ImGui::Separator();
        ImGui::Checkbox(Tr(ru, "Rock Chipping (Boulders)", "Откол кусков от валунов"), &g_editSettings.enableRockChipping);
        ImGui::Checkbox(Tr(ru, "Flakes Off Rocks (rock stays)", "Отщеплять осколки (камень остаётся)"), &g_editSettings.rockFlakes);
        ImGui::Checkbox(Tr(ru, "Round craters in chipped rocks", "Круглые выемки в камне от ударов"), &g_editSettings.rockDents);
        ImGui::Checkbox(Tr(ru, "Craters in the ground (visual only)", "Выемки в земле (только вид, коллизия прежняя)"), &g_editSettings.groundDents);
        if (g_editSettings.groundDents) {
            ImGui::SliderFloat(Tr(ru, "Ground crater radius", "Радиус выемки в земле"), &g_editSettings.groundDentRadius, 4.0f, 80.0f, "%.0f");
            ImGui::SliderInt(Tr(ru, "Craters per land quadrant", "Выемок на квадрант земли"), &g_editSettings.groundDentMax, 1, 500);
        }
        ImGui::SliderFloat(Tr(ru, "Flake Size", "Размер осколка"), &g_editSettings.rockFlakeSize, 4.0f, 40.0f, "%.0f");
        HelpMarker(Tr(ru, "Large boulders chip off fragments at the strike site instead of shattering completely.", "От крупных валунов откалываются куски в месте удара, пока оставшееся ядро не станет малым."));
        if (g_editSettings.enableRockChipping) {
            ImGui::SliderInt(Tr(ru, "Chips Per Strike", "Кусков за скол"), &g_editSettings.rockChipsPerHit, 1, 6);
            ImGui::SliderFloat(Tr(ru, "Chip Depth Ratio", "Глубина скола"), &g_editSettings.rockChipSizeRatio, 0.10f, 0.40f, "%.2f");
            ImGui::SliderFloat(Tr(ru, "Full Shatter Size", "Порог полного раскола"), &g_editSettings.rockFullShatterSize, 25.0f, 200.0f, "%.0f u");
        }

        ImGui::Separator();
        ImGui::Checkbox(Tr(ru, "Leave Static Tree Stump", "Оставлять пенёк от дерева"), &g_editSettings.leaveTreeStump);
        ImGui::Checkbox(Tr(ru, "Chop Fallen Trunks Into Logs", "Рубить стволы на брёвна"), &g_editSettings.chopFallenTrunkIntoLogs);
        ImGui::SliderFloat(Tr(ru, "Trunk Topple Force", "Сила падения ствола"), &g_editSettings.trunkToppleForce, 40.0f, 600.0f, "%.0f");
        ImGui::Checkbox(Tr(ru, "Drop Firewood From Trees", "Выпадение поленьев"), &g_editSettings.dropWoodLoot);
        ImGui::SliderInt(Tr(ru, "Firewood Per Trunk", "Поленьев при валке"), &g_editSettings.woodPerTrunk, 0, 10);
        ImGui::SliderInt(Tr(ru, "Firewood Per Log", "Поленьев за распил"), &g_editSettings.woodPerLog, 0, 6);
    }

    void SettingsOverlay::DrawTabPhysicsAndGameplay()
    {
        const bool ru = (g_editSettings.language == 1);
        ImGui::SliderInt(Tr(ru, "Max Active Shards Pool", "Лимит активных осколков"), &g_editSettings.maxActiveShards, 16, 256);
        ImGui::SliderInt(Tr(ru, "Max Shards Per Break", "Лимит за разлом"), &g_editSettings.maxShardsPerBreak, 2, 32);
        ImGui::SliderInt(Tr(ru, "Objects Breaking Per Frame (0 = no limit)", "Разрушений за кадр (0 = без лимита)"), &g_editSettings.maxBreaksPerFrame, 0, 16);
        ImGui::SliderFloat(Tr(ru, "Debris Lifetime (s, 0=keep)", "Время жизни (с, 0=всегда)"), &g_editSettings.shardLifetimeSec, 0.0f, 300.0f, "%.0f s");
        ImGui::SliderFloat(Tr(ru, "Mass Scale", "Множитель массы"), &g_editSettings.shardMassScale, 0.2f, 5.0f, "%.2fx");
        ImGui::SliderFloat(Tr(ru, "Hit Impulse Multiplier", "Импульс от удара"), &g_editSettings.impulseMultiplier, 0.2f, 4.0f, "%.2fx");
        ImGui::SliderFloat(Tr(ru, "Explosion Impulse Multiplier", "Импульс взрывов/криков"), &g_editSettings.explosionImpulseMultiplier, 0.2f, 6.0f, "%.2fx");
        ImGui::SliderFloat(Tr(ru, "Friction", "Трение"), &g_editSettings.shardFriction, 0.1f, 1.4f, "%.2f");
        ImGui::SliderFloat(Tr(ru, "Restitution (Bounce)", "Упругость отскока"), &g_editSettings.shardRestitution, 0.0f, 0.9f, "%.2f");

        ImGui::Separator();
        ImGui::Checkbox(Tr(ru, "Hit Wobble Feedback", "Покачивание при ударе"), &g_editSettings.hitWobbleFeedback);
        ImGui::Checkbox(Tr(ru, "Player Walks Through Small Debris", "Игрок проходит сквозь мелкие обломки"), &g_editSettings.debrisPassThroughPlayer);
        ImGui::SliderFloat(Tr(ru, "Pieces Collide With Each Other After (s)", "Куски сталкиваются друг с другом через (с)"),
                           &g_editSettings.shardSelfCollideDelay, -1.0f, 10.0f, "%.1f");
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Tr(ru, "0 = pieces of one break never collide (they pile up), -1 = always collide",
                                           "0 = куски одного разрушения не сталкиваются (ложатся кучей), -1 = сталкиваются всегда"));
        }
        ImGui::Checkbox(Tr(ru, "Drop Ore/Stone From Rocks", "Добыча камня/руды"), &g_editSettings.dropRockLoot);
        ImGui::Checkbox(Tr(ru, "Spill Container Contents", "Высыпать лут из бочек/сундуков"), &g_editSettings.spillContainerContents);
        ImGui::Checkbox(Tr(ru, "Effects & Impact Sounds", "Эффекты и звуки разрушения"), &g_editSettings.playEffectsAndSounds);
        ImGui::Checkbox(Tr(ru, "Persist Across Saves", "Сохранять разрушения в сейве"), &g_editSettings.persistDestroyedAcrossSaves);
        ImGui::SliderFloat(Tr(ru, "Respawn Timer (Game Days)", "Респавн мира (игровых дней)"), &g_editSettings.respawnDays, 0.0f, 60.0f, "%.1f d");
    }

    void SettingsOverlay::DrawTabFilteringAndDiagnostics()
    {
        const bool ru = (g_editSettings.language == 1);

        const char* langs[] = { "English", "Русский" };
        ImGui::Combo(Tr(ru, "Menu Language", "Язык интерфейса"), &g_editSettings.language, langs, 2);

        ImGui::Text(Tr(ru, "Menu Hotkey: %s", "Клавиша меню: %s"), FormatHotkey(g_editSettings).c_str());
        ImGui::Checkbox("Shift##hk", &g_editSettings.menuRequireShift);
        ImGui::SameLine();
        ImGui::Checkbox("Ctrl##hk", &g_editSettings.menuRequireCtrl);
        ImGui::SameLine();
        ImGui::Checkbox("Alt##hk", &g_editSettings.menuRequireAlt);

        ImGui::Separator();
        ImGui::Checkbox(Tr(ru, "Protect Quest Objects", "Защита квестовых предметов"), &g_editSettings.protectQuestRefs);
        ImGui::Checkbox(Tr(ru, "Protect Load Doors", "Защита дверей загрузки"), &g_editSettings.protectLoadDoors);
        ImGui::Checkbox(Tr(ru, "Protect Persistent Refs", "Защита Persistent-объектов"), &g_editSettings.protectPersistentRefs);
        ImGui::Checkbox(Tr(ru, "Protect Workstations & Beds", "Защита верстаков и кроватей"), &g_editSettings.protectDisabledOrOwnedBed);
        ImGui::Checkbox(Tr(ru, "Protect Unique Named Refs", "Защита уникальных объектов"), &g_editSettings.protectNamedUniqueRefs);
        ImGui::SliderFloat(Tr(ru, "Min Size Extent", "Мин. размер объекта"), &g_editSettings.minObjectExtent, 2.0f, 100.0f, "%.0f");
        ImGui::SliderFloat(Tr(ru, "Max Size Extent", "Макс. размер (кроме деревьев)"), &g_editSettings.maxObjectExtent, 200.0f, 4000.0f, "%.0f");
        ImGui::Checkbox(Tr(ru, "Log Freezes", "Записывать зависания"), &g_editSettings.freezeWatch);

        ImGui::Separator();
        ImGui::Text("%s", Tr(ru, "Blacklist (models that never break):", "Чёрный список (модели, которые не ломаются):"));
        ImGui::TextDisabled("%s", Tr(ru, "Shift+Delete in game adds the object under the crosshair.",
                                         "Shift+Delete в игре добавляет объект под прицелом."));
        if (ImGui::Button(Tr(ru, "Add Crosshair Object", "Добавить объект под прицелом"))) {
            BlacklistModel(DestructionController::GetSingleton().InspectCrosshairTarget().modelPath, ru);
        }
        ImGui::SameLine();
        if (ImGui::Button(Tr(ru, "Add Last Hit Object", "Добавить последний ударенный"))) {
            BlacklistModel(DestructionController::GetSingleton().GetLastHitModel(), ru);
        }
        {
            const auto list = Config::GetSingleton().GetBlacklist();
            if (list.empty()) {
                ImGui::BulletText("%s", Tr(ru, "(empty)", "(пусто)"));
            } else if (ImGui::BeginChild("##blacklist", ImVec2(0, std::min(160.0f, 24.0f * static_cast<float>(list.size()) + 8.0f)), true)) {
                for (std::size_t i = 0; i < list.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::SmallButton("X")) {
                        Config::GetSingleton().RemoveFromBlacklist(list[i]);
                    }
                    ImGui::SameLine();
                    ImGui::TextUnformatted(list[i].c_str());
                    ImGui::PopID();
                }
            }
            if (!list.empty()) {
                ImGui::EndChild();
            }
        }

        ImGui::Separator();
        ImGui::Text(Tr(ru, "Runtime Telemetry:", "Телеметрия в реальном времени:"));
        ImGui::BulletText(Tr(ru, "Cached Base Meshes: %zu", "Кэш базовых NIF-мешей: %zu"),
                          Engine::MeshExtractor::GetSingleton().GetCachedCount());
        ImGui::BulletText(Tr(ru, "Active Dynamic Shards: %zu (Stumps: %zu)", "Активные осколки: %zu (Пеньки: %zu)"),
                          Physics::ShardManager::GetSingleton().ActiveCount(),
                          Physics::ShardManager::GetSingleton().StumpCount());
        ImGui::BulletText(Tr(ru, "Persisted Broken Objects: %zu", "Записано в сейв разрушений: %zu"),
                          PersistenceStore::GetSingleton().Count());

        ImGui::Separator();
        {
            bool hl = DestructionController::GetSingleton().IsHighlightEnabled();
            if (ImGui::Checkbox(Tr(ru, "Highlight breakable objects",
                                   "Подсветка ломаемых предметов"),
                                &hl)) {
                DestructionController::GetSingleton().SetHighlightEnabled(hl);
                if (!hl) {
                    g_selectedRef = 0;
                }
            }
            if (hl) {
                ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.5f, 1.0f), "%s", Tr(ru, "green = breaks", "зелёный = ломается"));
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.35f, 1.0f), "%s", Tr(ru, "yellow = chips only", "жёлтый = только сколы"));
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.3f, 1.0f), "%s", Tr(ru, "red = excluded", "красный = исключён"));
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.48f, 0.97f, 1.0f, 1.0f), "%s", Tr(ru, "cyan = selected (click an object)", "голубой = выбран (клик по объекту)"));
            }
        }
        auto* selRef = g_selectedRef ? RE::TESForm::LookupByID<RE::TESObjectREFR>(g_selectedRef) : nullptr;
        if (g_selectedRef && !selRef) {
            g_selectedRef = 0;
        }
        ImGui::Text("%s", selRef ? Tr(ru, "Selected object:", "Выбранный объект:") : Tr(ru, "Crosshair Target:", "Объект под прицелом:"));
        if (selRef) {
            ImGui::SameLine();
            if (ImGui::SmallButton(Tr(ru, "Back to crosshair", "Вернуться к прицелу"))) {
                g_selectedRef = 0;
                DestructionController::GetSingleton().SetSelectedRef(0);
                selRef = nullptr;
            }
        }
        static CrosshairTargetInfo s_cachedTarget{};
        static auto s_lastProbeTime = std::chrono::steady_clock::time_point{};
        static bool s_forceProbe = false;
        const auto now = std::chrono::steady_clock::now();
        if (s_forceProbe || std::chrono::duration<float>(now - s_lastProbeTime).count() >= 0.15f) {
            s_cachedTarget = selRef ? DestructionController::GetSingleton().InspectRef(selRef)
                                    : DestructionController::GetSingleton().InspectCrosshairTarget();
            s_lastProbeTime = now;
            s_forceProbe = false;
        }
        if (s_cachedTarget.hasTarget) {
            auto kindName = [&](Geom::DestructibleKind k) -> const char* {
                switch (k) {
                case Geom::DestructibleKind::Tree: return Tr(ru, "Tree", "Дерево");
                case Geom::DestructibleKind::Bush: return Tr(ru, "Bush", "Куст");
                case Geom::DestructibleKind::Rock: return Tr(ru, "Rock", "Камень");
                case Geom::DestructibleKind::Furniture: return Tr(ru, "Furniture", "Мебель");
                case Geom::DestructibleKind::Container: return Tr(ru, "Container", "Контейнер");
                case Geom::DestructibleKind::Pottery: return Tr(ru, "Pottery", "Керамика");
                case Geom::DestructibleKind::GenericProp: return Tr(ru, "GenericProp", "Прочее");
                default: return Tr(ru, "None", "Нет");
                }
            };
            ImGui::BulletText("Ref: 0x%08X (Type %u)%s",
                              s_cachedTarget.refFormID,
                              static_cast<unsigned>(s_cachedTarget.formType),
                              s_cachedTarget.zeroCollisionFallback ? " [ZeroCollision]" : "");
            if (!s_cachedTarget.editorId.empty()) {
                ImGui::BulletText("EDID: %s", s_cachedTarget.editorId.c_str());
            }
            if (!s_cachedTarget.modelPath.empty()) {
                ImGui::BulletText("NIF: %s", s_cachedTarget.modelPath.c_str());
            }
            ImGui::BulletText(Tr(ru, "Kind: %s | Breakable: %s (%s)", "Тип: %s | Ломается: %s (%s)"),
                              kindName(s_cachedTarget.kind),
                              s_cachedTarget.destructible ? Tr(ru, "YES", "ДА") : Tr(ru, "NO", "НЕТ"),
                              s_cachedTarget.reason.c_str());
            ImGui::BulletText(Tr(ru, "Extent: %.1f u | HP: %.1f / %.1f", "Размер: %.1f u | HP: %.1f / %.1f"),
                              s_cachedTarget.diagonalExtent,
                              s_cachedTarget.currentHp,
                              s_cachedTarget.maxHp);
            // Per-model switch, saved to Fluggegecheimen_blacklist.txt
            const bool blacklisted = s_cachedTarget.reason == "Blacklisted";
            if (!s_cachedTarget.modelPath.empty() && (s_cachedTarget.destructible || blacklisted)) {
                bool breaks = !blacklisted;
                if (ImGui::Checkbox(Tr(ru, "This model breaks (saved)", "Эта модель ломается (сохраняется)"), &breaks)) {
                    if (breaks) {
                        Config::GetSingleton().RemoveFromBlacklist(s_cachedTarget.modelPath);
                    } else {
                        Config::GetSingleton().AddToBlacklist(s_cachedTarget.modelPath);
                    }
                    s_forceProbe = true;
                }
            }
        } else {
            ImGui::BulletText("%s", Tr(ru, "None in range (<600 u)", "Нет объекта под прицелом (<600 u)"));
        }
    }
}
