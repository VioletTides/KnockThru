# <img src="https://github.com/VioletTides/KnockThru/raw/readme-logo/logo-wordmark.svg" alt="KnockThru" width="400">

[![ci](https://github.com/VioletTides/KnockThru/actions/workflows/ci.yml/badge.svg)](https://github.com/VioletTides/KnockThru/actions/workflows/ci.yml)
[![downloads](https://img.shields.io/github/downloads/VioletTides/KnockThru/total)](https://github.com/VioletTides/KnockThru/releases)

Knock twice to turn on passthrough and see your room without taking off your Steam Frame. Knock thrice to switch between seeing the room through your game and seeing only the room.

![The view in the headset: knocking twice fades your room in over VR, knocking thrice shows only the room and then both again, and knocking twice more returns to VR](images/hero.gif)

<sub>Simulated passthrough. [Photo](https://commons.wikimedia.org/wiki/File:Living_room_(Unsplash).jpg) by Jarosław Ceborski (CC0).</sub>

## New in 1.4.0

- **Finger knocks**: knock twice on the side of the headset with a finger or your knuckles, no controller needed. Turn on **Finger on the headset** in [Knocks](#the-dashboard-tab).
- **A new KnockThru tab**: a sidebar like Steam's settings, and shaded drawings of the controllers and headset made from Valve's CAD files
- **More knock actions**: open or close the dashboard, recenter, or peek at the room for 10 s. Each hand can knock on a surface for a different action. See [How to knock](#how-to-knock).
- **Safer updates**: if a new version does not start, KnockThru goes back to the version you had
- **Less CPU**: with the KnockThru tab open, KnockThru uses 3 to 5 times less CPU time than 1.3.0. See [How well it works](#how-well-it-works).

## Install

1. On the Frame, turn on **Developer Mode**. Then turn on **CEF Remote Debugging** in the Developer settings. KnockThru needs it to press Steam's passthrough button, Room View, for you.
2. Click this button:

   [![Install with FrameDrop](images/framedrop-button.svg)](https://framedropvr.com/install?manifest=https%3A%2F%2Fgithub.com%2FVioletTides%2FKnockThru%2Freleases%2Flatest%2Fdownload%2Fknockthru.framedrop.json)

3. Open **Library → Non-Steam** and launch **KnockThru** once.

KnockThru presses Room View through Steam's own dashboard, so a Steam update can break it until a KnockThru update fixes it.

<details>
<summary>No PC? Install from the Frame itself</summary>

1. Do step 1 above.
2. On the Steam bar, open **Konsole**. Developer Mode adds it there.
3. Run this:

   ```sh
   curl -fsSL https://github.com/VioletTides/KnockThru/releases/latest/download/install.sh | sh
   ```

The script downloads the latest release and checks its SHA-256. It unpacks the release to `~/KnockThru`, adds KnockThru to your Steam library, and starts it. Run it again to reinstall. If SteamVR does not answer, go back to Gaming mode and launch KnockThru once from **Library → Non-Steam**.

</details>

<details>
<summary>Install with Frameloader</summary>

[Frameloader](https://www.frameloader.com) runs on macOS, Windows, and Linux.

1. Do step 1 above.
2. Pair Frameloader with the Frame, as its README describes.
3. Drop the Linux ARM64 ZIP from the releases page onto Frameloader.
4. Change **Library ID** to `KnockThru`, so a later reinstall replaces this copy. Then select **Install to Frame**.

Frameloader starts KnockThru, which registers with SteamVR and turns on autostart.

</details>

From now on KnockThru starts with SteamVR and runs in the background. The first time you open the KnockThru tab in the SteamVR dashboard, a short tour starts. It helps you pick your knocks, calibrate them if your knocks are soft, and try knocking twice and thrice.

To pause knocks, turn off the **KnockThru** switch on Home in the [dashboard tab](#the-dashboard-tab). To clear your settings and calibration, use **Factory reset** in General. To remove KnockThru, run `<install folder>/knockthru --uninstall --purge` in Konsole or over SSH, then delete the install folder. `--purge` also deletes your settings and calibration. Leave it out to keep them in `~/.config/knockthru`.

## How to knock

Any of these knocks works. Use the same kind for every knock in a set.

![Four ways to knock: knock the controllers together, knock one controller on a table, knock a controller on the headset, or knock a finger on the headset. Each one knocks twice, then thrice](images/knock-kinds.gif)

A surface knock also works on your leg. Keep the controller where the headset cameras can see it, because knocks out of view get missed more often.

A finger knock is a finger or your knuckles on the side of the headset. Finger knocks are off by default. To use them, open **Knocks** in the KnockThru tab and turn on **Finger on the headset**. They work with the controllers off.

Pause for a moment, then knock at a steady pace. After your last knock, KnockThru waits a moment in case another one follows.

![Timeline: two knocks, a wait of about 0.4 seconds, then passthrough turns on and both controllers buzz. Then knocking thrice, the same wait, and the style switches with two buzzes](images/timing.gif)

| You knock | What happens | You feel |
| --- | --- | --- |
| Twice | Passthrough turns on or off | One buzz |
| Thrice | The style switches between translucent and opaque. If passthrough is off, it stays off and opens in the new style next time | Two buzzes |
| Four or more times, or mixed kinds | Nothing | Nothing |

Those are the defaults. To change what knocking twice or thrice does, open **Actions** in the KnockThru tab and press a cell. The choices are: switch passthrough, switch the style, show or hide SteamVR's performance graph, open or close the dashboard, recenter, peek, or do nothing. Recenter makes the spot where you stand and the way you face the new centre. Peek turns passthrough on for 10 s, and any knock ends it early. The **Every knock** row sets every kind of knock at once, and the rows under it set one kind each. Knocks on a surface have a row for each hand.

You also hear a click. Steam clicks when passthrough turns on or off, and KnockThru clicks when the style or the performance graph switches. To turn off KnockThru's click, use **Sounds** in General.

Three buzzes mean something went wrong. See [Something not working?](#something-not-working) below.

## The dashboard tab

Open the SteamVR dashboard and pick the **KnockThru** tab to do everything by hand.

![The KnockThru dashboard tab](images/dashboard.png)

- **Home**: switch passthrough by hand, and pick **Translucent** (the room through your game) or **Opaque** (only the room). The **KnockThru** switch turns knocking off for a while without quitting the app. **Knocks in** your game turns knocks off only in the game you're playing, for games where you knock things on purpose.
- **Knocks**: pick which kinds of knock count, and calibrate each one, finger knocks included
- **Actions**: what knocking twice or thrice does, for every kind at once or for each kind
- **General**: Sounds, Logo, Guided tour, Report, and Factory reset
- **Updates**: your version, updates, and what's new
- **Advanced**: the knock detection tools

## Calibrate

If soft knocks get missed, calibrate that knock kind. Open **Knocks** in the KnockThru tab and press **Calibrate** on its row.

![Calibrating a surface knock: press Calibrate on its row, read how to knock, knock 10 times while the bars fill, then knock twice to try it and save](images/calibrate.gif)

1. Read how to knock it, then press **Start**.
2. Wait for the ring, then knock once. Do it 10 times. One buzz means a knock counted.
3. Knock twice to try the new calibration. If it works, press **Save calibration**.

## Updates

KnockThru checks GitHub for a new release once a day. When one is out, a yellow dot shows on **Updates** in the sidebar.

![Installing an update: the yellow dot on Updates, Install fills as it downloads, Restart, then a card says KnockThru updated to version 1.1.0](images/update.gif)

1. Open **Updates** and press **Install**. The button fills as the release downloads and gets checked.
2. Press **Restart**. KnockThru starts the new version.
3. A card says which version you have now and what changed. If you skipped versions, press **What's new** to see each one in Updates. Press **OK** to close the card.

If the install or the restart fails, a card gives the reason. If the new version does not start, KnockThru goes back to the version you had and says so. To check right away, press **Check for updates** in Updates. Updating through FrameDrop works too.

## Something not working?

- **Soft knocks don't register**: [Calibrate](#calibrate) that knock kind
- **Three buzzes after a knock**: KnockThru heard you but could not change passthrough. One cause is that **CEF Remote Debugging** is off. Turn it back on in the Frame's Developer settings. The dashboard tab also shows the reason.
- **One knock on the headset does two things**: another app, such as [frame-aux-shortcuts](https://github.com/sasaken1102r/frame-aux-shortcuts), also acts on knocks on the headset. Turn off headset knocks in one of the two apps.
- **Knocks do nothing in one game**: check the **Knocks in** switch for that game in the dashboard tab
- **Passthrough says "A Steam update moved the Room View button"**: KnockThru presses that button through Steam's own dashboard, so a Steam update can break it. Install the KnockThru [update](#updates) that fixes it. If none is out yet, report it.
- **Anything else**: [report it](#report-a-problem) from the headset

## Report a problem

You can send a bug report from the headset with your phone. You need a GitHub account.

![Reporting a problem: Report in General opens a card with a QR code. With the headset off, a phone scans the code through a lens, opens the report page, copies the report, and fills in a GitHub issue](images/report.gif)

1. Open **General** in the KnockThru tab and press **Report**.
2. Take off the headset. Hold your phone up to either lens and scan the QR code. Your phone must be on the same Wi-Fi as the Frame.
3. On your phone, press **Copy report and open GitHub**.
4. Paste the report, say what went wrong, and press **Create**.

The new issue already has your KnockThru and SteamVR versions filled in.

If knocks get missed or do the wrong thing, press **Record knocks** first. Then knock the way that goes wrong for 20 s. Your phone then gets one file, `knockthru-report.zip`, with the report and the recording, to attach to the issue.

If you have no phone, or the Frame is offline, press **Save to headset**. The report goes to `knockthru-report.txt` in your home folder, for you to attach to an issue.

## How it works

KnockThru runs on the Frame itself. It watches how your controllers and headset move, and when it hears a knock, it presses Room View on the SteamVR dashboard for you. Every change gets tested against real knocks recorded on a Frame.

- [How the app fits together](docs/how-the-app-works.md): what runs where, with diagrams
- [How knock detection works](docs/knock-detection.md): how it tells a knock from a swing of your arm
- [The test recordings](docs/test-recordings.md): the real motion every change gets tested against

## How well it works

The tests replay 23 recordings from a Frame, about 18 minutes of motion in all. With the default thresholds, `ctest` prints these results:

| Recording | Result |
| --- | --- |
| `play`, `noise`, and `straps`: 111 s of play, clapping, and strap fitting | 0 actions |
| `mixed`: 24 sets, twice and thrice with each kind of knock | 23 right, 0 wrong |
| `together`, `surface`, and `headset`: about 20 doubles each | 20, 18, and 22 doubles of the right kind |
| 7 finger recordings with no knocks: 310 s of head movement, strap fitting, and taking the headset off | 0 actions, with finger knocks on |
| `finger`, `finger-soft`, `finger-soft2`, `finger-soft3`, and `finger-sway`: 21 finger doubles, then about 23, 20, 20, and 30 | 21, 22, 19, 19, and 29 finger doubles, and nothing else |
| `finger-mixed`: 12 finger doubles and 12 finger triples | All 24, in order |

The KnockThru tab redraws only what changed and sleeps until its next frame is due. The table gives KnockThru's CPU time on one Frame, with each version showing the same screen:

| KnockThru tab showing | 1.3.0 | 1.4.0 |
| --- | --- | --- |
| Home | 0.80% | 0.25% |
| The tour | 3.20% | 0.80% |
| Calibrate, while recording | 7.80% | 1.60% |
| Closed | 0.10% | 0.10% |

CPU time is how long KnockThru's threads ran on a core, user and kernel time together, as a share of the time measured. 100% is one core busy the whole time, and the Frame has 8 cores. It counts time, not clock cycles or instructions. `scripts/measure.sh` reads it from `/proc` in 10 ms ticks, and each number averages two 20 s runs with the headset plugged in.

## For tinkerers

Put your settings in `~/.config/knockthru/config.json`. [The settings page](docs/settings.md) lists every key.

The rest needs a terminal on the Frame: Konsole, or SSH from a PC.

<details>
<summary>Calibrate from a terminal</summary>

```sh
<install folder>/knockthru --calibrate together
```

Use `together`, `surface`, or `headset`. Knock 10 times within 90 s. Each knock KnockThru hears gives one buzz. The new threshold goes to `~/.config/knockthru/calibration.json`, and the running app picks it up within 2 s.

</details>

<details>
<summary>Commands</summary>

Run these on the Frame, in Konsole or over SSH.

| Command | What it does |
| --- | --- |
| `knockthru` or `--install` | Register with SteamVR, turn on autostart, and start |
| `--uninstall` | Stop and remove from SteamVR. Keeps `~/.config/knockthru` |
| `--uninstall --purge` | Also delete `~/.config/knockthru`, SteamVR's autostart file for KnockThru, and the report files in your home folder |
| `--status` | Show registration, the running process, and passthrough state |
| `--update` | Install the latest GitHub release over this one and restart |
| `--report` | Write `~/knockthru-report.txt` with versions, settings, and logs, to attach to an issue |
| `--toggle`, `--style` | Turn passthrough on or off, or switch its style, once |
| `--detect` | Print knocks live without acting on them |

The log is `~/.config/knockthru/application.log`.

</details>

<details>
<summary>Manual installation</summary>

Copy the Linux ARM64 ZIP from the releases page to the Frame, then run:

```sh
unzip -oq knockthru-<version>-linux-arm64.zip -d ~/KnockThru
~/KnockThru/knockthru --install
```

</details>

<details>
<summary>Build</summary>

Host build and detector tests (any Linux with CMake and a C++20 compiler):

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Steam Frame build (needs Zig 0.16.0) and release ZIP (needs Python 3):

```sh
scripts/build-arm64.sh
python3 scripts/package.py --build-dir build-arm64 --version <version>
```

README images (needs Pillow, numpy, ffmpeg, and Chromium, after the host build):

```sh
python3 scripts/readme_media.py
```

To write only some images, name them, as in `python3 scripts/readme_media.py hero timing`. The hero, knock-kinds, and timing images skip the panel renders and take under 40 s each.

The hero's room is `images/photos/living-room.jpg`, a CC0 photo from [Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Living_room_(Unsplash).jpg). `room_scene()` in `scripts/readme_media.py` turns it grey and tints it with SteamVR's default passthrough hue. The tour's knock card shows the same room and the hero's aurora. `scripts/card_views.py` writes both into `src/card_views.hpp`.

The controller and headset sprites in `images/cad/` come from Valve's CAD files. To render them again, download the STEP files from [Valve's Steam Frame repository](https://gitlab.steamos.cloud/SteamHardware/SteamFrame) into one folder. Then run this, which needs cadquery and opencv-python and takes about 12 minutes:

```sh
python3 scripts/cad_sprites.py <CAD folder>
```

Then trace them into `src/sprite_shapes.hpp`, and build the logo from those outlines. The logo script writes `src/logo_shapes.hpp`, `images/logo.svg`, `images/logo-wordmark.svg`, `images/logo-wordmark-santa.svg`, and `images/social-preview.png`. It needs numpy, opencv-python, fontTools, Pillow, and rsvg-convert.

```sh
python3 scripts/trace_sprites.py
python3 scripts/logo.py
```

From December 20 to January 1, the app puts a Santa hat on the logo. On the same days, `.github/workflows/readme-logo.yml` shows the hat wordmark at the top of this README. The README loads the wordmark from the `readme-logo` branch, which the workflow updates each day.

To replay the knock recording from a bug report, unzip the report and run this:

```sh
build/bin/detector_test knockthru-knocks.csv.gz
```

[`docs/`](docs/README.md) explains how knock detection and calibration work, and how the app fits together.

</details>

## Contributing

To change KnockThru, open a pull request. CI runs the host build, `ctest`, and the Steam Frame build on it. [AGENTS.md](AGENTS.md) lists the project's rules, such as calling every gesture a knock.

## Credits

- [KominoVR/frame-passthrough-shortcuts](https://github.com/KominoVR/frame-passthrough-shortcuts) (MIT): app scaffolding, style switch, and packaging
- [toorux/steam-frame-passthrough-toggle](https://github.com/toorux/steam-frame-passthrough-toggle) (MIT): the Room View button click through the debug port

- The controller and headset drawings are rendered from [Valve's Steam Frame CAD files](https://gitlab.steamos.cloud/SteamHardware/SteamFrame) (CC BY-NC-SA 4.0). Those images keep that license. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). KnockThru is not associated with or endorsed by Valve.

[MIT licensed](LICENSE)

Developed with help from coding agents
