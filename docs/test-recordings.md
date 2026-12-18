# The test recordings

`tests/data/` holds 23 recordings of real motion from a Steam Frame: every headset and controller pose SteamVR reported, about once a millisecond. The tests replay all of them whenever the code changes, so a change that misses real knocks, or hears knocks that aren't there, fails the build.

## What's in each recording

| Recording | Length | What happens |
| --- | --- | --- |
| `together` | 45 s | About 20 doubles, knocking the controllers together |
| `surface` | 45 s | About 20 doubles, knocking one controller on a table |
| `headset` | 45 s | About 20 doubles, knocking a controller on the headset |
| `fast` | 30 s | Quick together doubles, as little as 89 ms between knocks |
| `leg` | 70 s | Doubles and triples knocked on a leg with each hand |
| `leg-doubles` | 106 s | About 40 doubles on a leg, mostly with the right hand |
| `play` | 45 s | Normal play |
| `noise` | 45 s | Clapping and waving, trying to fool the detector |
| `straps` | 21 s | Fitting the controller straps, which bumps them together 19 times |
| `mixed` | 60 s | 4 doubles of each kind, then 4 triples of each kind, 24 sets in all |
| `finger` | 45 s | 21 doubles of finger knocks, a finger or knuckles on the side of the headset, controllers on the table |
| `finger-soft` | 45 s | About 23 doubles of the softest finger knocks that should still count |
| `finger-soft2` | 45 s | About 20 soft doubles, recorded after the thresholds were set, half on each side |
| `finger-soft3` | 45 s | About 20 soft doubles on another day, the lightest finger knocks of all, from 3.45 m/s² |
| `finger-mixed` | 60 s | 12 doubles and 12 triples of finger knocks, alternating |
| `finger-sway` | 60 s | Walking and turning while knocking, about 30 doubles, right side of the headset then left |
| `finger-noise` | 60 s | No knocks: looking around fast, nodding, shaking the head, leaning, turning, standing up and sitting down, talking |
| `finger-handling` | 60 s | No knocks: adjusting the strap and head pad, touching and pushing the headset, lifting and reseating it |
| `finger-handling2` | 60 s | No knocks: strap, head pad, pushing the front, reseating it once, resting a hand on it |
| `finger-idle` | 60 s | No knocks: worn, sitting still, looking straight ahead |
| `finger-remove` | 60 s | No knocks: taking the headset off and putting it back on about 6 times, two hands, one hand, by the strap, set down and picked up |
| `finger-desk` | 7 s | No knocks: taking the headset off and setting it down on a desk, which once made a finger double |
| `finger-desk2` | 6 s | No knocks: taking the headset off on another take, which also once made a finger double |

## What the tests check

Each test sets a minimum, a little under what the detector finds now:

| Recording | The test needs |
| --- | --- |
| `together`, `surface`, `headset` | At least 18, 16, and 15 doubles of that kind |
| `fast` | At least 12 together doubles, and nothing else |
| `leg`, `leg-doubles` | At least 14 and 23 surface actions, and nothing else |
| `play`, `noise`, `straps` | No actions at all |
| `mixed` | At least 20 of the 24 sets right, and none wrong |
| `finger` | With finger knocks on, at least 19 finger doubles, and nothing else. With them off, no actions |
| `finger-soft`, `finger-soft2`, `finger-soft3` | With finger knocks on, at least 20, 17, and 17 finger doubles, and nothing else |
| `finger-mixed` | With finger knocks on, every set found in order, doubles and triples alternating, at least 20 sets |
| `finger-sway` | With finger knocks on, at least 27 finger doubles, and nothing else |
| `finger-noise`, `finger-handling`, `finger-handling2`, `finger-idle`, `finger-remove`, `finger-desk`, `finger-desk2` | With finger knocks on, no actions |

The first three allow a few doubles of the wrong kind, since those still switch passthrough. The same tests also run calibration on the recordings.

## The finger recordings

The finger recordings were made on the Frame with the controllers on a table. The tests read them every 3 ms, as the app does with finger knocks on. They also read them at every 1 ms poll, because the pose thread reads every 1 ms for 0.5 s after a controller moves, and a finger knock must judge the same at both. A third replay follows the pose thread's schedule with every 7th wake 1 ms late. `finger` must also give its doubles with the controller rows taken out, as with the controllers off.

With finger knocks on, `play`, `noise`, and `straps` must give no actions. `together`, `surface`, `headset`, `fast`, `leg`, and `leg-doubles` must keep their bars with no finger actions, and `mixed` must give no wrong ones.

## Running the tests

On any Linux machine with CMake and a C++17 compiler:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

To try a different threshold against every recording without changing any code, set it through `KNOCKTHRU_TEST_SET`. The finger knock names are `finger_peak`, `finger_spin`, `finger_jolt`, and `finger_even`, and `finger=1` turns finger knocks on for every replay. Add `KNOCKTHRU_TEST_VERBOSE=1` to print every knock and action:

```sh
KNOCKTHRU_TEST_SET="confirmed_peak=30" build/bin/detector_test
```

## Replaying a bug report

When knocks go wrong, the bug report has a **Record knocks** button. It records 20 s of motion while the person knocks the way that fails, and adds it to `knockthru-report.zip` as `knockthru-knocks.csv.gz`. Unzip the report and replay it:

```sh
build/bin/detector_test knockthru-knocks.csv.gz
```

The report also has the person's `calibration.json`. To replay with their thresholds, pass them through `KNOCKTHRU_TEST_SET`. Surface knocks use `controller_peak` and `min_approach_surface`, together knocks use `confirmed_peak` and `min_approach_together`, and headset knocks use `headset_knock_peak` and `min_approach_headset`. Finger knocks use `finger_peak` from the `finger` entry. Take the other `finger_*` numbers from their `config.json`, and add `finger=1` if its `knock_types` lists `finger`.

## Making a new recording

On the Frame, in Konsole or over SSH:

```sh
<install folder>/knockthru --detect --save my-knocks.csv --seconds 45
gzip my-knocks.csv
```

`--detect` prints each knock it hears without acting on it, and `--save` writes the motion to the file. Each row is one device at one moment: the time in seconds, the device (`hmd`, `left`, or `right`), whether the pose was valid, then position, velocity, and angular velocity, each as x, y, and z.
