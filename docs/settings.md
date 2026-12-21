# Settings

Put your settings in `~/.config/knockthru/config.json`. This file survives updates, and KnockThru reloads it within 2 s of a change. The dashboard tab writes to this file too.

```json
{
  "knock_types": ["together", "surface"],
  "blocked_apps": ["steam.app.620980"]
}
```

- `knock_types`: which knock kinds count: `together`, `surface`, and `headset`. The default is all three. Add `finger` to also count [finger knocks](knock-detection.md#finger-knocks-on-the-headset) on the headset. `headset` counts only controller knocks on the headset, so each works without the other. Finger knocks are off by default.
- `blocked_apps`: SteamVR app keys where knocks do nothing. Run `knockthru --current-app` while a game runs to get its key.
- `debug_port`: the CEF Remote Debugging port, from 1 to 65535. The default is 8080.
- `classic_bar_icon`: `true` shows the dashboard bar icon in the logo colors. The default `false` shows the logo in grey, and white on hover, like Steam's own icons.
- `logo`: which logo the KnockThru tab and the dashboard bar show: `auto`, `plain`, or `santa_hat`. The default `auto` wears a Santa hat from December 20 to January 1. **Logo** in General writes this key.
- `check_updates`: `false` stops the daily update check. By default, KnockThru asks GitHub for the latest release once a day, a minute after it starts. **Check for updates** in Updates works either way.
- `sounds`: `false` silences the click. By default, KnockThru plays SteamVR's dashboard click when a knock switches the style or the performance graph, and on panel buttons. Steam already clicks when passthrough changes.
- `knock_actions`: what each kind of knock (`together`, `surface`, `headset`, or `finger`) does twice (`"2"`) and thrice (`"3"`): `passthrough`, `style`, `perf_graph`, `dashboard`, `recenter`, `peek`, or `none`. `peek` turns passthrough on for `peek_seconds`, then off. A knock during a peek ends it early. If passthrough is already on, `peek` does nothing. Kinds and counts you leave out keep their default. `surface` sets both hands. `surface_left` and `surface_right` set one hand each, and win over `surface`. If `finger` is left out, finger knocks do what `headset` knocks do. **Actions** in the KnockThru tab writes this key. Its **Every knock** row sets every kind the same. For example, this makes knocking thrice on the headset show and hide the performance graph:

  ```json
  {
    "knock_actions": { "headset": { "3": "perf_graph" } }
  }
  ```
- `peek_seconds`: how long the `peek` action keeps passthrough on, in whole seconds from 2 to 60. The default is 10.
- `paused`: `true` while the **KnockThru** switch on Home is off. Knocks do nothing then.
- `detector`: overrides for the knock detector's settings, such as `confirmed_peak` or `max_gap_s`. `src/knock_detector.hpp` gives each one with its unit. Calibration sets the peaks for you. **Save** in Advanced writes this key, except for calibrated peaks, which it writes to `calibration.json`. **Restore defaults** removes it and deletes `calibration.json`.
- `advanced_warning_off`: `true` once someone turns on "Don't remind me" in the Advanced warning. Advanced then opens without the warning. The default is `false`.
- `tour_done`: `true` once the first-run tour is finished or skipped. Set it to `false` to see the tour the next time you open the KnockThru tab. General also has a Replay button.

Calibration writes `~/.config/knockthru/calibration.json`, with one entry per calibrated kind and one for finger knocks. **Factory reset** in General deletes it along with `config.json`.
