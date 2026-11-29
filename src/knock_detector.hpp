#pragma once

#include <array>
#include <deque>
#include <optional>
#include <string>
#include <utility>

namespace knockthru {

using Vec3 = std::array<double, 3>;

enum class Device { Hmd, Left, Right };

// One reading of a tracked device's pose.
struct PoseSample {
    Device device;
    double t;
    Vec3 position, velocity, angular{};
};

double norm(const Vec3& v);
// m/s^2, the change from velocity `from` to velocity `to` over `seconds`.
double acceleration(const Vec3& from, const Vec3& to, double seconds);

enum class KnockKind { Together, Surface, Headset, Finger };
constexpr int kKindCount = 4;
constexpr std::array<KnockKind, kKindCount> kKnockKinds{
    KnockKind::Together, KnockKind::Surface, KnockKind::Headset, KnockKind::Finger};
const char* to_string(KnockKind kind);
std::optional<KnockKind> parse_knock_kind(const std::string& name);

// Thresholds come from the Steam Frame recordings in tests/data/.
// docs/knock-detection.md explains each one.
struct DetectorConfig {
    double controller_peak = 60;   // m/s^2, spike on the knocking controller
    double confirmed_peak =
        40;    // m/s^2, controller spike for a together knock, which the other controller confirms
    double headset_knock_peak = 40; // m/s^2, controller spike for a headset knock, which the headset confirms
    double partner_peak = 20; // m/s^2, spike on the other controller for a together knock
    double headset_peak = 25; // m/s^2, spike on the headset for a headset knock
    double max_speed_after = 0.4; // m/s, 30 ms after the spike
    double surface_speed_after = 0.55; // m/s, table knocks rebound
    double max_speed_before = 1.8; // m/s, 30 ms before the spike
    double surface_speed_before = 2.2; // m/s, knocks on a leg come in faster
    double together_distance = 0.15; // m, controller separation for a together knock
    double same_spot = 0.06; // m, surface knocks in one sequence must land this close. Leg knocks spread more
                             // than desk knocks.
    double merge_s = 0.08; // spikes closer than this are one knock (bounces)
    double min_gap_s = 0.15; // closer surface knocks are table bounces
    double fast_gap_s = 0.105; // closer together or headset knocks are rebounds
    double max_gap_s = 0.35; // a sequence ends after this long without a knock
    double quiet_before_s = 0.8; // a sequence must start this long after the previous one ended
    // The finger numbers come from the finger recordings, read every 3 ms as the app does: finger taps peaked
    // from 3.45 to 22 m/s^2 and 56 to 353 rad/s^2. A spike is the velocity change over the time between
    // reads, so slower reads measure lower; at 2 ms these were 6 and 70. A tap is therefore measured over at
    // least kTapSpan, so the 1 ms reads that follow a moving controller give about what 3 ms reads do: in the
    // tap recordings the median tap is 12% stronger, against 68% when measured from the previous read, and
    // handling the headset makes no double at either rate. A tap is a jolt that leaves the head
    // moving as it already was, so the test is how far the velocity strays from the head's own trend, not how
    // fast the head goes: walking and turning while tapping moved the head at up to 0.55 m/s, but taps stayed
    // under 0.09 m/s off the trend. Touching the headset strays 0.04 to 0.16, and the one stray touch that
    // gets by does not pair with a second spike, so 0.1 is what keeps handling from making a double. 0.12
    // lets that pair through.
    // Pushing the headset gives a strong spike and then, as it settles, a weak one; a real double is two
    // similar taps. In the tap recordings (122 doubles, 12 triples) a set's weakest knock was never under
    // 0.45 of its strongest, and the two handling doubles that pass every other check were 0.22 and 0.35.
    // So the margin is about 0.05 either side, and triples rest on one recording. That rule is what lets
    // finger_peak sit as low as 3.3, where the soft taps in finger-soft3 count.
    double finger_peak = 3.3; // m/s^2, headset spike for a finger tap, which no controller shares
    double finger_spin = 55; // rad/s^2, the headset's rotation jolt that confirms a finger tap
    double finger_jolt = 0.1; // m/s, how far a knock's velocity may stray from the head's trend across it
    double finger_controller_quiet = 20; // m/s^2, a controller spike this big makes it a controller knock
    double finger_even = 0.4; // a finger set's weakest knock must reach this share of its strongest
    // m/s, the slowest approach that counts, per KnockKind. Calibration sets these.
    std::array<double, kKindCount> min_approach{};
    std::array<bool, kKindCount> enabled{true, true, true, true}; // indexed by KnockKind
};

struct Knock {
    double t;
    KnockKind kind;
    int source; // Device as int, or -1 for both controllers
    Vec3 position;
    double peak;
    double speed_before = 0; // m/s, mean speed of the knocking controller 0.6 to 0.15 s before the spike
    // m/s, the knocking controller's fastest speed in the 100 ms before the spike. It
    // shows how hard a knock was more steadily than `peak`, which divides by pose
    // update gaps that vary from 2 to 7 ms.
    double approach_speed = 0;
    double spin = 0; // rad/s^2, finger taps only
};

struct KnockEvent {
    double t; // time of the last knock in the sequence
    KnockKind kind;
    int count; // 2 or 3
};

// How the detector judged one spike, for the debug view.
enum class Verdict {
    Counted, // joined the current sequence
    BelowPeak, // under the peak its kind needs
    FastBefore, // the controller came in faster than a knock does
    MovingAfter, // the controller did not nearly stop
    Untracked, // no samples 30 ms before or after, or a finger tap read across a slow gap
    Bounce, // within merge_s of the previous knock
    Rebound, // within min_gap_s or fast_gap_s of the previous knock in the sequence
    NoSpin, // a finger tap whose rotation jolt was under finger_spin
    MovingHead, // a finger tap whose velocity left the head's trend by more than finger_jolt
};
const char* to_string(Verdict verdict);

// A spike of at least half the lowest peak threshold, which is close enough to
// a knock to be worth showing. Weaker spikes happen all the time in play.
struct Candidate {
    Knock knock;
    Verdict verdict;
    double threshold; // m/s^2, the peak this kind needs
    double speed_30ms_before = 0, speed_30ms_after = 0; // m/s, of the knocking controller
    double before_limit = 0, after_limit = 0; // m/s, the speeds this kind allows
    double jolt = 0, jolt_limit = 0; // m/s, how far a finger tap's velocity strayed from the head's trend
};

// Why a finished sequence did or did not act, in the order the detector checks.
enum class SequenceVerdict {
    Action,
    WrongCount, // not 2 or 3 knocks
    NotQuiet, // started within quiet_before_s of the previous sequence
    MixedKinds,
    MixedSources, // surface knocks from different hands
    MixedSpots, // surface knocks further apart than same_spot
    TooSlow, // no knock approached at min_approach
    KindOff,
    Uneven, // a finger set whose weakest knock is under finger_even of its strongest
};
const char* to_string(SequenceVerdict verdict);

struct Sequence {
    std::deque<Knock> knocks;
    SequenceVerdict verdict;
    double fastest_approach; // m/s
    double needed_approach; // m/s, min_approach for the kind of the last knock
};

// Streaming detector. Feed every pose sample in time order with push(), then
// call poll() with the current time. A knock is judged about 50 ms after it
// happens, and a sequence is reported max_gap_s after its last knock.
class KnockDetector {
public:
    explicit KnockDetector(DetectorConfig config = {});

    void push(Device device, double t, const Vec3& position, const Vec3& velocity, const Vec3& angular = {});
    std::optional<KnockEvent> poll(double now);

    // Every knock judged so far, for logging and calibration. Cleared on read.
    std::deque<Knock> take_knocks() { return std::exchange(log_, {}); }
    // Every candidate spike and finished sequence so far, for the debug view. Cleared on read. Kept only
    // while explaining.
    std::deque<Candidate> take_candidates() { return std::exchange(candidates_, {}); }
    std::deque<Sequence> take_sequences() { return std::exchange(sequences_, {}); }
    // On, the detector also judges spikes from half the lowest threshold and keeps every candidate and
    // sequence. Off, it does only the work knocks need. Knocks are the same either way.
    void set_explain(bool on) { explain_ = on; }

    const DetectorConfig& config() const { return config_; }
    // Changes the thresholds and keeps the pose history, so knocks right after the change still count.
    void set_config(const DetectorConfig& config) { config_ = config; }

    // The sequence still open, oldest knock first.
    const std::deque<Knock>& sequence() const { return sequence_; }

private:
    struct Sample {
        double t;
        Vec3 position;
        Vec3 velocity;
        Vec3 angular;
        double accel; // m/s^2 since the previous changed sample
        // Headset only, for finger taps: m/s^2 and rad/s^2 since the newest changed sample at least
        // kTapSpan older, so a tap measures the same whether the pose thread reads every 1 ms or 3 ms.
        double tap_accel, spin;
    };
    using History = std::deque<Sample>;

    static constexpr double kJudgeDelay = 0.05;
    // s. Just under the 3 ms finger tap read, whose gaps are never shorter than 2.5 ms, so at that rate a
    // tap is measured against the previous sample, as when the finger numbers were set.
    static constexpr double kTapSpan = 0.0024;
    static constexpr double kKeep = 0.8; // covers speed_before

    DetectorConfig config_;
    std::array<History, 3> history_;
    std::array<double, 3> judged_until_{{-1, -1, -1}};
    std::deque<Knock> sequence_;
    // The first reason the open sequence cannot act, or Action while it still can.
    SequenceVerdict mixed_ = SequenceVerdict::Action;
    double burst_end_t_ = -1e9;
    std::deque<Knock> log_;
    std::deque<Candidate> candidates_;
    std::deque<Sequence> sequences_;
    double last_knock_t_ = -1e9;
    bool explain_ = false;

    std::optional<Candidate> judge(Device device, std::size_t index) const;
    std::optional<Candidate> judge_finger(std::size_t index) const;
    Verdict add(const Knock& knock);
    void mix(SequenceVerdict reason);
    std::optional<KnockEvent> finish_sequence();
    static History::const_iterator first_from(const History& history, double t);
    static const Sample* nearest(const History& history, double t);
    static double peak_in(const History& history, double from, double to);
    static double spin_in(const History& history, double from, double to);
    static std::optional<double> trend_jolt(const History& history, double t);
    static double mean_speed(const History& history, double from, double to);
    static double max_speed(const History& history, double from, double to);
};

} // namespace knockthru
