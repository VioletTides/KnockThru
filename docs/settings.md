# Settings

Put your settings in `~/.config/knockthru/config.json`. This file survives updates, and KnockThru reloads it within 2 s of a change. The dashboard tab writes to this file too.

```json
{
  "knock_types": ["together", "surface"],
  "blocked_apps": ["steam.app.620980"]
}
```

- `knock_types`: which knock kinds count: `together`, `surface`, `headset`, and `hand`. The default is together, surface, and headset. Add `hand` to turn on hand knocks, which reads the headset every 2 ms while it's in use and so costs some battery: on a Frame, 514 wakeups a second instead of 30 while you wear it, and nothing extra once you take it off. The **Tap on headset** switch on the dashboard tab does the same.
- `blocked_apps`: SteamVR app keys where knocks do nothing. Run `knockthru --current-app` while a game runs to get its key.
- `debug_port`: the CEF Remote Debugging port, from 1 to 65535. The default is 8080.
- `classic_bar_icon`: `true` shows the dashboard bar icon in the logo colors. The default `false` shows the logo in grey, and white on hover, like Steam's own icons.
- `check_updates`: `false` stops the daily update check. By default, KnockThru asks GitHub for the latest release once a day, a minute after it starts. **Check for updates** in Settings works either way.
- `sounds`: `false` silences KnockThru's sounds. By default, KnockThru plays SteamVR's dashboard click when a knock switches the style or the performance graph, and on panel buttons. Steam already clicks when passthrough changes. A Tap on headset calibration also plays Steam's confirmation sounds instead of buzzing. With `sounds` off, it buzzes.
- `knock_actions`: what each kind of knock (`together`, `surface`, `headset`, or `hand`) does twice (`"2"`) and thrice (`"3"`): `passthrough`, `style`, `perf_graph`, or `none`. Kinds and counts you leave out keep their default. **Knock actions** in Settings writes this key, and sets every kind the same. For example, this makes knocking thrice on the headset show and hide the performance graph:

  ```json
  {
    "knock_actions": { "headset": { "3": "perf_graph" } }
  }
  ```
- `paused`: `true` while the **KnockThru On** switch is off. Knocks do nothing then.
- `detector`: overrides for the knock detector's settings, such as `confirmed_peak` or `max_gap_s`. `src/knock_detector.hpp` gives each one with its unit. Calibration sets the peaks for you. **Keep after restart** in Advanced writes this key, except for calibrated peaks, which it writes to `calibration.json`. **Restore defaults** removes it and deletes `calibration.json`.
- `advanced_warning_off`: `true` once someone turns on "Don't remind me" in the Advanced warning. Advanced in Settings then opens without the warning. The default is `false`.
- `tour_done`: `true` once the first-run tour is finished or skipped. Set it to `false` to see the tour the next time you open the KnockThru tab. Settings also has a Replay button.

Calibration writes `~/.config/knockthru/calibration.json`, with one entry per calibrated kind. **Factory reset** in Settings deletes it along with `config.json`.
