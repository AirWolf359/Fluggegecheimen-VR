# Working on this port

`main` should always build and be safe to hand to a tester. Changes reach it through pull requests.

1. Branch from an up-to-date `main`: `fix/…`, `feature/…` or `docs/…`.
2. Keep each pull request to one subject. Say what changed and what was tried in the headset.
3. Wait for **Build Skyrim VR DLL** to pass. It compiles the DLL and runs the unit tests; it cannot test the game.
4. Let the other developer look at it, then merge.

## Getting a build to test

Open the pull request's *Checks* tab (or *Actions* for `main`), pick the run, and download the artifact at the bottom.
The zip installs with a mod manager. You need to be signed in to GitHub, and artifacts are deleted after 90 days.

Building on your own PC is described in [docs/VR_PORT.md](docs/VR_PORT.md).

## Good to know

- Keep changes to the original code small, so a newer original version is easier to merge. New features that are not
  about VR belong in the original mod if its author wants them.
- Rules that don't touch the game (`src/Config`, `src/Destruction/ObjectClassifier`, `src/Geometry`) can be unit tested
  in `tests/test_main.cpp`. Please add a test when you fix one.
- When reporting a problem, attach `Documents\My Games\Skyrim VR\SKSE\Fluggegecheimen.log`. For a freeze, first use
  Task Manager > Details > `SkyrimVR.exe` > *Create memory dump file*; the dump can hold personal data, so don't post it
  publicly.
- The code is GPL-3.0-or-later. Anyone who gets a build must be able to get its source.
