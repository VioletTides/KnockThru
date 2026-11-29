#pragma once

#include "knock_detector.hpp"
#include "pose_rate.hpp"

#include <openvr.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include <time.h>

namespace knockthru {

Vec3 position_of(const vr::TrackedDevicePose_t& pose);
Vec3 velocity_of(const vr::TrackedDevicePose_t& pose);

Vec3 angular_of(const vr::TrackedDevicePose_t& pose);

// Reads headset and controller poses once per call. SteamVR poses are only
// valid in the standing universe on the Frame.
class PoseSampler {
public:
    using Callback = std::function<void(Device, const vr::TrackedDevicePose_t&)>;

    void sample(const Callback& callback) { sample(callback, std::chrono::steady_clock::now()); }
    // `now` is a clock read the caller already made.
    void sample(const Callback& callback, std::chrono::steady_clock::time_point now) {
        if (now >= next_refresh_) {
            auto* system = vr::VRSystem();
            indices_[0] = vr::k_unTrackedDeviceIndex_Hmd;
            indices_[1] = system->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_LeftHand);
            indices_[2] = system->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_RightHand);
            next_refresh_ = now + std::chrono::seconds(1);
        }
        // Fetches only up to the highest device index in use, not all 64.
        std::uint32_t count = 0;
        for (const auto index : indices_)
            if (index < vr::k_unMaxTrackedDeviceCount) count = std::max(count, index + 1);
        vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(
            vr::TrackingUniverseStanding, 0, poses_.data(), count);
        for (std::size_t i = 0; i < 3; ++i) {
            if (indices_[i] >= vr::k_unMaxTrackedDeviceCount) continue;
            const auto& pose = poses_[indices_[i]];
            if (pose.bPoseIsValid) callback(static_cast<Device>(i), pose);
        }
    }

private:
    std::array<vr::TrackedDeviceIndex_t, 3> indices_{};
    std::array<vr::TrackedDevicePose_t, vr::k_unMaxTrackedDeviceCount> poses_{};
    std::chrono::steady_clock::time_point next_refresh_{};
};

class Clock {
public:
    using Time = std::chrono::steady_clock::time_point;

    double now() const { return seconds_at(std::chrono::steady_clock::now()); }
    double seconds_at(Time time) const { return std::chrono::duration<double>(time - start_).count(); }
    // Sleeps until the next tick, `step` after the last one. After an overrun the
    // next tick is `now`, so missed ticks never run back to back.
    void tick(std::chrono::milliseconds step = std::chrono::milliseconds(1)) {
        tick(step, std::chrono::steady_clock::now());
    }
    // `now` is a clock read the caller already made this pass. The sleep takes
    // an absolute time, so it reads the clock no more.
    void tick(std::chrono::milliseconds step, Time now) {
        next_ = std::max(next_ + step, now);
        const auto ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(next_.time_since_epoch()).count();
        const timespec until{static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
        // steady_clock is CLOCK_MONOTONIC on Linux.
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr) == EINTR) {}
    }

private:
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point next_ = start_;
};

// Samples poses every millisecond on its own thread, or slower at the rates PoseRate picks while the
// controllers are still or off, unless finger taps read fast. While asleep, with the headset off, it
// reads nothing. Knock strength is the velocity change between samples over the time between them, so a
// main loop busy drawing the panel would stretch those gaps and garble the strength.
class PoseThread {
public:
    explicit PoseThread(const Clock& clock) : thread_([this, &clock] { loop(clock); }) {}
    ~PoseThread() {
        stop_ = true;
        thread_.join();
    }
    PoseThread(const PoseThread&) = delete;

    // Fills `samples` with the samples since the last call, oldest first. The two
    // buffers trade places, so both keep their capacity and neither allocates again.
    void take(std::vector<PoseSample>& samples) {
        samples.clear();
        std::lock_guard<std::mutex> lock(mutex_);
        samples.swap(samples_);
    }

    // Finger taps need the headset read every 3 ms even with the controllers still or off. The app turns
    // this off while the headset is idle, KnockThru is paused, or the game is blocked, unless calibration, a
    // report recording or the tour needs it.
    void set_finger(bool on) { finger_ = on; }
    // While the headset is off, nothing reads poses: the thread only wakes every 100 ms to see whether it
    // is back.
    void set_asleep(bool on) { asleep_ = on; }

private:
    void loop(const Clock& clock) {
        PoseSampler sampler;
        PoseRate rate;
        Clock ticker;
        while (!stop_) {
            const auto now = std::chrono::steady_clock::now();
            if (asleep_) {
                ticker.tick(std::chrono::milliseconds(100), now);
                continue;
            }
            const double t = clock.seconds_at(now);
            std::array<PoseSample, 3> read;
            std::size_t count = 0;
            sampler.sample(
                [&](Device device, const vr::TrackedDevicePose_t& pose) {
                    read[count++] = {device, t, position_of(pose), velocity_of(pose), angular_of(pose)};
                },
                now);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                samples_.insert(samples_.end(), read.begin(), read.begin() + count);
            }
            int controllers = 0;
            double fastest = 0;
            for (std::size_t i = 0; i < count; ++i) {
                if (read[i].device == Device::Hmd) continue;
                ++controllers;
                fastest = std::max(fastest, norm(read[i].velocity));
            }
            rate.finger = finger_;
            ticker.tick(rate.next(t, controllers, fastest), now);
        }
    }

    std::mutex mutex_;
    std::vector<PoseSample> samples_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> finger_{false};
    std::atomic<bool> asleep_{false};
    std::thread thread_; // last, so it starts after the members it uses
};

} // namespace knockthru
