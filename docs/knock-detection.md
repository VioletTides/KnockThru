# How knock detection works

KnockThru watches how your controllers and headset move, and looks for the short, sharp stop that a knock makes.

## What KnockThru can see

SteamVR tells apps where each device is and how fast it's moving, and KnockThru checks about once a millisecond. Apps can't read the controllers' accelerometers. When a device's speed jumps suddenly, KnockThru works out how sharp the jump was, in m/s². These pages call that a **spike**.

## Why a big spike isn't enough

Swinging your arm in a game can spike harder than any real knock, so a hard spike alone proves nothing. The difference shows a moment later: a controller that knocked has stopped, and one that swung is still moving. KnockThru counts a spike as a knock only when:

1. It's the biggest spike among the few updates around it.
2. It's strong enough for its kind of knock (see below).
3. A moment later, the controller has nearly stopped: under 0.4 m/s, or 0.55 m/s for a knock on a surface, since a hard knock on a table bounces back a little.
4. Just before, the controller was moving under 1.8 m/s, or 2.2 m/s for a surface knock, since knocks on your leg come in fast.

To see what happens after each spike, KnockThru waits about 50 ms before it decides.

## Three kinds of knock

![Three ways to knock: knock the controllers together, knock one controller on a table, or knock on the headset](../images/knock-kinds.gif)

KnockThru tells the kinds apart by what the other devices did at the same moment:

- If the headset jolted too, it's a **headset** knock.
- If the other controller jolted too, and the two were within 15 cm of each other, it's a **together** knock.
- Anything else is a **surface** knock, whether that's a desk, a table, or your leg.

A together or headset knock has a second device backing it up, so its spike only needs to reach 40 m/s². A surface knock has nothing to confirm it, so it needs 60 m/s². Shaking your head doesn't jolt the headset enough to count.

## Finger taps

A fourth kind, **finger** taps, is a tap on the side of the headset with a finger or your knuckles and no controller at all. It's off by default: list it in `knock_types` in [Settings](settings.md) to turn it on, along with the kinds you keep: `"knock_types": ["together", "surface", "headset", "finger"]`.

A finger tap has no second device to back it up, so KnockThru checks the headset's own motion more strictly. It counts a headset spike as a finger tap only when:

1. The spike is at least 3.3 m/s² (`finger_peak`), and it's the biggest among the few updates around it. A tap is light: in the finger recordings, read every 3 ms as the app does, taps peaked from 3.45 to 22 m/s². A spike is a change in speed divided by the time it took, so the same tap measures lower the slower KnockThru reads. For a tap, KnockThru measures that change over at least 2.4 ms. While a controller moves, KnockThru reads every 1 ms, and without this the same taps measured 68% stronger at the median, so touching the headset could pass as a double tap. Measured over 2.4 ms, they are about 12% stronger, and touching the headset makes no double at either rate.
2. No controller spiked by 20 m/s² (`finger_controller_quiet`) or more, or by the headset knock strength if that's set lower, within 40 ms of it. If one did, it's a controller knock, and the controller rules decide.
3. The tap didn't change how the head was moving. A tap is a short jolt that leaves the head going the way it already was, so KnockThru compares the headset's velocity 40 ms after the spike with where its own trend over the 80 ms before says it should be. That has to stay under 0.1 m/s (`finger_jolt`). What matters is the change, not the speed: tapping while you walk or turn is fine, even though the head is moving at up to 0.55 m/s, because the head keeps its course through the tap. Lifting, reseating, or pushing the headset changes that course. Taps stayed under 0.09 m/s off the trend and touching the headset strays 0.04 to 0.16, and 0.1 is what keeps handling from making a double. 0.12 lets one pair through.
4. The headset also jolted in rotation, by at least 55 rad/s² (`finger_spin`) within 10 ms of the spike (taps: 56 to 353 rad/s²). A finger tap has no second device, so this rotation jolt backs it up.

A spike measured across a gap of more than 8 ms between two headset reads never counts, and the debug view says it wasn't tracked. Tap reads leave gaps under 7 ms in every recording, while KnockThru reads only every 10 or 50 ms when taps aren't being read fast, and a spike across such a gap is a head movement.

Finger taps follow the same rules for sets as headset knocks do, including the 105 ms gap, and one more: the knocks of a set must be of similar strength. The weakest has to reach 0.4 (`finger_even`) of the strongest. Pushing or reseating the headset gives a strong spike and then, as it settles, a weak one that can pass every check above; in the recordings those pairs came out at 0.22 and 0.35, while 122 real doubles and 12 triples never went under 0.45. That's a margin of about 0.05 either way, and the triples all come from one recording, so a triple with a much lighter middle tap may not count. This rule is what lets the spike threshold sit as low as 3.3 m/s² for soft taps. The debug view calls such a set "Uneven knocks".

A set also fails if, within 80 ms (`merge_s`) after one of its knocks, the headset spiked in a way that changed the head's course (rule 3 above). Taking the headset off starts like a tap: in `finger-remove`, the hands gave two even spikes that passed every check, and then lifted the headset. The spikes that changed course came 21 to 23 ms after the second one. After a real tap, the closest such spike came 248 ms later, while walking in `finger-sway`, and the other tap recordings have none. That leaves 57 ms on one side of 80 ms and 168 ms on the other. This rests on one removal that made a double. A removal that lifts more than 80 ms after the grip still counts, and a step or a fast turn within 80 ms of a tap loses that set. The debug view calls such a set "Head changed course".

The thresholds come from one person's taps. They stay off by default until recordings from more people agree with them.

## From knocks to a double or a triple

One knock on its own does nothing. KnockThru gathers knocks into a set, and when the set ends, it acts on 2 or 3 knocks.

- Spikes less than 80 ms apart count as one knock, so a rattle or a bounce doesn't count twice.
- Each knock has to come a little after the last one: 150 ms for surface knocks, because a table bounce can land 120 ms after a real knock, and 105 ms for together and headset knocks, so quick doubles still count.
- The set ends after 350 ms with no knock. Twice turns passthrough on or off, and thrice switches the style, unless you've changed that in [Settings](settings.md). Four or more knocks do nothing, so steady clapping never counts.
- Every knock in a set has to be the same kind, from the same controller. Surface knocks also have to land within 6 cm of each other.
- A set has to start at least 0.8 s after the last one ended.

The last two rules stop clapping from counting. A set that mixes kinds or controllers is thrown out whole, and the next set can't start for 0.8 s.

The same rules as a diagram:

```mermaid
stateDiagram-v2
    accTitle: How knocks group into a set
    accDescr: From Waiting, a knock 0.8 s or more after the last set starts a set, and a knock sooner than that throws the set out. Matching knocks join the set. After 350 ms with no knock, a set of 2 or 3 knocks acts, and anything else does nothing.
    state "Waiting" as Waiting
    state "In a set" as Set
    state "Thrown out" as Out
    state "Act on the double or triple" as Act
    state judge <<choice>>

    [*] --> Waiting
    Waiting --> Set: a knock 0.8 s or more after the last set
    Waiting --> Out: a knock less than 0.8 s after the last set
    Set --> Set: same kind, same controller
    Set --> Out: another kind or controller, or a surface knock more than 6 cm away
    Out --> Out: any knock
    Set --> judge: 350 ms with no knock
    Out --> Waiting: 350 ms with no knock
    judge --> Act: 2 or 3 knocks
    judge --> Waiting: 1, or 4 or more knocks
    Act --> Waiting

```

A set also does nothing if you've turned its kind off, or if none of its knocks came in fast enough. [How calibration works](calibration.md) explains that second check.

The 350 ms wait, plus the 50 ms it takes to judge the last knock, is why passthrough switches about 0.4 s after you stop knocking.

## Changing the thresholds

You can change any number on this page in `~/.config/knockthru/config.json`, under `detector`. For example, this makes surface knocks need a harder spike:

```json
{
  "detector": { "controller_peak": 80 }
}
```

[Settings](settings.md) explains where to find every name. If knocks get missed, try [calibrating](../README.md#calibrate) first, because it picks these numbers from your own knocks.

## Background

Accelerometer chips with built-in tap detection work on the same ideas: a threshold, a short pulse, a quiet time after it, and a window for the second tap. [ST design tip DT0101](https://www.st.com/resource/en/design_tip/dt0101-setting-up-singletap-and-doubletap-recognition-with-sts-mems-accelerometers-stmicroelectronics.pdf) and [NXP AN3919](https://www.nxp.com/docs/en/application-note/AN3919.pdf) describe how they do it.
