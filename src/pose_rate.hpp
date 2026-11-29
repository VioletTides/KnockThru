#pragma once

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
    // A finger tap needs no controller, so with finger taps on, even a still or absent controller reads
    // at `finger_fast`.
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

    // For a loop that polls every 1 ms but must judge only the reads the pose thread would make, as
    // --calibrate, --detect, and the host tests do: whether a poll at `t` is such a read. Polls land a
    // little early or late, so half a fast step of slack keeps the fast rate reading every poll.
    bool due(double t) const { return t >= next_read_ - 0.0005; }
    // Counts the read at `t`, which sets when the next one is due. From `t`, not a fixed schedule like the
    // pose thread's: on 1 ms polls a fixed 3 ms schedule leaves 2 ms gaps, and the finger recordings then
    // give false doubles.
    void read(double t, int controllers, double fastest) {
        next_read_ = t + std::chrono::duration<double>(next(t, controllers, fastest)).count();
    }

private:
    double moved_t_ = -1e9;
    double next_read_ = -1e9;
};

} // namespace knockthru
