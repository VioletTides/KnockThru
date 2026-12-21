# KnockThru

By default, a double knock toggles Steam Frame passthrough (Room View), and a triple knock switches Room View between translucent and opaque. `knock_actions` in `config.json` can give each kind of knock other actions (`src/knock_actions.*`). The Actions page sets each kind, or every kind at once. The app runs on the Frame itself as a SteamVR overlay app.

Read `docs/README.md` before you change knock detection, calibration, or how the app switches passthrough. It links one page for each.

## Commands

- Host build and tests: `cmake -S . -B build && cmake --build build && ctest --test-dir build`
- Frame build: `scripts/build-arm64.sh` (Zig 0.16.0), output in `build-arm64/bin/`. It reads its source list from `CMakeLists.txt`, so add a new source file there only.
- Release ZIP: `python3 scripts/package.py --build-dir build-arm64 --version X.Y.Z`
- Detector tuning sweep: `KNOCKTHRU_TEST_SET="confirmed_peak=30" build/bin/detector_test`. Add `KNOCKTHRU_TEST_VERBOSE=1` to print every knock and event.
- Replay a recording from a bug report: `build/bin/detector_test knockthru-knocks.csv.gz`
- Battery use on the Frame: `scripts/measure.sh 60` prints each thread's CPU and wakeups per second over 60 s. On battery, it also prints average power in mW. With KnockThru stopped, it prints power only.
- Panel frame time: `build/bin/panel_preview --bench`. Cross-compile it with Zig to time it on the Frame.
- Slower pose rate trial: `KNOCKTHRU_TEST_DECIMATE=2 build/bin/detector_test` keeps every second sample.
- Pose tests with nobody wearing the headset: `scripts/frame-awake.sh on` keeps the Frame awake and tracking for 1 hour. Run `scripts/frame-awake.sh off` when done.
- Frame checks: `scripts/frame-check.sh MODE` runs one check over SSH, and the comment at its top lists the modes. `deploy` installs `build-arm64/bin` as the dev install. With nobody wearing the headset, `passthrough`, `cpu`, `snap`, `actions`, and `rollback` run on their own. `guided` asks the person wearing the headset for each kind of knock, checks the log, and asks about the new screens. All but `deploy` and `passthrough` need a `KNOCKTHRU_TEST_HOOK=1` build. SteamVR ignores Room View clicks while nobody wears the headset, so those steps skip then.

CI runs the host build, `ctest`, and the Frame build on every pull request.

## Rules

- Before a release, add the version's notes to `assets/whats-new.md`. The headset shows them after an update, and the release workflow copies them to GitHub.
- Keep `src/knock_detector.*` free of OpenVR types. The host tests replay the recordings in `tests/data/` through it.
- After any detector change, `ctest` must pass: no actions in `play`, `noise`, or `straps`, and no wrong actions in `mixed`. If you change a threshold, update the docs page that explains it.
- Read poses in `vr::TrackingUniverseStanding`. Poses in the raw universe are wrong on the Frame.
- `knockthru` and `knockthru-ctl` ship as byte-identical copies. SteamVR identifies apps by executable path, so management commands re-exec through `knockthru-ctl` to keep the resident app's identity.
- Call every gesture a "knock" in code, docs, and UI text.

## Commits

- Title in the imperative, under 60 characters: "Cut main loop wakeups", "Split panel.cpp by screen".
- For a speed change, put the before and after numbers from `scripts/measure.sh` or `panel_preview --bench` in the body.
