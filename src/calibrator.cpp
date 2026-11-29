#include "calibrator.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace knockthru {

Calibrator::Calibrator(KnockKind kind, const DetectorConfig& base, double start)
    : kind_(kind), config_(base), start_(start) {
    config_.controller_peak = std::min(config_.controller_peak, 30.0);
    config_.confirmed_peak = std::min(config_.confirmed_peak, 12.0);
    config_.headset_knock_peak = std::min(config_.headset_knock_peak, 12.0);
    config_.partner_peak = std::min(config_.partner_peak, 8.0);
    config_.finger_peak = std::min(config_.finger_peak, 2.5);
    config_.finger_spin = std::min(config_.finger_spin, 40.0);
    config_.enabled.fill(true);
}

void Calibrator::hear(const Knock& knock) {
    if (!burst_.empty() && knock.t - burst_.back().t > kBurstGap) finish_burst();
    if (burst_.empty()) burst_quiet_ = knock.t - last_heard_ >= kQuietBefore;
    burst_.push_back(knock);
}

std::optional<Calibrator::Result> Calibrator::next(double now) {
    if (!burst_.empty() && now - burst_.back().t > kBurstGap) finish_burst();
    if (results_.empty()) return std::nullopt;
    const auto result = results_.front();
    results_.erase(results_.begin());
    return result;
}

void Calibrator::finish_burst() {
    const bool finger = kind_ == KnockKind::Finger;
    // Finger taps have no approach, so the biggest spike is the knock.
    const auto best = *std::max_element(burst_.begin(), burst_.end(), [&](const Knock& a, const Knock& b) {
        return finger ? a.peak < b.peak : a.approach_speed < b.approach_speed;
    });
    // A surface swing or a finger tap must start from a still head.
    const bool still =
        (best.kind != KnockKind::Surface && !finger) || burst_.front().speed_before < kStillSpeed;
    const bool deliberate = burst_quiet_ && still && (finger || best.approach_speed >= kMinApproach);
    // The same clock as the pacing ring: from the start, then from the last counted knock.
    const double first = burst_.front().t;
    const bool ring = first < start_ + get_ready(kind_);
    const bool early = ring || first - last_counted_ < kPace;
    last_heard_ = burst_.back().t;
    burst_.clear();
    const auto judge = [&] {
        // Setting the controllers down for a finger tap calibration is no mistake, so the ring stays quiet.
        if (ring && finger) return Heard::Ignored;
        if (early) return Heard::TooSoon;
        if (best.kind != kind_) return Heard::OtherKind;
        // A finger tap under the spin floor could never trigger, because calibration never sets less.
        if (best.peak < floor(kind_) || (finger && best.spin < kSpinFloor)) return Heard::TooLight;
        return Heard::Counted;
    };
    const Heard heard = deliberate && !done() ? judge() : Heard::Ignored;
    if (heard == Heard::Counted) {
        last_counted_ = best.t;
        peaks_.push_back(best.peak);
        (finger ? spins_ : speeds_).push_back(finger ? best.spin : best.approach_speed);
    }
    ++heard_[static_cast<int>(heard)];
    results_.push_back({heard, best});
}

double Calibrator::seconds_left(double now) const { return std::max(0.0, kSeconds - (now - start_)); }

double Calibrator::floor(KnockKind kind) {
    switch (kind) {
    case KnockKind::Surface: return 50;
    case KnockKind::Together: return 30;
    case KnockKind::Headset: break;
    case KnockKind::Finger:
        return 3.3; // the default. Lower lets touching the headset through (finger-handling)
    }
    return 20;
}

double Calibrator::peak_threshold(KnockKind kind, const std::vector<double>& peaks) {
    if (peaks.empty()) throw std::logic_error("No knocks recorded");
    return std::clamp(0.6 * *std::min_element(peaks.begin(), peaks.end()), floor(kind), 150.0);
}

double Calibrator::approach_threshold(const std::vector<double>& speeds) {
    if (speeds.empty()) throw std::logic_error("No knocks recorded");
    auto sorted = speeds;
    std::sort(sorted.begin(), sorted.end());
    // The second slowest, so one odd knock does not set the threshold alone.
    return 0.55 * sorted[std::min<std::size_t>(1, sorted.size() - 1)];
}

double Calibrator::spin_threshold(const std::vector<double>& spins) {
    if (spins.empty()) throw std::logic_error("No knocks recorded");
    return std::max(0.6 * *std::min_element(spins.begin(), spins.end()), kSpinFloor);
}

KindCalibration Calibrator::result() const {
    KindCalibration out;
    out.peak = peak_threshold(kind_, peaks_);
    out.peaks = peaks_;
    if (kind_ == KnockKind::Finger) {
        out.spin = spin_threshold(spins_);
        out.spins = spins_;
    } else {
        out.approach = approach_threshold(speeds_);
        out.speeds = speeds_;
    }
    return out;
}

DetectorConfig Calibrator::trial_config(const DetectorConfig& base) const {
    DetectorConfig config = base;
    Calibration only;
    only[kind_] = result();
    apply_calibration(only, config);
    config.enabled.fill(true);
    return config;
}

KindCalibration Calibrator::save() const {
    auto calibration = load_calibration();
    calibration[kind_] = result();
    save_calibration(calibration);
    return *calibration[kind_];
}

std::string thresholds_text(const KindCalibration& calibration) {
    char line[128];
    if (calibration.spin > 0)
        std::snprintf( // finger spikes are single digits, so 3.3 would read 3
            line, sizeof line, "spike %.1f m/s^2, rotation %.0f rad/s^2", calibration.peak, calibration.spin);
    else
        std::snprintf(
            line, sizeof line, "spike %.0f m/s^2, approach %.2f m/s", calibration.peak, calibration.approach);
    return line;
}

} // namespace knockthru
