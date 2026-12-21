#include "poses.hpp"

#include <algorithm>

namespace knockthru {

Vec3 position_of(const vr::TrackedDevicePose_t& pose) {
    const auto& m = pose.mDeviceToAbsoluteTracking.m;
    return {m[0][3], m[1][3], m[2][3]};
}

Vec3 velocity_of(const vr::TrackedDevicePose_t& pose) {
    const float* v = pose.vVelocity.v;
    return {v[0], v[1], v[2]};
}

Vec3 angular_of(const vr::TrackedDevicePose_t& pose) {
    const float* w = pose.vAngularVelocity.v;
    return {w[0], w[1], w[2]};
}

} // namespace knockthru
