#include "knock_detector.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace knockthru {

double norm(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

double acceleration(const Vec3& from, const Vec3& to, double seconds) {
    return norm({to[0] - from[0], to[1] - from[1], to[2] - from[2]}) / seconds;
}

namespace {

double distance(const Vec3& a, const Vec3& b) { return norm({a[0] - b[0], a[1] - b[1], a[2] - b[2]}); }
int index(Device device) { return static_cast<int>(device); }
int index(KnockKind kind) { return static_cast<int>(kind); }

} // namespace

const char* to_string(KnockKind kind, bool finger) {
    switch (kind) {
    case KnockKind::Together: return "together";
    case KnockKind::Surface: return "surface";
    case KnockKind::Headset: return finger ? "headset (finger)" : "headset";
    }
    return "unknown";
}

std::optional<KnockKind> parse_knock_kind(const std::string& name) {
    if (name == "together") return KnockKind::Together;
    if (name == "surface") return KnockKind::Surface;
    if (name == "headset") return KnockKind::Headset;
    return std::nullopt;
}

const char* to_string(Verdict verdict) {
    switch (verdict) {
    case Verdict::Counted: return "counted";
    case Verdict::BelowPeak: return "below peak";
    case Verdict::FastBefore: return "too fast before";
    case Verdict::MovingAfter: return "still moving after";
    case Verdict::Untracked: return "untracked";
    case Verdict::Bounce: return "bounce";
    case Verdict::Rebound: return "rebound";
    case Verdict::NoSpin: return "no rotation jolt";
    case Verdict::MovingHead: return "head changed course";
    }
    return "unknown";
}

const char* to_string(SequenceVerdict verdict) {
    switch (verdict) {
    case SequenceVerdict::Action: return "action";
    case SequenceVerdict::WrongCount: return "wrong count";
    case SequenceVerdict::NotQuiet: return "not quiet before";
    case SequenceVerdict::MixedKinds: return "mixed kinds";
    case SequenceVerdict::MixedSources: return "mixed sources";
    case SequenceVerdict::MixedSpots: return "mixed spots";
    case SequenceVerdict::HeadMoved: return "head moved";
    case SequenceVerdict::Uneven: return "uneven knocks";
    case SequenceVerdict::TooSlow: return "approach too slow";
    case SequenceVerdict::KindOff: return "kind off";
    }
    return "unknown";
}

KnockDetector::KnockDetector(DetectorConfig config) : config_(config) {}

void KnockDetector::push(
    Device device, double t, const Vec3& position, const Vec3& velocity, const Vec3& angular) {
    auto& history = history_[index(device)];
    // SteamVR repeats the last pose between controller updates. Only a changed
    // velocity is a new measurement.
    if (!history.empty() && (history.back().velocity == velocity || t <= history.back().t)) return;
    double accel = 0, finger_accel = 0, spin = 0;
    if (!history.empty()) {
        const auto& last = history.back();
        accel = acceleration(last.velocity, velocity, t - last.t);
    }
    if (device == Device::Hmd)
        for (auto it = history.rbegin(); it != history.rend(); ++it)
            if (t - it->t >= kFingerSpan) {
                finger_accel = acceleration(it->velocity, velocity, t - it->t);
                spin = acceleration(it->angular, angular, t - it->t);
                break;
            }
    history.push_back({t, position, velocity, angular, accel, finger_accel, spin});
    while (!history.empty() && history.front().t < t - kKeep) history.pop_front();
}

// History is sorted by time, so each lookup starts with a binary search.
KnockDetector::History::const_iterator KnockDetector::first_from(const History& history, double t) {
    return std::lower_bound(
        history.begin(), history.end(), t, [](const Sample& s, double t) { return s.t < t; });
}

const KnockDetector::Sample* KnockDetector::nearest(const History& history, double t) {
    if (history.empty()) return nullptr;
    const auto after = first_from(history, t);
    if (after == history.begin()) return &*after;
    const auto before = std::prev(after);
    // The earlier sample wins a tie.
    if (after == history.end() || std::abs(before->t - t) <= std::abs(after->t - t)) return &*before;
    return &*after;
}

double KnockDetector::mean_speed(const History& history, double from, double to) {
    double sum = 0;
    int count = 0;
    for (auto it = first_from(history, from); it != history.end() && it->t <= to; ++it) {
        sum += norm(it->velocity);
        ++count;
    }
    return count ? sum / count : 0;
}

double KnockDetector::max_speed(const History& history, double from, double to) {
    double fastest = 0;
    for (auto it = first_from(history, from); it != history.end() && it->t <= to; ++it)
        fastest = std::max(fastest, norm(it->velocity));
    return fastest;
}

double KnockDetector::peak_in(const History& history, double from, double to, double Sample::* field) {
    double peak = 0;
    for (auto it = first_from(history, from); it != history.end() && it->t <= to; ++it)
        peak = std::max(peak, (*it).*field);
    return peak;
}

// m/s, how far the head's velocity 40 ms after `t` is from where its course over the 80 ms before says it
// should be. A knock leaves the head on its course, whether or not it was moving. Nothing if dropped poses
// leave too few samples around `t` to trust.
std::optional<double> KnockDetector::course_change(const History& history, double t) {
    constexpr double kStep = 0.04;
    const auto* far = nearest(history, t - 3 * kStep);
    const auto* near = nearest(history, t - kStep);
    const auto* after = nearest(history, t + kStep);
    if (!far || !near || !after || far->t >= near->t || near->t >= after->t || t - far->t > 0.25
        || after->t - t > 0.1)
        return std::nullopt;
    Vec3 off;
    for (std::size_t axis = 0; axis < 3; ++axis)
        off[axis] = after->velocity[axis] - near->velocity[axis]
            - (near->velocity[axis] - far->velocity[axis]) * (after->t - near->t) / (near->t - far->t);
    return norm(off);
}

// Decides whether the controller sample at `i` is a knock: a local peak above
// the threshold, after which the controller nearly stops. Returns nothing for
// a sample that is not a local peak or is under half the lowest threshold.
std::optional<Candidate> KnockDetector::judge(Device device, std::size_t i) const {
    const auto& history = history_[index(device)];
    const auto& sample = history[i];
    const double lowest =
        std::min({config_.controller_peak, config_.confirmed_peak, config_.headset_knock_peak});
    if (sample.accel < (explain_ ? lowest / 2 : lowest)) return std::nullopt;
    for (std::size_t k = i > 3 ? i - 3 : 0; k < std::min(history.size(), i + 4); ++k)
        if (history[k].accel > sample.accel) return std::nullopt;

    Knock knock{sample.t, KnockKind::Surface, index(device), sample.position, sample.accel,
        mean_speed(history, sample.t - 0.6, sample.t - 0.15),
        max_speed(history, sample.t - 0.1, sample.t - 0.005)};
    const auto& hmd = history_[index(Device::Hmd)];
    const auto& other = history_[index(device == Device::Left ? Device::Right : Device::Left)];
    const auto* other_now = nearest(other, sample.t);
    if (peak_in(hmd, sample.t - 0.03, sample.t + 0.03) > config_.headset_peak) {
        knock.kind = KnockKind::Headset;
        knock.source = index(Device::Hmd);
    } else if (other_now && peak_in(other, sample.t - 0.04, sample.t + 0.04) > config_.partner_peak
        && distance(sample.position, other_now->position) < config_.together_distance) {
        knock.kind = KnockKind::Together;
        knock.source = -1;
        // Either hand can spike first, and the first may be the one that held still.
        knock.approach_speed =
            std::max(knock.approach_speed, max_speed(other, sample.t - 0.1, sample.t - 0.005));
    }

    // A headset or together knock has a second witness, so a weaker spike is
    // enough. A table knock rebounds, so the controller may still be moving.
    const bool surface = knock.kind == KnockKind::Surface;
    const double threshold = surface        ? config_.controller_peak
        : knock.kind == KnockKind::Together ? config_.confirmed_peak
                                            : config_.headset_knock_peak;
    Candidate candidate{knock, Verdict::Counted, threshold};
    candidate.before_limit = surface ? config_.surface_speed_before : config_.max_speed_before;
    candidate.after_limit = surface ? config_.surface_speed_after : config_.max_speed_after;
    const auto* before = nearest(history, sample.t - 0.03);
    const auto* after = nearest(history, sample.t + 0.03);
    if (before) candidate.speed_30ms_before = norm(before->velocity);
    if (after) candidate.speed_30ms_after = norm(after->velocity);
    if (sample.accel < threshold)
        candidate.verdict = Verdict::BelowPeak;
    else if (!before || !after)
        candidate.verdict = Verdict::Untracked;
    else if (candidate.speed_30ms_before >= candidate.before_limit)
        candidate.verdict = Verdict::FastBefore;
    else if (candidate.speed_30ms_after >= candidate.after_limit)
        candidate.verdict = Verdict::MovingAfter;
    return candidate;
}

// Decides whether the headset sample at `i` is a finger knock: a local peak with no controller spike beside
// it, a head that keeps its course, and a rotation jolt as the second witness. Returns nothing for a sample
// that is not a local peak or is under half of finger_peak.
std::optional<Candidate> KnockDetector::judge_finger(std::size_t i) const {
    const auto& history = history_[index(Device::Hmd)];
    const auto& sample = history[i];
    if (sample.finger_accel < (explain_ ? config_.finger_peak / 2 : config_.finger_peak)) return std::nullopt;
    // Neighbours within 9 ms, three reads at the finger rate.
    if (peak_in(history, sample.t - 0.009, sample.t + 0.009, &Sample::finger_accel) > sample.finger_accel)
        return std::nullopt;
    // A controller spike makes it a controller knock, which judge() decides. A Headset strength lowered under
    // kFingerQuiet must not leave spikes that both accept.
    const double quiet = std::min(kFingerQuiet, config_.headset_knock_peak);
    for (const auto device : {Device::Left, Device::Right})
        if (peak_in(history_[index(device)], sample.t - 0.04, sample.t + 0.04) >= quiet) return std::nullopt;

    Knock knock{sample.t, KnockKind::Headset, index(Device::Hmd), sample.position, sample.finger_accel};
    knock.finger = true;
    Candidate candidate{knock, Verdict::Counted, config_.finger_peak};
    const auto course = course_change(history, sample.t);
    // Without finger knocks the pose thread reads the headset every 10 or 50 ms. A spike across such a gap
    // is a head movement. Finger reads leave gaps under 7 ms in every recording.
    constexpr double kSlowRead = 0.008; // s
    const bool slow_read = i > 0 && sample.t - history[i - 1].t > kSlowRead;
    candidate.course = course.value_or(0);
    candidate.course_limit = config_.finger_jolt;
    candidate.spin = peak_in(history, sample.t - 0.01, sample.t + 0.01, &Sample::spin);
    candidate.spin_limit = config_.finger_spin;
    if (sample.finger_accel < config_.finger_peak)
        candidate.verdict = Verdict::BelowPeak;
    else if (!course || slow_read)
        candidate.verdict = Verdict::Untracked;
    else if (candidate.course >= config_.finger_jolt)
        candidate.verdict = Verdict::MovingHead;
    else if (candidate.spin < config_.finger_spin)
        candidate.verdict = Verdict::NoSpin;
    return candidate;
}

// Handling the headset gives spikes that pass every finger check beside spikes that fail them for the head's
// motion. Taking it off changes the head's course after the grip: 21 to 23 ms after the last knock in
// finger-remove. Setting it down shakes it: within merge_s of a knock, motion spikes reached 1.08 of its peak
// or more around handling, and 0.32 at most around a real finger knock.
void KnockDetector::shaken(const Candidate& candidate) {
    const auto& spike = candidate.knock;
    while (!shakes_.empty() && spike.t - shakes_.front().t >= config_.merge_s) shakes_.pop_front();
    const auto strong = [](const Knock& shake, const Knock& knock) {
        return shake.peak >= kFingerAlone * knock.peak;
    };
    if (candidate.verdict == Verdict::Counted) {
        if (std::any_of(
                shakes_.begin(), shakes_.end(), [&](const Knock& shake) { return strong(shake, spike); }))
            mix(SequenceVerdict::HeadMoved);
    } else if (candidate.verdict == Verdict::NoSpin || candidate.verdict == Verdict::MovingHead) {
        shakes_.push_back(spike);
        // Knocks of a set are fast_gap_s apart, more than merge_s, so only the last one can be this close.
        if (!sequence_.empty() && sequence_.back().finger && spike.t - sequence_.back().t < config_.merge_s
            && (candidate.verdict == Verdict::MovingHead || strong(spike, sequence_.back())))
            mix(SequenceVerdict::HeadMoved);
    }
}

void KnockDetector::mix(SequenceVerdict reason) {
    if (mixed_ == SequenceVerdict::Action) mixed_ = reason;
}

Verdict KnockDetector::add(const Knock& knock) {
    if (knock.t - last_knock_t_ < config_.merge_s) return Verdict::Bounce; // also the other hand of one knock
    log_.push_back(knock);

    // Every knock within max_gap_s of the previous one joins the same burst.
    // A burst that mixes kinds, sources, or surface spots is not an action,
    // which stops the tail of a clapping run from reading as a double.
    if (sequence_.empty()) {
        // A real "knock knock" starts from stillness, not right after other knocks.
        if (knock.t - burst_end_t_ < config_.quiet_before_s) mix(SequenceVerdict::NotQuiet);
    } else {
        const auto& last = sequence_.back();
        // Tables bounce later than controllers or the headset rebound, so fast
        // together and headset doubles can sit closer than surface ones.
        const double gap = knock.kind == KnockKind::Surface ? config_.min_gap_s : config_.fast_gap_s;
        if (knock.t - last.t < gap) return Verdict::Rebound;
        if (knock.kind != last.kind || knock.finger != last.finger)
            mix(SequenceVerdict::MixedKinds);
        else if (knock.source != last.source)
            mix(SequenceVerdict::MixedSources);
        else if (knock.kind == KnockKind::Surface
            && distance(knock.position, last.position) > config_.same_spot)
            mix(SequenceVerdict::MixedSpots);
    }
    last_knock_t_ = knock.t; // not for a rebound, which would hide a real knock right after it
    sequence_.push_back(knock);
    return Verdict::Counted;
}

std::optional<KnockEvent> KnockDetector::finish_sequence() {
    const auto count = static_cast<int>(sequence_.size());
    const auto last = sequence_.back();
    // A sequence needs one knock that approached at least min_approach. The
    // later knocks of a quick double start from the rebound, so they come in
    // slow. Slow knocks still join their sequence, so they keep clapping runs
    // and busy bursts from reading as actions. Dropping them sooner would let two
    // leftover spikes in the play and noise recordings form false doubles.
    double fastest = 0, strongest = 0, weakest = 1e9;
    for (const auto& knock : sequence_) {
        fastest = std::max(fastest, knock.approach_speed);
        strongest = std::max(strongest, knock.peak);
        weakest = std::min(weakest, knock.peak);
    }
    // A finger knock approaches at the head's speed, so it has no approach to check.
    const double needed = last.finger ? 0 : config_.min_approach[index(last.kind)];
    burst_end_t_ = last.t;
    auto verdict = SequenceVerdict::Action;
    if (count != 2 && count != 3)
        verdict = SequenceVerdict::WrongCount;
    else if (mixed_ != SequenceVerdict::Action)
        verdict = mixed_;
    else if (last.finger && weakest < config_.finger_even * strongest)
        verdict = SequenceVerdict::Uneven;
    else if (fastest < needed)
        verdict = SequenceVerdict::TooSlow;
    else if (!last.finger && !config_.enabled[index(last.kind)]) // finger knocks have their own switch
        verdict = SequenceVerdict::KindOff;
    if (explain_) sequences_.push_back({std::move(sequence_), verdict, fastest, needed});
    sequence_.clear();
    mixed_ = SequenceVerdict::Action;
    if (verdict != SequenceVerdict::Action) return std::nullopt;
    return KnockEvent{last.t, last.kind, count, last.finger, last.source};
}

std::optional<KnockEvent> KnockDetector::poll(double now) {
    const double horizon = now - kJudgeDelay;
    std::deque<Candidate> found;
    for (const auto device : {Device::Left, Device::Right, Device::Hmd}) {
        const auto& history = history_[index(device)];
        auto& judged = judged_until_[index(device)];
        if (device == Device::Hmd && !config_.finger) {
            judged = horizon; // turning finger knocks on must not judge old samples
            continue;
        }
        // Samples up to `judged` were judged by an earlier call.
        auto i = static_cast<std::size_t>(std::upper_bound(history.begin(), history.end(), judged,
                                              [](double t, const Sample& s) { return t < s.t; })
            - history.begin());
        for (; i < history.size() && history[i].t <= horizon; ++i) {
            if (auto candidate = device == Device::Hmd ? judge_finger(i) : judge(device, i))
                found.push_back(*candidate);
            judged = history[i].t;
        }
    }
    std::sort(found.begin(), found.end(),
        [](const Candidate& a, const Candidate& b) { return a.knock.t < b.knock.t; });
    std::optional<KnockEvent> event;
    for (auto& candidate : found) {
        const auto& knock = candidate.knock;
        // One poll can cover both the end of a sequence and the knock after it.
        if (candidate.verdict == Verdict::Counted && !sequence_.empty()
            && knock.t - sequence_.back().t > config_.max_gap_s)
            if (const auto finished = finish_sequence()) event = finished;
        if (candidate.verdict == Verdict::Counted) candidate.verdict = add(knock);
        if (knock.finger) shaken(candidate);
        if (explain_) candidates_.push_back(candidate);
    }

    if (event) return event; // a later sequence that also ended waits for the next poll
    if (!sequence_.empty() && horizon - sequence_.back().t > config_.max_gap_s) return finish_sequence();
    return std::nullopt;
}

} // namespace knockthru
