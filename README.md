# <img src="images/logo-wordmark.svg" alt="KnockThru" width="400">

[![ci](https://github.com/VioletTides/KnockThru/actions/workflows/ci.yml/badge.svg)](https://github.com/VioletTides/KnockThru/actions/workflows/ci.yml)
[![downloads](https://img.shields.io/github/downloads/VioletTides/KnockThru/total)](https://github.com/VioletTides/KnockThru/releases)

Knock twice to turn on passthrough and see your room without taking off your Steam Frame. Knock thrice to switch between seeing the room through your game and seeing only the room.

![The view in the headset: knocking twice fades your room in over VR, knocking thrice shows only the room and then both again, and knocking twice more returns to VR](images/hero.gif)

<sub>Simulated passthrough. [Photo](https://commons.wikimedia.org/wiki/File:Living_room_(Unsplash).jpg) by Jarosław Ceborski (CC0).</sub>

## How it works

KnockThru runs on the Frame itself. It watches how your controllers and headset move, and when it hears a knock, it presses Room View on the SteamVR dashboard for you. Every change gets tested against real knocks recorded on a Frame.

- [How the app fits together](docs/how-the-app-works.md): what runs where, with diagrams
- [How knock detection works](docs/knock-detection.md): how it tells a knock from a swing of your arm
- [The test recordings](docs/test-recordings.md): the real motion every change gets tested against

## How well it works

The tests replay 20 recordings from a Frame, 1052 s of motion in all. Ten of them are for Tap on headset: taps, and head movement or touching that must not count as one. `ctest` prints these results:

| Recording | Result |
| --- | --- |
| `play`, `noise`, and `straps`: 111 s of play, clapping, and strap fitting | 0 actions |
| `mixed`: 24 sets, twice and thrice with each kind of knock | 23 right, 0 wrong |
| `together`, `surface`, and `headset`: about 20 doubles each | 20, 18, and 22 doubles of the right kind |

With **Tap on headset** on, the same replay also runs the tap recordings:

| Recording | Result |
| --- | --- |
| `finger`: 21 doubles tapped on the side of the headset, controllers on the table | 21 doubles, nothing else |
| `finger-soft`: about 23 doubles of the softest taps that should count | 22 doubles, nothing else |
| `finger-soft2` and `finger-soft3`: about 20 soft doubles each, recorded after the thresholds were set | 19 and 19 doubles, nothing else |
| `finger-mixed`: 12 doubles and 12 triples of taps | all 24 sets, in order |
| `finger-sway`: about 30 doubles while walking and turning | 29 doubles, nothing else |
| `finger-noise`, `finger-handling`, `finger-handling2` and `finger-idle`: 240 s of looking around, nodding, shaking the head, fitting or pushing the headset, and sitting still | 0 actions |

With taps on, `play`, `noise`, `straps`, and every controller recording keep the results above, and no tap counts in any of them. A tap is judged by whether it changes how the head is moving, not by how fast the head goes, so tapping while you walk or turn your head still works: in the sway recording the head was moving at up to 0.55 m/s as the taps landed, and 29 of about 30 taps were heard.

In standby, KnockThru 1.4.0 uses 0.05% of one CPU core and wakes 20 times a second, measured on a Frame with `scripts/measure.sh 60`. With **Tap on headset** on, it reads the headset every 3 ms while you wear it: 0.60% of a core and 346 wakeups a second. Read every 2 ms, that was 0.73% and 514. As soon as you take the headset off, the Frame's proximity sensor tells SteamVR, and KnockThru stops reading poses and looking for knocks of any kind until you put it back on, back to 0.05% and 20 wakeups a second whether the controllers are off, still, or moving. The battery gauge can't tell the difference: those runs read 3399, 3469, and 3512 mW against 3489 mW before, while one run alone swung between 2728 and 6150 mW.

## Install

1. On the Frame, turn on **Developer Mode**. Then turn on **CEF Remote Debugging** in the Developer settings. KnockThru needs it to press Steam's passthrough button, Room View, for you.
2. Click this button:

   [![Install with FrameDrop](images/framedrop-button.svg)](https://framedropvr.com/install?manifest=https%3A%2F%2Fgithub.com%2FVioletTides%2FKnockThru%2Freleases%2Flatest%2Fdownload%2Fknockthru.framedrop.json)

3. Open **Library → Non-Steam** and launch **KnockThru** once.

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

From now on KnockThru starts with SteamVR and runs in the background. The first time you open the KnockThru tab in the SteamVR dashboard, a short tour starts. It helps you pick your knocks, calibrate them, and try knocking twice and thrice.

To pause knocks, turn off the **KnockThru On** switch at the top of the [dashboard tab](#the-dashboard-tab). To clear your settings and calibration, use **Factory reset** in Settings. To remove KnockThru, run `<install folder>/knockthru --uninstall --purge` in Konsole or over SSH, then delete the install folder. `--purge` also deletes your settings and calibration. Leave it out to keep them in `~/.config/knockthru`.

## How to knock

Any of these four knocks works. Use the same kind for every knock in a set. The fourth, **Tap on headset**, is a tap on the side of the headset with a finger or your knuckles, and it's on by default like the others ([more](#tap-on-headset)).

![Four ways to knock: knock the controllers together, knock one controller on a table, knock on the headset with a controller, or tap the headset with a finger. Each one knocks twice, then thrice](images/knock-kinds.gif)

A surface knock also works on your leg. Keep the controller where the headset cameras can see it, because knocks out of view get missed more often.

Pause for a moment, then knock at a steady pace. After your last knock, KnockThru waits a moment in case another one follows.

![Timeline: two knocks, a wait of about 0.4 seconds, then passthrough turns on and both controllers buzz. Then knocking thrice, the same wait, and the style switches with two buzzes](images/timing.gif)

| You knock | What happens | You feel |
| --- | --- | --- |
| Twice | Passthrough turns on or off | One buzz |
| Thrice | The style switches between translucent and opaque. If passthrough is off, it stays off and opens in the new style next time | Two buzzes |
| Four or more times, or mixed kinds | Nothing | Nothing |

Those are the defaults. To change what knocking twice or thrice does, open **Settings** and press **Change** on **Knock actions**. The choices are: switch passthrough, switch the style, show or hide SteamVR's performance graph, or do nothing. To give each kind of knock its own actions, set `knock_actions` in the [settings file](docs/settings.md).

You also hear a click. Steam clicks when passthrough turns on or off, and KnockThru clicks when the style or the performance graph switches. To turn off KnockThru's click, use **Sounds** in Settings.

Three buzzes mean something went wrong. See [Something not working?](#something-not-working) below.

A [tap on the headset](#tap-on-headset) never buzzes, because the controllers may be on the table. You still hear Steam's click when passthrough switches, and KnockThru's click for the style or the performance graph unless **Sounds** is off. The dashboard tab shows any error.

### Tap on headset

You can also tap the side of the headset with a finger or your knuckles, with no controller. The settings file and the docs call this a finger tap. It's on by default. KnockThru has to read the headset every 3 ms to hear it, which costs some battery while you wear the headset. To turn it off, press **Tap on headset** on the [dashboard tab](#the-dashboard-tab), or leave `finger` out of `knock_types` in the [settings file](docs/settings.md). If it misses your taps, [calibrate](#calibrate) it. Set the controllers down first, or hold both in one hand, because a controller that gets knocked turns it into a headset knock.

If Tap on headset misses your taps or hears taps you didn't make, please [report it](#report-a-problem).

## The dashboard tab

Open the SteamVR dashboard and pick the **KnockThru** tab to do everything by hand.

![The KnockThru dashboard tab](images/dashboard.png)

- **Passthrough** and **Style**: switch passthrough by hand, and pick **Translucent** (the room through your game) or **Opaque** (only the room)
- **KnockThru On**: turns knocking off for a while without quitting the app
- **Controllers together**, **Controller on a surface**, **Knock on the headset**, **Tap on headset**: pick which knock kinds count
- **Knocks in** your game: turns knocks off only in the game you're playing, for games where you knock things on purpose
- **Settings**: updates, Calibrate, Knock actions, Sounds, Guided tour, Report, Advanced, and Factory reset

## Calibrate

If soft knocks get missed, calibrate that knock kind. Open **Settings** in the KnockThru tab and press **Calibrate**.

![Calibrating a surface knock: pick the kind, read how to knock, knock 10 times while the bars fill, then knock twice to try it and save](images/calibrate.gif)

1. Pick the knock kind to calibrate.
2. Read how to knock it, then press **Start**.
3. Wait for the ring, then knock once. Do it 10 times. One buzz means a knock counted. For Tap on headset, you hear Steam's confirmation sound instead of a buzz, and you get 5 s after **Start** to set the controllers down.
4. Knock twice to try the new calibration. If it works, press **Save**. For Tap on headset, a passing try plays the confirmation sound, a failed one a lower sound, and saving plays a fanfare. With **Sounds** off, or if the sounds can't play, it buzzes instead.

## Updates

KnockThru checks GitHub for a new release once a day. When one is out, a yellow dot shows on the **Settings** button.

![Installing an update: the yellow dot on the Settings button, Install 1.1.0 fills as it downloads, Restart, then a card says KnockThru updated to version 1.1.0](images/update.gif)

1. Open **Settings** and press **Install**. The button fills as the release downloads and gets checked.
2. Press **Restart**. KnockThru starts the new version.
3. A card says which version you have now and what changed. If you skipped versions, press **What's new** to see each one. Press **OK** to close the card.

If the install or the restart fails, a card gives the reason. To check right away, press **Check for updates** in Settings. Updating through FrameDrop works too.

## Something not working?

- **Soft knocks don't register**: [Calibrate](#calibrate) that knock kind
- **Three buzzes after a knock**: KnockThru heard you but could not change passthrough. One cause is that **CEF Remote Debugging** is off. Turn it back on in the Frame's Developer settings. The dashboard tab also shows the reason.
- **Knocks do nothing in one game**: check the **Knocks in** switch for that game in the dashboard tab
- **Passthrough says "A Steam update moved the Room View button"**: KnockThru presses that button through Steam's own dashboard, so a Steam update can break it. Install the KnockThru [update](#updates) that fixes it. If none is out yet, report it.
- **Anything else**: [report it](#report-a-problem) from the headset

## Report a problem

You can send a bug report from the headset with your phone. You need a GitHub account.

![Reporting a problem: Report in Settings opens a card with a QR code. With the headset off, a phone scans the code through a lens, opens the report page, copies the report, and fills in a GitHub issue](images/report.gif)

1. Open **Settings** in the KnockThru tab and press **Report**.
2. Take off the headset. Hold your phone up to either lens and scan the QR code. Your phone must be on the same Wi-Fi as the Frame.
3. On your phone, press **Copy report and open GitHub**.
4. Paste the report, say what went wrong, and press **Create**.

The new issue already has your KnockThru and SteamVR versions filled in.

If knocks get missed or do the wrong thing, press **Record knocks** first. Then knock the way that goes wrong for 20 s. Your phone then gets one file, `knockthru-report.zip`, with the report and the recording, to attach to the issue.

If you have no phone, or the Frame is offline, press **Save to headset**. The report goes to `knockthru-report.txt` in your home folder, for you to attach to an issue.

## For tinkerers

Put your settings in `~/.config/knockthru/config.json`. [The settings page](docs/settings.md) lists every key.

The rest needs a terminal on the Frame: Konsole, or SSH from a PC.

<details>
<summary>Calibrate from a terminal</summary>

```sh
<install folder>/knockthru --calibrate together
```

Use `together`, `surface`, `headset`, or `finger`. Knock 10 times within 90 s. Each knock KnockThru hears gives one buzz. The new threshold goes to `~/.config/knockthru/calibration.json`, and the running app picks it up within 2 s.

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
unzip -oq knockthru-1.3.0-linux-arm64.zip -d ~/KnockThru
~/KnockThru/knockthru --install
```

</details>

<details>
<summary>Build</summary>

Host build and detector tests (any Linux with CMake and a C++17 compiler):

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Steam Frame build (needs Zig 0.16.0) and release ZIP (needs Python 3):

```sh
scripts/build-arm64.sh
python3 scripts/package.py --build-dir build-arm64 --version 1.3.0
```

README images (needs Pillow, numpy, ffmpeg, and Chromium, after the host build):

```sh
python3 scripts/readme_media.py
```

To write only some images, name them, as in `python3 scripts/readme_media.py hero timing`. The hero, knock-kinds, and timing images skip the panel renders and take under 40 s each.

The hero's room is `images/photos/living-room.jpg`, a CC0 photo from [Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Living_room_(Unsplash).jpg). `room_scene()` in `scripts/readme_media.py` turns it grey and tints it with SteamVR's default passthrough hue.

The controller and headset sprites in `images/cad/` come from Valve's CAD files. To render them again, download the STEP files from [Valve's Steam Frame repository](https://gitlab.steamos.cloud/SteamHardware/SteamFrame) into one folder. Then run this, which needs cadquery and opencv-python and takes about 12 minutes:

```sh
python3 scripts/cad_sprites.py <CAD folder>
```

The tap hand sprite comes from `images/cad/hand.svg`. To make `src/sprite_hand.hpp` and `images/cad/hand.png` again, run `python3 scripts/trace_hand.py`. It needs numpy, opencv-python, and svgpathtools.

To replay the knock recording from a bug report, unzip the report and run this:

```sh
build/bin/detector_test knockthru-knocks.csv.gz
```

[`docs/`](docs/README.md) explains how knock detection and calibration work, and how the app fits together.

</details>

## Credits

- [KominoVR/frame-passthrough-shortcuts](https://github.com/KominoVR/frame-passthrough-shortcuts) (MIT): app scaffolding, style switch, and packaging
- [toorux/steam-frame-passthrough-toggle](https://github.com/toorux/steam-frame-passthrough-toggle) (MIT): the Room View button click through the debug port

- The controller and headset drawings are rendered from [Valve's Steam Frame CAD files](https://gitlab.steamos.cloud/SteamHardware/SteamFrame) (CC BY-NC-SA 4.0). Those images keep that license. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). KnockThru is not associated with or endorsed by Valve.
- The tap hand is the `hand-finger-right` icon from [Tabler Icons](https://github.com/tabler/tabler-icons) (MIT). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

[MIT licensed](LICENSE)

Developed with help from coding agents
