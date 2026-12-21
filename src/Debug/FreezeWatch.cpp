// Built without the precompiled header: CommonLibSSE-NG and windows.h do not mix
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Debug/FreezeWatch.h"

#include <spdlog/spdlog.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace Fluggegecheimen::Debug::FreezeWatch
{
    namespace
    {
        constexpr std::uint64_t kFirstReportMs = 10'000;
        constexpr std::uint64_t kSecondReportMs = 30'000;  // the same stack again: waiting; another one: an endless loop
        constexpr std::size_t   kMaxStackBytes = 128 * 1024;
        constexpr int           kMaxFrames = 40;

        std::atomic<std::uint64_t> g_beats{ 0 };
        std::atomic<const char*>   g_step[static_cast<int>(Place::Count)]{};
        std::atomic<int>           g_depth[static_cast<int>(Place::Count)]{};
        HANDLE                     g_mainThread = nullptr;
        std::uintptr_t             g_stackTop = 0;

        std::string StepText(Place place)
        {
            const auto  i = static_cast<int>(place);
            const char* step = g_step[i].load();
            return g_depth[i].load() > 0 ? (step ? step : "?") : "no";
        }

        bool FollowsCall(std::uintptr_t address)
        {
            // Only asked for addresses inside a module's code, so the bytes before can be read
            const auto* p = reinterpret_cast<const std::uint8_t*>(address);
            if (p[-5] == 0xE8) {
                return true;
            }
            for (int len = 2; len <= 7; ++len) {
                if (p[-len] == 0xFF && (p[-len + 1] & 0x38) == 0x10) {
                    return true;
                }
            }
            return false;
        }

        std::string ModuleText(std::uintptr_t address)
        {
            HMODULE mod = nullptr;
            if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      reinterpret_cast<LPCWSTR>(address), &mod)) {
                return {};
            }
            char        path[MAX_PATH]{};
            const DWORD length = ::GetModuleFileNameA(mod, path, MAX_PATH);
            std::string name(path, length);
            name.erase(0, name.find_last_of("\\/") + 1);  // the folder can hold the user's name
            return fmt::format("{}+{:X}", name, address - reinterpret_cast<std::uintptr_t>(mod));
        }

        void LogMainThreadStack()
        {
            std::vector<std::uint8_t> stack(kMaxStackBytes);  // before the suspend: no heap use while the thread is stopped
            CONTEXT                   context{};
            context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            std::size_t copied = 0;
            if (::SuspendThread(g_mainThread) == static_cast<DWORD>(-1)) {
                spdlog::warn("FreezeWatch: the main thread cannot be looked at (error {}).", ::GetLastError());
                return;
            }
            const bool ok = ::GetThreadContext(g_mainThread, &context) != 0;
            if (ok && context.Rsp < g_stackTop) {
                SIZE_T read = 0;
                const auto wanted = static_cast<SIZE_T>(g_stackTop - context.Rsp);
                ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(context.Rsp), stack.data(),
                                    wanted < kMaxStackBytes ? wanted : kMaxStackBytes, &read);
                copied = read;
            }
            ::ResumeThread(g_mainThread);
            if (!ok) {
                spdlog::warn("FreezeWatch: the main thread's state cannot be read.");
                return;
            }

            spdlog::warn("FreezeWatch: main thread is at {}. Return addresses on its stack, innermost first (may include old ones):",
                         ModuleText(context.Rip));
            int logged = 0;
            for (std::size_t at = 0; at + sizeof(std::uintptr_t) <= copied && logged < kMaxFrames; at += sizeof(std::uintptr_t)) {
                std::uintptr_t value = 0;
                std::memcpy(&value, stack.data() + at, sizeof(value));
                DWORD64 base = 0;
                if (value < 0x10000 || !::RtlLookupFunctionEntry(value, &base, nullptr) || value < base + 0x1000 || !FollowsCall(value)) {
                    continue;
                }
                if (const auto text = ModuleText(value); !text.empty()) {
                    spdlog::warn("FreezeWatch:   {}", text);
                    ++logged;
                }
            }
        }

        void Report(std::uint64_t stoppedMs)
        {
            spdlog::warn("FreezeWatch: the game's main loop has not run for {} s (normal while loading). Inside this mod: main update={}, "
                         "render hook={}, hit event={}.",
                         stoppedMs / 1000, StepText(Place::Main), StepText(Place::Render), StepText(Place::HitEvent));
            LogMainThreadStack();
        }

        void Watch()
        {
            std::uint64_t lastBeats = 0;
            std::uint64_t lastChange = ::GetTickCount64();
            int           reports = 0;
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                const auto now = ::GetTickCount64();
                const auto beats = g_beats.load();
                if (beats != lastBeats) {
                    if (reports > 0) {
                        spdlog::info("FreezeWatch: the main loop runs again after {} s.", (now - lastChange) / 1000);
                    }
                    lastBeats = beats;
                    lastChange = now;
                    reports = 0;
                    continue;
                }
                const auto stopped = now - lastChange;
                if ((reports == 0 && stopped >= kFirstReportMs) || (reports == 1 && stopped >= kSecondReportMs)) {
                    ++reports;
                    Report(stopped);
                }
            }
        }
    }

    void Beat() noexcept
    {
        if (g_beats.fetch_add(1) != 0) {
            return;
        }
        g_stackTop = reinterpret_cast<std::uintptr_t>(reinterpret_cast<const NT_TIB*>(::NtCurrentTeb())->StackBase);
        if (!::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentThread(), ::GetCurrentProcess(), &g_mainThread,
                               THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
            return;
        }
        try {
            std::thread(Watch).detach();
            spdlog::info("FreezeWatch: watching the main loop.");
        } catch (...) {
        }
    }

    Scope::Scope(Place place, const char* step) noexcept : place_(place)
    {
        previous_ = g_step[static_cast<int>(place)].exchange(step);
        g_depth[static_cast<int>(place)].fetch_add(1);
    }

    Scope::~Scope()
    {
        g_depth[static_cast<int>(place_)].fetch_sub(1);
        g_step[static_cast<int>(place_)].store(previous_);
    }
}
