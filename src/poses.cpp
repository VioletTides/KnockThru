#include "poses.hpp"

#include <algorithm>
#include <cstdio>

namespace knockthru {

constexpr std::array<const char*, 3> kDeviceNames{"hmd", "left", "right"}; // indexed by Device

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

void write_csv_row(std::ostream& out, double t, Device device, const Vec3& p, const Vec3& v, const Vec3& w) {
    char line[256];
    std::snprintf(line, sizeof line, "%.6f,%s,1,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", t,
        kDeviceNames[static_cast<int>(device)], p[0], p[1], p[2], v[0], v[1], v[2], w[0], w[1], w[2]);
    out << line;
}

} // namespace knockthru
