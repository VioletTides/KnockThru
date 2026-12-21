#include "pose_csv.hpp"

#include <array>
#include <cstdio>
#include <sstream>
#include <stdexcept>

namespace knockthru {

namespace {

constexpr std::array<const char*, 3> kDeviceNames{"hmd", "left", "right"}; // indexed by Device

} // namespace

void write_csv_row(std::ostream& out, double t, Device device, const Vec3& p, const Vec3& v, const Vec3& w) {
    char line[256];
    std::snprintf(line, sizeof line, "%.6f,%s,1,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", t,
        kDeviceNames[static_cast<int>(device)], p[0], p[1], p[2], v[0], v[1], v[2], w[0], w[1], w[2]);
    out << line;
}

std::vector<PoseSample> read_recording_file(const std::string& path) {
    FILE* pipe = ::popen(("gzip -dc '" + path + "'").c_str(), "r");
    if (!pipe) throw std::runtime_error("cannot read " + path);
    std::vector<PoseSample> samples;
    char buffer[512];
    while (std::fgets(buffer, sizeof buffer, pipe)) {
        std::stringstream row(buffer);
        std::vector<std::string> f;
        for (std::string field; std::getline(row, field, ',');) f.push_back(field);
        if (f.size() < 12 || f[2] != "1") continue; // the header, or an untracked pose
        const Device device = f[1] == "hmd" ? Device::Hmd : f[1] == "left" ? Device::Left : Device::Right;
        samples.push_back({device, std::stod(f[0]), {std::stod(f[3]), std::stod(f[4]), std::stod(f[5])},
            {std::stod(f[6]), std::stod(f[7]), std::stod(f[8])},
            {std::stod(f[9]), std::stod(f[10]), std::stod(f[11])}});
    }
    ::pclose(pipe);
    return samples;
}

} // namespace knockthru
