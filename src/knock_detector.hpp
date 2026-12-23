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
    Vec3 position, velocity, angular{}; // angular in rad/s
};

double norm(const Vec3& v);
// m/s^2, the change from velocity `from` to velocity `to` over `seconds`.
double acceleration(const Vec3& from, const Vec3& to, double seconds);

// A finger or knuckle on the headset shell, with no controller, is a finger knock. It is a Headset knock with
// `finger` set. The Actions page gives finger knocks their own row.
enum class KnockKind { Together, Surface, Headset };
// "headset (finger)" for a finger knock.
const char* to_string(KnockKind kind, bool finger = false);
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
    // From the finger recordings, read every 3 ms as the app does.
    double finger_peak = 3.3; // m/s^2, headset spike for a finger knock
    double finger_spin = 55; // rad/s^2, the headset's rotation jolt that backs up a finger knock
    double finger_jolt = 0.1; // m/s, how far a finger knock may push the head's velocity off its course
    double finger_even = 0.4; // a finger set's weakest knock must reach this share of its strongest
    // m/s, the slowest approach that counts, per KnockKind. Calibration sets these.
    std::array<double, 3> min_approach{0, 0, 0};
    std::array<bool, 3> enabled{true, true, true}; // indexed by KnockKind
    bool finger = false; // finger knocks, "finger" in knock_types, apart from enabled[Headset]
};

struct Knock {
    double t;
    KnockKind kind;
    int source; // Device as int, or -1 for both controllers
    Vec3 position;
    double peak;
    double speed_before = 0; // m/s, mean speed of the knocking controller 0.6 to 0.15 s before the spike
    // m/s, the knocking controller's fastest speed in the 100 ms before the spike, or the
    // faster controller's for a together knock. It shows how hard a knock was more steadily
    // than `peak`, which divides by pose update gaps that vary from 2 to 7 ms.
    double approach_speed = 0;
    bool finger = false; // a finger knock, of kind Headset
};

struct KnockEvent {
    double t; // time of the last knock in the sequence
    KnockKind kind;
    int count; // 2 or 3
    bool finger = false;
    int source = -1; // the last knock's source, as in Knock
};

// How the detector judged one spike, for the debug view.
enum class Verdict {
    Counted, // joined the current sequence
    BelowPeak, // under the peak its kind needs
    FastBefore, // the controller came in faster than a knock does
    MovingAfter, // the controller did not nearly stop
    Untracked, // no samples 30 ms before or after, or a finger knock measured across a slow read
    Bounce, // within merge_s of the previous knock that counted
    Rebound, // within min_gap_s or fast_gap_s of the previous knock in the sequence
    NoSpin, // a finger knock whose rotation jolt was under finger_spin
    MovingHead, // a finger knock that pushed the head's velocity off its course by finger_jolt or more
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
    double course = 0, course_limit = 0; // m/s, finger knocks: the head's course change and finger_jolt
    double spin = 0, spin_limit = 0; // rad/s^2, finger knocks: the rotation jolt and finger_spin
};

// Why a finished sequence did or did not act, in the order the detector checks.
enum class SequenceVerdict {
    Action,
    WrongCount, // not 2 or 3 knocks
    NotQuiet, // started within quiet_before_s of the previous sequence
    MixedKinds,
    MixedSources, // surface knocks from different hands
    MixedSpots, // surface knocks further apart than same_spot
    HeadMoved, // near a finger knock of the set, a spike changed the head's course or was too strong a shake
    Uneven, // a finger set whose weakest knock is under finger_even of its strongest
    TooSlow, // no knock approached at min_approach
    KindOff,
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
        // Headset only: m/s^2 and rad/s^2 since the newest changed sample at least kFingerSpan older, so a
        // finger knock measures about the same whether the pose thread reads every 1 ms or 3 ms.
        double finger_accel, spin;
    };
    using History = std::deque<Sample>;

    static constexpr double kJudgeDelay = 0.05;
    static constexpr double kKeep = 0.8; // covers speed_before
    // s. Just under the 3 ms finger read, whose gaps are never shorter than 2.5 ms, so at that rate a finger
    // knock is measured against the sample before, as when the finger numbers were set.
    static constexpr double kFingerSpan = 0.0024;
    // m/s^2. A controller spike this big beside a headset spike makes it a controller knock.
    static constexpr double kFingerQuiet = 20;
    // Within merge_s of a finger knock, a headset spike that fails the finger checks for motion (NoSpin or
    // MovingHead) must stay under this share of its peak. Any share from 0.35 to 1 judges the recordings
    // the same.
    static constexpr double kFingerAlone = 0.5;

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
    // Headset spikes from the last merge_s that failed the finger checks for motion, oldest first.
    std::deque<Knock> shakes_;
    bool explain_ = false;

    std::optional<Candidate> judge(Device device, std::size_t index) const;
    std::optional<Candidate> judge_finger(std::size_t index) const;
    Verdict add(const Knock& knock);
    void mix(SequenceVerdict reason);
    void shaken(const Candidate& candidate);
    std::optional<KnockEvent> finish_sequence();
    static History::const_iterator first_from(const History& history, double t);
    static const Sample* nearest(const History& history, double t);
    static double peak_in(
        const History& history, double from, double to, double Sample::* field = &Sample::accel);
    static std::optional<double> course_change(const History& history, double t);
    static double mean_speed(const History& history, double from, double to);
    static double max_speed(const History& history, double from, double to);
};

} // namespace knockthru
