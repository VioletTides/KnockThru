#pragma once

#include <algorithm>
#include <chrono>

namespace knockthru {

// Picks the wait before the next pose read from what the last read returned.
// A controller knock needs a controller spike, so with no controller tracked,
// such as in standby or with the controllers off, a slow read is enough. It
// also needs the controller to move first, so while both controllers
// stay still, a medium read is enough. The first read that sees a controller
// move switches to the fast rate, and the fast rate holds for `hold_s` after
// the last movement, which covers the rest of a knock sequence. A finger knock
// needs no controller, so with finger knocks on, `finger_fast` replaces the
// slow and medium reads.
// The host tests replay the recordings through it, as the pose thread reads.
class PoseRate {
public:
    std::chrono::milliseconds fast{1};
    std::chrono::milliseconds still{10};
    std::chrono::milliseconds idle{50};
    double moving_speed = 0.1; // m/s, a controller faster than this is moving
    double hold_s = 0.5;
    bool finger = false;
    std::chrono::milliseconds finger_fast{3};

    // `controllers` is how many controllers returned a valid pose, and
    // `fastest` is the speed of the fastest one, in m/s.
    std::chrono::milliseconds next(double t, int controllers, double fastest) {
        if (!controllers) return finger ? finger_fast : idle;
        if (fastest > moving_speed) moved_t_ = t;
        if (t - moved_t_ < hold_s) return fast;
        return finger ? finger_fast : still;
    }

    // Returns when the next read is due, `step` after a read that was due at `due` and ran at `now`. A finger
    // read counts from `now`. On a fixed schedule a late wake leaves a 4 ms gap and then a 2 ms one, and the
    // finger recordings lose knocks (finger-soft3 gives 14 doubles, not 17). The rest keep Clock::tick's
    // fixed schedule.
    template <class Time> Time after(Time due, Time now, std::chrono::milliseconds step) const {
        return step == finger_fast ? Time(now + step) : std::max(Time(due + step), now);
    }

private:
    double moved_t_ = -1e9;
};

} // namespace knockthru
