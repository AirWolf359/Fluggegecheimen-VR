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

    // Every frame, on the main thread. The first call starts the watch.
    void Beat() noexcept;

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
