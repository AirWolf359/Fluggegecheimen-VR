#include "Plugin.h"
#include "Debug/FreezeWatch.h"

#include "Config/Config.h"
#include "Destruction/DestructionController.h"
#include "Destruction/HitDetector.h"
#include "Destruction/PersistenceStore.h"
#include "Engine/Addresses.h"
#include "Engine/MeshExtractor.h"
#include "Physics/ShardManager.h"
#include "UI/SettingsOverlay.h"
#include "Version.h"

#include <spdlog/sinks/basic_file_sink.h>

#include <chrono>

namespace Fluggegecheimen
{
    namespace
    {
        struct MainUpdateHook
        {
            static void thunk()
            {
                Debug::FreezeWatch::Beat();
                orig();

                static auto lastTick = std::chrono::steady_clock::now();
                const auto now = std::chrono::steady_clock::now();
                const float dt = std::clamp(std::chrono::duration<float>(now - lastTick).count(), 0.001f, 0.1f);
                lastTick = now;

                DestructionController::GetSingleton().TickMainUpdate(dt);
#if defined(EXCLUSIVE_SKYRIM_VR)
                UI::SettingsOverlay::CheckRenderHook(dt);
#endif
            }
            static inline REL::Relocation<decltype(thunk)> orig;
        };

        // The loading screen: the main loop may stand still behind it for a long time
        class LoadingMenuWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            static LoadingMenuWatch* GetSingleton()
            {
                static LoadingMenuWatch instance;
                return &instance;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (event && event->menuName == RE::LoadingMenu::MENU_NAME) {
                    Debug::FreezeWatch::SetLoading(Debug::FreezeWatch::Loading::Menu, event->opening);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void ApplyFreezeWatchSetting()
        {
            Debug::FreezeWatch::SetEnabled(Config::GetSingleton().GetSettings().freezeWatch);
        }

        void OnSKSEMessage(SKSE::MessagingInterface::Message* msg)
        {
            if (!msg) {
                return;
            }
            switch (msg->type) {
            case SKSE::MessagingInterface::kDataLoaded:
                Config::GetSingleton().InitializePaths("Data/SKSE/Plugins");
                Config::GetSingleton().LoadFromDisk();
                ApplyFreezeWatchSetting();
                if (auto* ui = RE::UI::GetSingleton()) {
                    ui->AddEventSink<RE::MenuOpenCloseEvent>(LoadingMenuWatch::GetSingleton());
                }
                DestructionController::GetSingleton().OnDataLoaded();
                HitDetector::GetSingleton().RegisterSinks();
#if defined(EXCLUSIVE_SKYRIM_VR)
                UI::SettingsOverlay::EnsureRenderHook();
#endif
                break;
            case SKSE::MessagingInterface::kPreLoadGame:
                Debug::FreezeWatch::SetLoading(Debug::FreezeWatch::Loading::Game, true);
                DestructionController::GetSingleton().OnPreLoadGame();
                break;
            case SKSE::MessagingInterface::kPostLoadGame:
            case SKSE::MessagingInterface::kNewGame:
                Debug::FreezeWatch::SetLoading(Debug::FreezeWatch::Loading::Game, false);
                Config::GetSingleton().LoadFromDisk();
                ApplyFreezeWatchSetting();
                DestructionController::GetSingleton().OnPostLoadGame();
                break;
            default:
                break;
            }
        }
    }

    void InitializeLogging()
    {
        auto logPath = SKSE::log::log_directory();
        if (!logPath) {
            return;
        }
        *logPath /= "Fluggegecheimen.log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath->string(), true);
        auto logger = std::make_shared<spdlog::logger>("global", std::move(sink));
        logger->set_level(spdlog::level::info);
        logger->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(logger));
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
    }

    bool InstallHooks()
    {
        SKSE::AllocTrampoline(128);
        auto& trampoline = SKSE::GetTrampoline();

        const std::uintptr_t mainCallSite = Addr::MainUpdate.address() + Addr::MainUpdateCall();
        const auto opcode = *reinterpret_cast<const std::uint8_t*>(mainCallSite);
        if (opcode != 0xE8) {
            spdlog::error("InstallHooks: unexpected opcode 0x{:02X} at MainUpdate callsite 0x{:X}.", opcode, mainCallSite);
            return false;
        }
        MainUpdateHook::orig = trampoline.write_call<5>(mainCallSite, MainUpdateHook::thunk);
        spdlog::info("InstallHooks: hooked MainUpdate at 0x{:X}.", mainCallSite);

        UI::SettingsOverlay::GetSingleton().InstallRenderHook();
        return true;
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse);
    Fluggegecheimen::InitializeLogging();

    const auto runtimeVer = REL::Module::get().version();
    spdlog::info(
        "{} VR {}{} loaded, based on {} (runtime {}.{}.{}.{}).",
        Version::NAME,
        Version::FULL,
        Version::COMMIT.empty() ? std::string() : fmt::format(" ({})", Version::COMMIT),
        Version::BASE,
        runtimeVer.major(),
        runtimeVer.minor(),
        runtimeVer.patch(),
        runtimeVer.build());

#if defined(EXCLUSIVE_SKYRIM_VR)
    // This DLL is built for Skyrim VR only: every structure layout and address below is VR 1.4.15
    if (runtimeVer != SKSE::RUNTIME_VR_1_4_15) {
        spdlog::critical("This is the Skyrim VR build and needs Skyrim VR 1.4.15; not loading.");
        return false;
    }
#endif

    Fluggegecheimen::PersistenceStore::GetSingleton().RegisterSerializationCallbacks();

    if (const auto* messaging = SKSE::GetMessagingInterface()) {
        messaging->RegisterListener(Fluggegecheimen::OnSKSEMessage);
    }

    return Fluggegecheimen::InstallHooks();
}
