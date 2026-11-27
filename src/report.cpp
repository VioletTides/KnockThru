#include "report.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>

namespace knockthru {

namespace {

// Percent-encodes everything except letters, digits, and -._~.
std::string url_encode(const std::string& text) {
    std::string out;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (std::isalnum(byte) || c == '-' || c == '.' || c == '_' || c == '~') {
            out += c;
        } else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", byte);
            out += hex;
        }
    }
    return out;
}

} // namespace

void write_csv_row(
    std::ostream& out, double t, Device device, const Vec3& p, const Vec3& v, const Vec3& angular) {
    constexpr std::array<const char*, 3> device_names{"hmd", "left", "right"}; // indexed by Device
    char line[256];
    std::snprintf(line, sizeof line, "%.6f,%s,1,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f\n", t,
        device_names[static_cast<int>(device)], p[0], p[1], p[2], v[0], v[1], v[2], angular[0], angular[1],
        angular[2]);
    out << line;
}

std::string issue_url(const IssueFields& fields) {
    const auto field = [](const char* id, const std::string& value) {
        // Cuts on a character boundary, so UTF-8 stays valid.
        std::size_t end = std::min<std::size_t>(value.size(), 100);
        while (end < value.size() && end > 0 && (static_cast<unsigned char>(value[end]) & 0xC0) == 0x80)
            --end;
        return std::string("&") + id + "=" + url_encode(value.substr(0, end));
    };
    return "https://github.com/VioletTides/KnockThru/issues/new?template=bug.yml"
        + field("version", fields.version) + field("steamvr", fields.steamvr)
        + field("passthrough", fields.passthrough)
        + (fields.error.empty() ? "" : field("last-error", fields.error));
}

std::string fit_report(const std::string& report) {
    constexpr std::size_t limit = 60000;
    if (report.size() <= limit) return report;
    const std::size_t head = limit / 8;
    const std::string mark =
        "\n[... " + std::to_string(report.size() - limit) + " characters of older log lines cut ...]\n";
    // Both cuts land on line breaks, so no log line is split.
    std::size_t head_end = report.rfind('\n', head);
    if (head_end == std::string::npos) head_end = head;
    std::size_t tail_start = report.find('\n', report.size() - (limit - head_end - mark.size()));
    if (tail_start == std::string::npos) tail_start = report.size() - (limit - head_end - mark.size());
    return report.substr(0, head_end) + mark + report.substr(tail_start + 1);
}

} // namespace knockthru
