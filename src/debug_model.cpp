#include "debug_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace knockthru {

std::string number(double value, int decimals) {
    char text[32];
    std::snprintf(text, sizeof text, "%.*f", decimals, value);
    return text;
}

namespace {

std::string title_of(int source) {
    if (source < 0) return "Both controllers";
    if (source == static_cast<int>(Device::Left)) return "Left controller";
    if (source == static_cast<int>(Device::Right)) return "Right controller";
    return "Headset";
}

const char* verdict_word(Verdict verdict) {
    switch (verdict) {
    case Verdict::BelowPeak: return "Too light";
    case Verdict::FastBefore: return "Came in too fast";
    case Verdict::MovingAfter: return "Kept moving";
    case Verdict::Untracked: return "Not tracked";
    case Verdict::NoSpin: return "No rotation jolt";
    case Verdict::MovingHead: return "Head changed course";
    case Verdict::Counted:
    case Verdict::Bounce:
    case Verdict::Rebound: break;
    }
    return "";
}

const char* action_word(KnockAction action) {
    switch (action) {
    case KnockAction::Passthrough: return "Passthrough";
    case KnockAction::Style: return "Style";
    case KnockAction::PerfGraph: return "Performance graph";
    case KnockAction::None: break;
    }
    return "No action";
}

const char* verdict_word(SequenceVerdict verdict) {
    switch (verdict) {
    case SequenceVerdict::Action: return "No action";
    case SequenceVerdict::WrongCount: return "Wrong count";
    case SequenceVerdict::NotQuiet: return "Too soon";
    case SequenceVerdict::MixedKinds: return "Mixed kinds";
    case SequenceVerdict::MixedSources: return "Mixed hands";
    case SequenceVerdict::MixedSpots: return "Moved between knocks";
    case SequenceVerdict::TooSlow: return "Too slow";
    case SequenceVerdict::KindOff: return "Kind is off";
    case SequenceVerdict::Uneven: return "Uneven knocks";
    }
    return "";
}

const char* kind_word(KnockKind kind) {
    switch (kind) {
    case KnockKind::Together: return "Together";
    case KnockKind::Surface: return "Surface";
    case KnockKind::Headset: return "Headset";
    case KnockKind::Finger: return "Finger";
    }
    return "";
}

std::string set_title(const Sequence& sequence) {
    const auto count = static_cast<int>(sequence.knocks.size());
    std::string title = std::string(kind_word(sequence.knocks.back().kind)) + " knock";
    if (count == 2 || count == 3) return title + " " + count_word(count);
    if (count >= 4) return title + ", " + std::to_string(count) + " times";
    return title;
}

std::string spike_detail(const Candidate& c) {
    switch (c.verdict) {
    case Verdict::BelowPeak: {
        const int decimals = c.threshold < 10 ? 1 : 0; // finger thresholds are single digits
        return number(c.knock.peak, decimals) + " m/s² (min " + number(c.threshold, decimals) + ")";
    }
    case Verdict::FastBefore:
        return number(c.speed_30ms_before, 2) + " m/s before (max " + number(c.before_limit, 2) + ")";
    case Verdict::MovingAfter:
        return number(c.speed_30ms_after, 2) + " m/s after (max " + number(c.after_limit, 2) + ")";
    case Verdict::NoSpin: return number(c.knock.spin, 0) + " rad/s² rotation";
    case Verdict::MovingHead:
        return number(c.jolt, 2) + " m/s off course (max " + number(c.jolt_limit, 2) + ")";
    case Verdict::Untracked:
    case Verdict::Counted:
    case Verdict::Bounce:
    case Verdict::Rebound: break;
    }
    return "";
}

} // namespace

void DebugModel::push(const PoseSample& sample) {
    const auto d = static_cast<std::size_t>(sample.device);
    // A time or velocity that is not a number would put a sample in no bucket.
    if (!std::isfinite(sample.t) || !std::isfinite(norm(sample.velocity))) return;
    // SteamVR repeats the last pose between controller updates, as the detector also assumes.
    if (last_t_[d] >= 0 && (sample.velocity == last_velocity_[d] || sample.t <= last_t_[d])) return;
    float accel = 0;
    if (last_t_[d] >= 0)
        accel = static_cast<float>(acceleration(last_velocity_[d], sample.velocity, sample.t - last_t_[d]));
    last_t_[d] = sample.t;
    last_velocity_[d] = sample.velocity;
    ring_.push_back({sample.device, sample.t, accel});
    // Devices push in time order, but one may lag another by a tick.
    while (!ring_.empty() && ring_.front().t < last_t_[d] - kKeepSeconds) ring_.pop_front();
}

void DebugModel::add_feed(FeedEntry entry) {
    feed_.push_back(std::move(entry));
    if (feed_.size() > kFeedSize) feed_.pop_front();
}

bool DebugModel::add_candidate(const Candidate& c) {
    const bool near_miss = c.verdict == Verdict::FastBefore || c.verdict == Verdict::MovingAfter
        || c.verdict == Verdict::MovingHead || c.verdict == Verdict::Untracked
        || (c.verdict == Verdict::BelowPeak && c.knock.peak >= 0.75 * c.threshold);
    if (!near_miss) return false;
    add_feed({c.knock.t, title_of(c.knock.source), verdict_word(c.verdict), spike_detail(c), false});
    return true;
}

void DebugModel::add_set(const Sequence& s, SetOutcome outcome, KnockAction action) {
    if (s.knocks.empty()) return;
    FeedEntry entry{s.knocks.back().t, set_title(s), verdict_word(s.verdict), "", false};
    if (s.verdict == SequenceVerdict::Action) {
        switch (outcome) {
        case SetOutcome::Ran:
            entry.verdict = action_word(action);
            entry.good = true;
            break;
        case SetOutcome::Failed: entry.verdict = "Failed"; break;
        case SetOutcome::Paused: entry.verdict = "Paused"; break;
        case SetOutcome::Blocked: entry.verdict = "Off in this game"; break;
        case SetOutcome::NoAction: break;
        }
    } else if (s.verdict == SequenceVerdict::TooSlow) {
        entry.detail =
            number(s.fastest_approach, 2) + " m/s approach (min " + number(s.needed_approach, 2) + ")";
    } else if (s.verdict == SequenceVerdict::Uneven) {
        double strongest = 0, weakest = 1e9;
        for (const auto& knock : s.knocks) {
            strongest = std::max(strongest, knock.peak);
            weakest = std::min(weakest, knock.peak);
        }
        entry.detail =
            "weakest knock " + number(std::floor(100 * weakest / strongest), 0) + "% of the strongest";
    }
    add_feed(std::move(entry));
}

std::vector<float> DebugModel::accel(Device device, double now, double seconds) const {
    const auto count = static_cast<long>(std::lround(seconds / kBucketSeconds));
    std::vector<float> out(static_cast<std::size_t>(std::max(count, 0L)), 0.0f);
    // Buckets sit on a fixed time grid, so a spike keeps its bucket as the graph scrolls. The bucket that
    // `now` falls in is still filling, and drawn it would drop to the floor at the graph's right edge.
    const long last = static_cast<long>(std::floor(now / kBucketSeconds)) - 1;
    const long first = last - count + 1;
    for (auto it = ring_.rbegin(); it != ring_.rend() && it->t >= first * kBucketSeconds; ++it) {
        if (it->device != device) continue;
        const long bucket = static_cast<long>(std::floor(it->t / kBucketSeconds));
        if (bucket > last) continue;
        // floor() can put a sample at exactly `first * kBucketSeconds` one bucket early.
        if (bucket < first) break;
        auto& slot = out[static_cast<std::size_t>(bucket - first)];
        slot = std::max(slot, it->accel);
    }
    return out;
}

double DebugModel::pose_rate(Device device, double now) const {
    int count = 0;
    for (auto it = ring_.rbegin(); it != ring_.rend() && it->t > now - 1; ++it)
        if (it->device == device && it->t <= now) ++count;
    return count;
}

} // namespace knockthru
