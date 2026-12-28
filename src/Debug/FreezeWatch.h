#pragma once

// Finds out where the game is stuck when it freezes. A thread of its own waits for the main loop to stop for a while and
// then logs whether that happened inside this mod, and which modules are on the main thread's stack.
namespace Fluggegecheimen::Debug::FreezeWatch
{
    enum class Place
    {
        Main,      // our part of the main update
        Render,    // our part of the render hook
        HitEvent,  // our hit event handler, on whatever thread the game calls it
        Count
    };

    // What tells us the game is loading: the main loop may stand still for long then, and that is no freeze
    enum class Loading
    {
        Game,  // between the pre-load and post-load messages of a save
        Menu,  // the loading screen is open
        Count
    };

    // Every frame, on the main thread. The first call while enabled starts the watch.
    void Beat() noexcept;

    // From the bFreezeWatch setting. Off: no reports; the watch thread, once started, only sleeps.
    void SetEnabled(bool enabled) noexcept;

    void SetLoading(Loading source, bool loading) noexcept;

    // Marks what this mod is doing while it is in scope. The name must be a literal.
    class Scope
    {
    public:
        Scope(Place place, const char* step) noexcept;
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        Place       place_;
        const char* previous_;
    };
}
