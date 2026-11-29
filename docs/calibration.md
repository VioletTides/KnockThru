# How calibration works

Everyone knocks a little differently. Some people knock hard, and some barely touch. The default thresholds catch most knocks, but soft ones can slip under them. Calibration measures 10 of your knocks and fits the thresholds for that kind of knock to you.

## The walkthrough

![Calibrating a surface knock: pick the kind, read how to knock, knock 10 times while the bars fill, then knock twice to try it and save](../images/calibrate.gif)

1. **Pick** the kind of knock to calibrate: together, surface, headset, or finger.
2. **Learn** how to knock it, then press Start.
3. **Record** 10 single knocks within 90 s. A ring fills before each one, and one buzz means the knock counted.
4. **Try** the new thresholds by knocking twice. Save only unlocks once the try works, and the try never switches passthrough.

The first 3 s after Start (5 s for finger taps, so there's time to set the controllers down) don't count, so your hand coming down from the Start button isn't taken for a knock. After each counted knock, the next one waits 1 s, while the ring fills.

You can also calibrate from a terminal on the Frame with `knockthru --calibrate together` (or `surface`, `headset`, or `finger`). The result goes to `~/.config/knockthru/calibration.json`.

## How it hears soft knocks

While it records, calibration lowers the spike thresholds a long way: surface knocks need 30 m/s² instead of 60, together and headset knocks need 12 instead of 40, and finger taps need 2.5 instead of 3.3, with a rotation of 40 rad/s² instead of 55. That low, almost any movement looks like a knock, so calibration is much pickier about which spikes it counts.

Spikes less than 0.25 s apart are treated as one burst, and KnockThru judges the burst by its fastest knock. A burst counts when:

1. Nothing else happened in the 0.6 s before it. Waving makes clusters of spikes, and people pause between calibration knocks.
2. The controller came in at 0.25 m/s or faster. This approach speed is the controller's fastest speed in the 100 ms before the spike.
3. For surface knocks, the controller was nearly still beforehand, averaging under 0.6 m/s from 0.6 s to 0.15 s before the knock. Starting a swing from rest can spike before the real knock lands, and this check skips that early spike.
4. The spike reaches the floor for its kind (see below). A knock under the floor could never trigger anything, so the walkthrough says "too light" instead of counting it.

Together and headset knocks skip the stillness check, because a headset knock starts with your arm rising.

## Finger taps

A finger tap is heard from the headset's own motion, so it has no controller approach speed. Calibration judges it differently:

- The burst's knock is the one with the largest spike, not the fastest approach.
- The headset must be nearly still beforehand, under 0.6 m/s, like a surface knock. Nothing else happened in the 0.6 s before it.
- The bars, labeled "Rotation", show each knock's rotation instead of approach speed.
- Each knock records its spike and its rotation, the headset's angular acceleration in rad/s². The controllers can sit on a table, so Steam sounds replace the buzzes: `confirmation_positive.wav` for a counted knock (the 10th plays it once) and for a passing try, `confirmation_negative.wav` for a failed try, and `deck_ui_achievement_toast.wav` when you save. They come from Steam's own sound folder, like the click. With **Sounds** off, if a file is missing, or if there is no sound server, it buzzes instead.
- The spike threshold is 60 percent of your weakest spike, at least 3.3 m/s² and at most 150. The rotation threshold is 60 percent of your weakest rotation, at least 55 rad/s². The approach threshold is 0.
- Hold both controllers in one hand if you'd rather not set them down.
- If passthrough is off when you press Start, it turns on so you can see where to set the controllers down. It turns off again when you save, cancel, or run out of time, unless you turned it off yourself meanwhile.
- Knocks during the 5 s get-ready ring are ignored without a "Too soon" warning, because setting the controllers down jolts the headset. After the ring, "Too soon" still shows for a knock within 1 s of the last counted one.

## Why approach speed matters

The spike alone is a rough measure of how hard you knocked. The spike divides a change in speed by the time between two controller updates, and that time wobbles between 2 and 7 ms, so the same knock can give quite different spikes. How fast the controller came in is much steadier, and slow hand movements fall well under it. That's why calibration sets an approach threshold as well as a spike threshold.

## Turning 10 knocks into thresholds

Each kind of knock gets two thresholds, except a finger tap, which gets a spike threshold and a rotation threshold (see [Finger taps](#finger-taps) above):

- **Spike threshold:** 60 percent of your weakest recorded spike. It never goes below the floor for that kind, and never above 150 m/s².
- **Approach threshold:** 55 percent of your second slowest approach. Using the second slowest means one odd knock can't drag it down.

The floors stop calibration from setting a threshold so low that everyday movement gets through:

| Kind | Floor | What goes wrong below it |
| --- | --- | --- |
| Surface | 50 m/s² | Real surface doubles split apart |
| Together | 30 m/s² | Fitting the controller straps can bump them together into a double |
| Headset | 20 m/s² | Soft rebounds count as an extra knock and turn doubles into triples |
| Finger | 3.3 m/s², and 55 rad/s² of rotation | The defaults. The softest taps in `finger-soft3` peak at 3.45 m/s², and the even-knocks rule (see [How knock detection works](knock-detection.md#finger-taps)) keeps touching the headset from passing at this level. Touching it in `finger-handling2` makes a double tap at 45 rad/s², so calibration never goes under the defaults. A knock with less rotation than 55 rad/s² is "too light" too |

If a saved threshold is below its floor, KnockThru uses the floor.

Only one knock in a set has to reach the approach threshold. The second knock of a quick double starts from the rebound of the first, so it often comes in slow.
