#pragma once

#include "knock_detector.hpp"

#include <ostream>
#include <string>
#include <vector>

namespace knockthru {

// The tests/data CSV format of headset and controller poses, which knock recordings also use.
constexpr const char* kCsvHeader = "t_s,device,valid,px,py,pz,vx,vy,vz,wx,wy,wz\n";

void write_csv_row(std::ostream& out, double t, Device device, const Vec3& p, const Vec3& v, const Vec3& w);

// The tracked poses in a gzipped recording, oldest first. Throws if gzip cannot start.
std::vector<PoseSample> read_recording_file(const std::string& path);

} // namespace knockthru
