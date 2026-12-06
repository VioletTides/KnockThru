#pragma once

#include <algorithm>
#include <chrono>

namespace knockthru {

// Picks the wait before the next pose read from what the last read returned.
// Every controller knock needs a controller spike, so with no controller tracked,
// such as in standby or with the controllers off, a slow read is enough. A
// controller knock also needs the controller to move first, so while both controllers
// stay still, a medium read is enough. The first read that sees a controller
// move switches to the fast rate, and the fast rate holds for `hold_s` after
// the last movement, which covers the rest of a knock sequence. A finger tap needs
// no controller, so with finger taps on, `finger_fast` replaces the slow and medium reads.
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

    // For a loop that polls every 1 ms but must judge only the reads the pose thread would make, as the host
    // tests do: whether a poll at `t` is such a read. Polls land a little early or late, so half a fast step
    // of slack keeps the fast rate reading every poll.
    bool due(double t) const { return t >= next_read_ - 0.0005; }
    // Counts the read at `t`, which sets when the next one is due, as `after` times it.
    void read(double t, int controllers, double fastest) {
        next_read_ = t + std::chrono::duration<double>(next(t, controllers, fastest)).count();
    }

    // When the read after one made at `now`, which was due at `due`, is due. A finger read counts from `now`:
    // on a fixed schedule a late wake leaves a 4 ms gap and then a 2 ms one, and the finger recordings lose
    // taps (finger-soft3 gave 14 doubles, not 17), though no false doubles. The rest keep Clock::tick's
    // schedule.
    template <class Time> Time after(Time due, Time now, std::chrono::milliseconds step) const {
        return step == finger_fast ? Time(now + step) : std::max(Time(due + step), now);
    }

private:
    double moved_t_ = -1e9;
    double next_read_ = -1e9;
};

// Whether the headset has been idle long enough to stop finger reads. A worn Frame once reported idle for
// about 1 s, so it takes 5 s of idle. Any in-use answer counts at once.
struct HeadsetIdle {
    double used_t = -1e9; // last answer that found the headset in use; idle at launch counts at once
    bool update(double t, bool idle_level) {
        if (!idle_level) used_t = t;
        return idle_level && t - used_t >= 5;
    }
};

} // namespace knockthru
