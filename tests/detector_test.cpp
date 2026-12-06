// Detector tests: synthetic sequences, then replays of the Steam Frame
// recordings in tests/data/.
#include "check.hpp"
#include "calibrator.hpp"
#include "config.hpp"
#include "knock_detector.hpp"
#include "pose_rate.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace knockthru;

namespace {

void drain(KnockDetector& detector, double now, std::vector<KnockEvent>& events) {
    if (auto event = detector.poll(now)) events.push_back(*event);
}

// Simulates the right controller resting for 3 s, with knocks at the given
// times. Each knock is a fast approach (0.8 m/s) that stops dead. Fills
// `sequences` with every finished sequence when given.
std::vector<KnockEvent> synthetic(const std::vector<double>& knock_times, DetectorConfig config = {},
    std::deque<Sequence>* sequences = nullptr) {
    KnockDetector detector(config);
    detector.set_explain(sequences != nullptr);
    std::vector<KnockEvent> events;
    const double dt = 1.0 / 233;
    for (double t = 0; t < 3.0; t += dt) {
        double speed = 0;
        for (const double k : knock_times)
            if (t > k - 0.06 && t <= k) speed = 0.8;
        // Tiny jitter, so every sample counts as a new measurement.
        const double jitter = 0.001 * ((static_cast<int>(t / dt) % 2) ? 1 : -1);
        detector.push(Device::Right, t, {0.2, 0.8, -0.3}, {jitter, -speed, 0});
        detector.push(Device::Hmd, t, {0, 1.6, 0}, {0, jitter, 0});
        drain(detector, t, events);
        if (sequences)
            for (auto& sequence : detector.take_sequences()) sequences->push_back(std::move(sequence));
    }
    return events;
}

// What a synthetic finger run does, besides a 0.12 m/s (120 m/s^2) headset jump for 1 ms at each knock time.
struct Tap {
    bool spin = true; // the headset also turns 1.5 rad/s (1500 rad/s^2)
    bool on = true;
    bool controller_spike = false; // each controller jumps 0.08 m/s too
    bool moving_before = false; // the headset moves at 0.8 m/s from 60 to 10 ms before each knock
    bool moving_head = false; // the headset moves at a steady 0.5 m/s throughout
    bool weak_last = false; // the last knock jumps only 0.02 m/s, as when the headset settles after a push
};

// Simulates a still headset and two still controllers, with 1 mm/s of jitter, for 3 s at 1 kHz, with finger
// taps as `tap` says. Fills `candidates` with every spike the detector judged when given.
std::vector<KnockEvent> synthetic_finger(const std::vector<double>& knock_times, const Tap& tap = {},
    std::deque<Candidate>* candidates = nullptr) {
    DetectorConfig config;
    config.enabled[static_cast<int>(KnockKind::Finger)] = tap.on;
    KnockDetector detector(config);
    detector.set_explain(candidates != nullptr);
    std::vector<KnockEvent> events;
    for (int ms = 0; ms < 3000; ++ms) {
        const double t = ms / 1000.0;
        bool knock = false;
        bool moving = false;
        double size = 0.12;
        for (const double k : knock_times) {
            const long at = std::lround(k * 1000);
            knock |= ms == at;
            if (ms == at && tap.weak_last && k == knock_times.back()) size = 0.02;
            moving |= tap.moving_before && ms >= at - 60 && ms <= at - 10;
        }
        const double jitter = 0.001 * (ms % 2 ? 1 : -1);
        const double steady = tap.moving_head ? 0.5 : 0;
        detector.push(Device::Hmd, t, {0, 1.6, 0},
            {knock ? steady + size : (moving ? 0.8 : steady), jitter, 0},
            {knock && tap.spin ? 1.5 : 0, 0, 0});
        const double jump = knock && tap.controller_spike ? 0.08 : 0;
        detector.push(Device::Left, t, {-0.2, 0.8, -0.3}, {jump, jitter, 0});
        detector.push(Device::Right, t, {0.2, 0.8, -0.3}, {jump, jitter, 0});
        drain(detector, t, events);
        if (candidates)
            for (auto& candidate : detector.take_candidates()) candidates->push_back(std::move(candidate));
    }
    return events;
}

// The verdicts of every sequence in a synthetic run, oldest first.
std::vector<SequenceVerdict> verdicts(const std::vector<double>& knock_times, DetectorConfig config = {}) {
    std::deque<Sequence> sequences;
    synthetic(knock_times, config, &sequences);
    std::vector<SequenceVerdict> out;
    for (const auto& sequence : sequences) out.push_back(sequence.verdict);
    return out;
}

void synthetic_tests() {
    std::cout << "synthetic\n";
    check(synthetic({1.0}).empty(), "a single knock does nothing");

    auto events = synthetic({1.0, 1.25});
    check(events.size() == 1 && events[0].count == 2 && events[0].kind == KnockKind::Surface,
        "two knocks 250 ms apart are a surface double");

    events = synthetic({1.0, 1.25, 1.5});
    check(events.size() == 1 && events[0].count == 3, "three knocks are a triple");

    check(synthetic({0.5, 0.75, 1.0, 1.25}).empty(), "four knocks do nothing");
    check(synthetic({1.0, 1.7}).empty(), "knocks 700 ms apart do nothing");

    events = synthetic({0.5, 0.75, 1.4, 1.65});
    check(events.size() == 1, "a double 650 ms after another double does nothing");

    check(synthetic({1.0, 1.4, 1.8, 2.25}).size() == 0, "four knocks with even gaps do nothing");
    check(synthetic({0.5, 0.75, 1.75, 2.0}).size() == 2, "two doubles 1 s apart both count");
    check(synthetic({0.2, 1.3, 1.55}).size() == 1, "a double 1.1 s after another knock counts");
    check(synthetic({0.75, 1.3, 1.55}).empty(), "a double 550 ms after another knock does nothing");

    DetectorConfig no_surface;
    no_surface.enabled[static_cast<int>(KnockKind::Surface)] = false;
    check(synthetic({1.0, 1.25}, no_surface).empty(), "a turned-off kind does nothing");

    using V = SequenceVerdict;
    check(verdicts({1.0, 1.25}) == std::vector<V>{V::Action}, "a double's sequence is an action");
    check(verdicts({1.0}) == std::vector<V>{V::WrongCount}, "a single knock is the wrong count");
    check(verdicts({0.75, 1.3, 1.55}) == std::vector<V>{V::WrongCount, V::NotQuiet},
        "a double 550 ms after another knock was not quiet before");
    check(verdicts({1.0, 1.25}, no_surface) == std::vector<V>{V::KindOff}, "a turned-off kind says so");
    DetectorConfig slow;
    slow.min_approach[static_cast<int>(KnockKind::Surface)] = 2;
    check(verdicts({1.0, 1.25}, slow) == std::vector<V>{V::TooSlow}, "a slow double is too slow");
}

// With both controllers tracked and still, a finger tap must pass them.
void synthetic_finger_tests() {
    std::deque<Candidate> candidates;
    const auto run = [&](const Tap& tap) {
        candidates.clear();
        return synthetic_finger({1.0, 1.25}, tap, &candidates);
    };
    // The 1 mm/s jitter reaches the explain floor, half of finger_peak, so only spikes that reach finger_peak
    // count here.
    const auto spikes = [&](std::optional<Verdict> verdict) {
        return std::count_if(candidates.begin(), candidates.end(), [&](const Candidate& c) {
            return c.knock.peak >= DetectorConfig{}.finger_peak && (!verdict || c.verdict == *verdict);
        });
    };
    auto events = run({});
    check(events.size() == 1 && events[0].kind == KnockKind::Finger && events[0].count == 2,
        "synthetic: two finger taps are a finger double");
    Tap off;
    off.on = false;
    check(run(off).empty(), "synthetic: finger taps off do nothing");
    Tap no_spin;
    no_spin.spin = false;
    check(run(no_spin).empty() && spikes({}) > 0 && spikes(Verdict::NoSpin) == spikes({}),
        "synthetic: no rotation jolt is not a finger tap");
    Tap turn;
    turn.moving_before = true;
    check(run(turn).empty() && spikes({}) > 0 && spikes(Verdict::MovingHead) == spikes({}),
        "synthetic: a head that changes course is not a finger tap");
    // A tap on a head already moving at a steady 0.5 m/s leaves it moving as it was, which is how taps are
    // told apart from handling since walking taps were recorded.
    Tap walking;
    walking.moving_head = true;
    events = run(walking);
    check(events.size() == 1 && events[0].kind == KnockKind::Finger && events[0].count == 2,
        "synthetic: taps count with the head moving");
    // Both knocks count as knocks, so it's the set rule that turns the pair down.
    Tap settling;
    settling.weak_last = true;
    check(run(settling).empty() && spikes(Verdict::Counted) == 2,
        "synthetic: a strong tap then a weak one, as a headset settling after a push, is no finger double");
    Tap knocked;
    knocked.controller_spike = true;
    events = run(knocked);
    check(events.size() == 1 && events[0].kind == KnockKind::Headset && events[0].count == 2,
        "synthetic: a controller spike makes it a headset double, not a finger one");
}

// A spike after which the controller keeps moving is not a knock.
void moving_after_test() {
    KnockDetector detector;
    detector.set_explain(true);
    std::vector<Verdict> verdicts;
    std::vector<KnockEvent> events;
    const double dt = 1.0 / 233;
    for (double t = 0; t < 2.0; t += dt) {
        // Still until 1 s, then straight to 1 m/s, which is above surface_speed_after.
        const double speed = t > 1.0 ? 1.0 : 0;
        const double jitter = 0.001 * ((static_cast<int>(t / dt) % 2) ? 1 : -1);
        detector.push(Device::Right, t, {0.2, 0.8, -0.3}, {jitter, -speed, 0});
        detector.push(Device::Hmd, t, {0, 1.6, 0}, {0, jitter, 0});
        drain(detector, t, events);
        for (const auto& candidate : detector.take_candidates()) verdicts.push_back(candidate.verdict);
    }
    check(
        verdicts == std::vector<Verdict>{Verdict::MovingAfter}, "a spike followed by motion is MovingAfter");
    check(detector.take_knocks().empty() && events.empty(), "a spike followed by motion is not a knock");
}

// With the headset idle, the app reads it every 50 ms with no controller tracked, or every 10 ms with still
// controllers, even with finger taps on. Two head jolts across those slow reads must not make a finger
// double, and taps once 1 ms reads resume must still count. A 7 ms read stall before the second tap must not
// lose it either, though the sample after the tap, 1 ms later, is the one that counts there.
void slow_read_finger_test() {
    for (const int slow_ms : {50, 10}) {
        DetectorConfig config;
        config.enabled[static_cast<int>(KnockKind::Finger)] = true;
        KnockDetector detector(config);
        std::vector<KnockEvent> events;
        int reads = 0;
        const auto push = [&](double t, double speed, double turn) {
            const double jitter = 0.001 * (reads++ % 2 ? 1 : -1); // so every read is a new pose
            detector.push(Device::Hmd, t, {0, 1.6, 0}, {speed, jitter, 0}, {turn, 0, 0});
            if (slow_ms == 10) {
                detector.push(Device::Left, t, {-0.2, 0.8, -0.3}, {0, jitter, 0});
                detector.push(Device::Right, t, {0.2, 0.8, -0.3}, {0, jitter, 0});
            }
            drain(detector, t, events);
        };
        for (int ms = 0; ms < 1000; ms += slow_ms) {
            const bool jolt = ms == 500 || ms == 750;
            push(ms / 1000.0, jolt ? 0.5 : 0, jolt ? 5 : 0);
        }
        for (int ms = 1000; ms < 3000; ++ms) {
            if (ms > 2243 && ms < 2250) continue; // the 7 ms stall before the second tap
            const bool tap = ms == 2000 || ms == 2250;
            push(ms / 1000.0, tap ? 0.12 : 0, tap ? 1.5 : 0);
        }
        check(events.size() == 1 && events[0].kind == KnockKind::Finger && events[0].count == 2
                && events[0].t >= 2,
            "slow reads every " + std::to_string(slow_ms)
                + " ms: head jolts across them make no finger double, taps after fast reads resume do");
    }
}

struct Row {
    double t;
    Device device;
    Vec3 position, velocity, angular{};
};

// KNOCKTHRU_TEST_DECIMATE=N keeps every Nth sample of each device, to try a
// slower pose rate. The recordings were sampled every millisecond.
int decimate() {
    const char* value = std::getenv("KNOCKTHRU_TEST_DECIMATE");
    return value ? std::max(1, std::atoi(value)) : 1;
}

std::vector<Row> load(const std::string& path) {
    std::vector<Row> rows;
    const int every = decimate();
    std::map<Device, int> seen;
    FILE* pipe = popen(("gzip -dc '" + path + "'").c_str(), "r");
    if (!pipe) return rows;
    char buffer[512];
    bool header = true;
    while (std::fgets(buffer, sizeof buffer, pipe)) {
        if (header) {
            header = false;
            continue;
        }
        std::stringstream line(buffer);
        std::string field;
        std::vector<std::string> f;
        while (std::getline(line, field, ',')) f.push_back(field);
        if (f.size() < 9 || f[2] != "1") continue;
        const Device device = f[1] == "hmd" ? Device::Hmd : f[1] == "left" ? Device::Left : Device::Right;
        if (seen[device]++ % every) continue;
        Row row{std::stod(f[0]), device, {std::stod(f[3]), std::stod(f[4]), std::stod(f[5])},
            {std::stod(f[6]), std::stod(f[7]), std::stod(f[8])}};
        // Recordings made before headset rotation was kept have no angular columns.
        if (f.size() >= 12) row.angular = {std::stod(f[9]), std::stod(f[10]), std::stod(f[11])};
        rows.push_back(row);
    }
    pclose(pipe);
    return rows;
}

// KNOCKTHRU_TEST_RATE="moving_speed=0.2,hold_s=0.5,still_ms=20" overrides
// PoseRate settings, for sweeps. KNOCKTHRU_TEST_RATE=fixed reads every row.
std::optional<PoseRate> test_rate() {
    PoseRate rate;
    const char* set = std::getenv("KNOCKTHRU_TEST_RATE");
    if (!set) return rate;
    if (std::string(set) == "fixed") return std::nullopt;
    std::stringstream list(set);
    std::string item;
    while (std::getline(list, item, ',')) {
        const auto eq = item.find('=');
        const auto field = item.substr(0, eq);
        const double value = eq == std::string::npos ? 0 : std::stod(item.substr(eq + 1));
        if (field == "moving_speed")
            rate.moving_speed = value;
        else if (field == "hold_s")
            rate.hold_s = value;
        else if (field == "still_ms")
            rate.still = std::chrono::milliseconds(static_cast<int>(value));
        else if (field == "idle_ms")
            rate.idle = std::chrono::milliseconds(static_cast<int>(value));
        else {
            std::cerr << "Unknown setting in KNOCKTHRU_TEST_RATE: " << item << "\n";
            std::exit(2);
        }
    }
    return rate;
}

// Returns the rows the pose thread would push, reading at the times PoseRate
// picks. Each read returns the latest pose of each device, stamped with the
// read time. The recordings keep only changed controller poses, so a read
// between two of them returns the earlier one again, as SteamVR does.
std::vector<Row> as_read(const std::vector<Row>& rows, int* reads = nullptr, bool finger = false) {
    auto rate = test_rate();
    if (rate) rate->finger = finger;
    std::array<std::optional<Row>, 3> latest;
    std::vector<Row> out;
    int count = 0;
    for (std::size_t i = 0; i < rows.size();) {
        const double t = rows[i].t;
        for (; i < rows.size() && rows[i].t == t; ++i) latest[static_cast<int>(rows[i].device)] = rows[i];
        if (rate && !rate->due(t)) continue;
        int controllers = 0;
        double fastest = 0;
        for (const auto& row : latest) {
            if (!row) continue;
            out.push_back({t, row->device, row->position, row->velocity, row->angular});
            if (row->device == Device::Hmd) continue;
            ++controllers;
            const auto& v = row->velocity;
            fastest = std::max(fastest, std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
        }
        if (rate) rate->read(t, controllers, fastest);
        ++count;
    }
    if (reads) *reads = count;
    return out;
}

// Returns the rows the pose thread would push with finger taps on, wake by wake, timed by PoseRate::after as
// PoseThread does. Every 7th wake is 1 ms late. Only finger reads are late, as a 1 ms step would read twice
// at one time.
std::vector<Row> as_read_on_schedule(const std::vector<Row>& rows) {
    using Seconds = std::chrono::duration<double>;
    PoseRate rate;
    rate.finger = true;
    std::array<std::optional<Row>, 3> latest;
    std::vector<Row> out;
    Seconds next(rows.front().t);
    std::chrono::milliseconds step{0};
    std::size_t i = 0;
    for (int wakes = 0;; ++wakes) {
        const double t = next.count() + (wakes % 7 == 6 && step == rate.finger_fast ? 0.001 : 0);
        if (t > rows.back().t) return out;
        for (; i < rows.size() && rows[i].t <= t; ++i) latest[static_cast<int>(rows[i].device)] = rows[i];
        int controllers = 0;
        double fastest = 0;
        for (const auto& row : latest) {
            if (!row) continue;
            out.push_back({t, row->device, row->position, row->velocity, row->angular});
            if (row->device == Device::Hmd) continue;
            ++controllers;
            fastest = std::max(fastest, norm(row->velocity));
        }
        step = rate.next(t, controllers, fastest);
        next = rate.after(next, Seconds(t), step);
    }
}

// The headset alone reads at the idle rate. Once a controller turns on, the
// next read sees it, and a double half a second later counts.
void pose_rate_tests() {
    std::cout << "pose rate\n";
    std::vector<Row> rows;
    for (int ms = 0; ms < 3000; ++ms) {
        const double t = ms / 1000.0;
        const double jitter = 0.001 * (ms % 2 ? 1 : -1);
        rows.push_back({t, Device::Hmd, {0, 1.6, 0}, {0, jitter, 0}});
        if (ms < 1000 || ms % 4) continue;
        double speed = 0;
        for (const double k : {1.5, 1.75})
            if (t > k - 0.06 && t <= k) speed = 0.8;
        // Controllers update about every 4 ms. Each update jitters a little,
        // so every one counts as a new measurement.
        const double controller_jitter = 0.001 * (ms / 4 % 2 ? 1 : -1);
        rows.push_back({t, Device::Right, {0.2, 0.8, -0.3}, {controller_jitter, -speed, 0}});
    }
    const auto read = as_read(rows);
    const auto first_controller =
        std::find_if(read.begin(), read.end(), [](const Row& row) { return row.device == Device::Right; });
    check(first_controller != read.end() && first_controller->t < 1.05,
        "a controller turning on is read within 50 ms");
    KnockDetector detector;
    std::vector<KnockEvent> events;
    for (const auto& row : read) {
        detector.push(row.device, row.t, row.position, row.velocity);
        drain(detector, row.t, events);
    }
    drain(detector, 4, events);
    check(events.size() == 1 && events[0].count == 2, "a double after the controller turns on counts");
    if (std::getenv("KNOCKTHRU_TEST_RATE")) return;
    const auto reads_between = [](const std::vector<Row>& rows_read, double from, double to) {
        std::vector<double> times;
        for (const auto& row : rows_read)
            if (row.t >= from && row.t < to && (times.empty() || times.back() != row.t))
                times.push_back(row.t);
        return times.size();
    };
    check(reads_between(read, 0, 1) <= 21, "the headset alone reads at 20 Hz");
    check(reads_between(read, 1.05, 1.4) <= 36, "a still controller reads at 100 Hz");
    check(reads_between(read, 1.5, 2.2) >= 690, "a moving controller reads at 1 kHz, and for 0.5 s after");

    const auto finger_read = as_read(rows, nullptr, true);
    check(reads_between(finger_read, 0, 1) >= 325 && reads_between(finger_read, 0, 1) <= 340,
        "with finger taps on, the headset alone reads at 333 Hz");
    check(reads_between(finger_read, 1.05, 1.4) >= 110 && reads_between(finger_read, 1.05, 1.4) <= 120,
        "with finger taps on, a still controller reads at 333 Hz");
}

void headset_idle_test() {
    std::cout << "headset idle\n";
    HeadsetIdle idle;
    check(idle.update(0, true), "idle from launch counts at once");
    check(!idle.update(1, false), "in use is not idle");
    check(!idle.update(2, true) && !idle.update(3, true), "a 1 s idle blip while worn is not idle");
    check(!idle.update(5.9, true) && idle.update(6, true), "5 s of idle is idle");
    check(!idle.update(6.1, false), "an in-use answer is not idle at once");
}

// KNOCKTHRU_TEST_SET="controller_peak=60,max_speed_after=0.4" overrides
// detector settings, for tuning sweeps.
DetectorConfig test_config() {
    DetectorConfig config;
    const char* set = std::getenv("KNOCKTHRU_TEST_SET");
    if (!set) return config;
    // A detector key from config.json, or min_approach_ and a knock kind.
    const auto field_of = [&](const std::string& name) -> double* {
        if (const auto member = detector_member(name)) return &(config.*member);
        const auto kind =
            name.rfind("min_approach_", 0) == 0 ? parse_knock_kind(name.substr(13)) : std::nullopt;
        return kind ? &config.min_approach[static_cast<int>(*kind)] : nullptr;
    };
    std::stringstream list(set);
    std::string item;
    while (std::getline(list, item, ',')) {
        const auto eq = item.find('=');
        // finger=1 turns finger taps on, which are off by default.
        if (item.substr(0, eq) == "finger" && eq != std::string::npos) {
            config.enabled[static_cast<int>(KnockKind::Finger)] = std::stod(item.substr(eq + 1)) != 0;
            continue;
        }
        double* const field = field_of(item.substr(0, eq));
        if (eq == std::string::npos || !field) {
            std::cerr << "Unknown setting in KNOCKTHRU_TEST_SET: " << item << "\n";
            std::exit(2);
        }
        *field = std::stod(item.substr(eq + 1));
    }
    return config;
}

std::string recording_path(const std::string& name) {
    const bool path = name.find('/') != std::string::npos || name.find(".csv") != std::string::npos;
    return path ? name : std::string(KNOCKTHRU_TEST_DATA) + "/" + name + ".csv.gz";
}

// The rows the pose thread would push for a recording: a name in tests/data, or a path
// to any .csv.gz recording.
std::vector<Row> read_recording(const std::string& name, int* reads = nullptr, bool finger = false) {
    return as_read(load(recording_path(name)), reads, finger);
}

// Feeds rows to a detector, with explain mode on if `explain`. `verbose` prints every knock, spike, sequence,
// and action as it goes, and needs explain mode for the spikes and sequences.
std::vector<KnockEvent> replay_rows(
    const std::vector<Row>& rows, const DetectorConfig& config, bool explain = false, bool verbose = false) {
    KnockDetector detector(config);
    detector.set_explain(explain);
    std::vector<KnockEvent> events;
    for (const auto& row : rows) {
        detector.push(row.device, row.t, row.position, row.velocity, row.angular);
        const auto event = detector.poll(row.t);
        if (verbose) {
            for (const auto& knock : detector.take_knocks())
                std::cout << "    knock " << knock.t << " " << to_string(knock.kind) << " source "
                          << knock.source << " peak " << knock.peak << "\n";
            for (const auto& c : detector.take_candidates())
                std::cout << "    spike " << c.knock.t << " " << to_string(c.knock.kind) << " source "
                          << c.knock.source << " peak " << c.knock.peak << " of " << c.threshold << ": "
                          << to_string(c.verdict) << "\n";
            for (const auto& sequence : detector.take_sequences())
                std::cout << "    sequence of " << sequence.knocks.size() << ": "
                          << to_string(sequence.verdict) << "\n";
            if (event)
                std::cout << "    " << event->t << " " << to_string(event->kind) << "x" << event->count
                          << "\n";
        }
        if (event) events.push_back(*event);
    }
    if (!rows.empty())
        if (auto event = detector.poll(rows.back().t + 1)) events.push_back(*event);
    return events;
}

// Reads at the finger rate when `config` has finger taps on, as the app does.
std::vector<KnockEvent> replay_events(const std::string& name, const DetectorConfig& config) {
    return replay_rows(
        read_recording(name, nullptr, config.enabled[static_cast<int>(KnockKind::Finger)]), config);
}

std::map<std::string, int> tally(const std::vector<KnockEvent>& events) {
    std::map<std::string, int> counts;
    for (const auto& event : events)
        ++counts[std::string(to_string(event.kind)) + "x" + std::to_string(event.count)];
    return counts;
}

std::map<std::string, int> replay(const std::string& name, const DetectorConfig& config = test_config()) {
    int reads = 0;
    const auto rows = read_recording(name, &reads, config.enabled[static_cast<int>(KnockKind::Finger)]);
    const auto events = replay_rows(rows, config);
    const auto counts = tally(events);
    // Explain mode only records verdicts, so it finds the same actions.
    const auto explained = replay_rows(rows, config, true, std::getenv("KNOCKTHRU_TEST_VERBOSE") != nullptr);
    check(std::equal(events.begin(), events.end(), explained.begin(), explained.end(),
              [](const KnockEvent& a, const KnockEvent& b) {
                  return a.t == b.t && a.kind == b.kind && a.count == b.count;
              }),
        name + ": explain mode finds the same actions");
    std::cout << "  " << name << " (" << rows.size() << " samples, " << reads << " reads):";
    for (const auto& [key, value] : counts) std::cout << " " << key << "=" << value;
    std::cout << "\n";
    return counts;
}

int total(const std::map<std::string, int>& counts) {
    int sum = 0;
    for (const auto& entry : counts) sum += entry.second;
    return sum;
}

// Live session with a known routine: 4 each of together, surface, and headset
// doubles, then 4 each of the same triples, about 1.5 to 2 s apart. Each entry
// is when a sequence starts. An action must end within 1 s of that start.
// Returns how many actions were right and how many wrong.
std::pair<int, int> mixed_score(const DetectorConfig& config, bool verbose) {
    struct Expected {
        double start;
        KnockKind kind;
        int count;
    };
    std::vector<Expected> expected;
    const auto add = [&](KnockKind kind, int count, std::initializer_list<double> starts) {
        for (const double start : starts) expected.push_back({start, kind, count});
    };
    add(KnockKind::Together, 2, {6.5, 9.2, 11.1, 12.75});
    add(KnockKind::Surface, 2, {14.8, 17.1, 18.8, 20.5});
    add(KnockKind::Headset, 2, {22.1, 24.1, 26.1, 27.75});
    add(KnockKind::Together, 3, {29.7, 31.3, 33.2, 34.85});
    add(KnockKind::Surface, 3, {36.9, 39.5, 41.4, 43.5});
    add(KnockKind::Headset, 3, {45.45, 47.9, 49.9, 51.65});

    int right = 0, wrong = 0;
    for (const auto& event : replay_events("mixed", config)) {
        const Expected* match = nullptr;
        for (const auto& e : expected)
            if (event.t >= e.start && event.t <= e.start + 1.0) match = &e;
        const bool ok = match && match->kind == event.kind && match->count == event.count;
        ok ? ++right : ++wrong;
        if (verbose && (!ok || std::getenv("KNOCKTHRU_TEST_VERBOSE")))
            std::cout << "    " << (ok ? "right" : "WRONG") << " " << event.t << " " << to_string(event.kind)
                      << "x" << event.count << "\n";
    }
    return {right, wrong};
}

void mixed_test() {
    const auto [right, wrong] = mixed_score(test_config(), true);
    std::cout << "  mixed: " << right << " of 24 right, " << wrong << " wrong\n";
    check(wrong == 0, "mixed: no wrong actions");
    check(right >= 20, "mixed: at least 20 of 24 right");
}

// The finger recordings: finger taps with a finger or knuckles on the side of the headset, controllers on the
// table, read every 3 ms as the app does with finger taps on. The least doubles each must give, and nothing
// else, are the bars at the end of its comment.
void finger_replay_tests() {
    std::cout << "finger taps\n";
    auto config = test_config();
    config.enabled[static_cast<int>(KnockKind::Finger)] = true;
    auto off = config;
    off.enabled[static_cast<int>(KnockKind::Finger)] = false;
    const auto only_doubles = [](const std::string& what, std::map<std::string, int> counts, int least) {
        const auto doubles = counts.count("fingerx2") ? counts.at("fingerx2") : 0;
        check(least ? doubles >= least && doubles == total(counts) : total(counts) == 0,
            least ? what + ": at least " + std::to_string(least)
                    + " finger doubles, nothing else: " + std::to_string(doubles)
                  : what + ": no actions, got " + std::to_string(total(counts)));
    };
    // The pose thread reads every 1 ms for 0.5 s after a controller moves, so a tap must judge the same at 1
    // ms: every 1 ms poll, as recorded. It also keeps its own schedule, a late wake included. `least` 0 means
    // no actions.
    const auto other_reads = [&](const std::string& name, int least) {
        const auto rows = load(recording_path(name));
        only_doubles(name + " read every 1 ms", tally(replay_rows(rows, config)), least);
        only_doubles(name + " on the pose thread's schedule, every 7th wake 1 ms late",
            tally(replay_rows(as_read_on_schedule(rows), config)), least);
    };
    // finger: 21 doubles, left side then right. finger-soft: 23, the softest that should still count.
    // finger-soft2 and finger-soft3: 20 each, made later and not tuned on, finger-soft3 the lightest, from
    // 3.45 m/s^2. finger-sway: 30 while walking and turning, the head moving at up to 0.55 m/s at each tap.
    for (const auto& [name, least] : {std::pair{"finger", 19}, {"finger-soft", 20}, {"finger-soft2", 17},
             {"finger-soft3", 17}, {"finger-sway", 27}}) {
        only_doubles(name, replay(name, config), least);
        other_reads(name, least);
    }
    auto controllers_off = load(recording_path("finger"));
    controllers_off.erase(std::remove_if(controllers_off.begin(), controllers_off.end(),
                              [](const Row& row) { return row.device != Device::Hmd; }),
        controllers_off.end());
    only_doubles("finger without controllers",
        tally(replay_rows(as_read(controllers_off, nullptr, true), config)), 19);
    // 12 doubles and 12 triples, alternating, so a miscounted set breaks the pattern.
    replay("finger-mixed", config); // the only finger triples through the explain mode check
    const auto sets = replay_events("finger-mixed", config);
    bool alternating = sets.size() >= 20;
    for (std::size_t i = 0; i < sets.size(); ++i)
        alternating = alternating && sets[i].kind == KnockKind::Finger && sets[i].count == (i % 2 ? 3 : 2);
    check(
        alternating, "finger-mixed: every set found in order, doubles and triples alternating, at least 20");
    for (const auto* name :
        {"finger-noise", "finger-handling", "finger-handling2", "finger-idle", "finger-remove"}) {
        check(total(replay(name, config)) == 0, std::string(name) + ": no actions with finger on");
        check(total(replay(name, off)) == 0, std::string(name) + ": no actions with finger off");
        other_reads(name, 0);
    }
    // A stray finger tap next to a controller knock would spoil its set, so the controller recordings keep
    // their bars with finger on.
    for (const auto& [name, least] : {std::pair{"fast", 12}, {"together", 18}, {"surface", 16},
             {"headset", 15}, {"leg", 14}, {"leg-doubles", 23}}) {
        const auto counts = replay(name, config);
        check(total(counts) >= least && counts.count("fingerx2") + counts.count("fingerx3") == 0,
            std::string(name) + ": at least " + std::to_string(least)
                + " actions and no finger ones with finger on");
    }
    for (const auto* name : {"play", "noise", "straps"})
        check(total(replay(name, config)) == 0, std::string(name) + ": no actions with finger on");
    const auto [right, wrong] = mixed_score(config, true);
    check(wrong == 0 && right >= 20, "mixed: at least 20 right and no wrong actions with finger on");
}

// The wearer knocked in pairs for all 45 s of each knock recording, about 20
// pairs per file. The bars sit just under what the Python prototype found.
void replay_tests() {
    std::cout << "recordings\n";
    // Fast together doubles, 89 to 168 ms apart, about 20 pairs in 30 s.
    auto fast = replay("fast");
    check(fast["togetherx2"] >= 12 && total(fast) == fast["togetherx2"],
        "fast: at least 12 together doubles, nothing else");
    auto together = replay("together");
    check(together["togetherx2"] >= 18, "together: at least 18 together doubles");
    auto surface = replay("surface");
    check(surface["surfacex2"] >= 16, "surface: at least 16 surface doubles");
    auto headset = replay("headset");
    check(headset["headsetx2"] >= 15, "headset: at least 15 headset doubles");
    // Doubles and triples knocked on a leg with each hand, headset worn. At
    // surface_speed_before 1.8 most right-hand knocks were lost, giving 9 actions.
    auto leg = replay("leg");
    check(leg["surfacex2"] + leg["surfacex3"] >= 14 && total(leg) == leg["surfacex2"] + leg["surfacex3"],
        "leg: at least 14 surface actions, nothing else");
    // About 40 doubles knocked on a leg, a few seconds apart, mostly with the
    // right hand. At same_spot 0.03, 20 counted.
    auto leg_doubles = replay("leg-doubles");
    check(leg_doubles["surfacex2"] >= 23 && total(leg_doubles) == leg_doubles["surfacex2"],
        "leg-doubles: at least 23 surface doubles, nothing else");
    check(total(replay("play")) == 0, "play: no actions");
    check(total(replay("noise")) == 0, "noise: no actions");
    // The controllers bumping while the wearer fit the strap on each one, in Into the Radius 2.
    check(total(replay("straps")) == 0, "straps: no actions");
    replay("mixed"); // mixed_score judges its actions. This runs its explain mode check.
    mixed_test();
    finger_replay_tests();
}

// Runs a calibration of `kind` on a recording, as the app would.
Calibrator calibrate(const std::string& name, KnockKind kind) {
    const auto rows = read_recording(name);
    Calibrator calibrator(kind, DetectorConfig{}, 0);
    KnockDetector detector(calibrator.detector_config());
    for (const auto& row : rows) {
        detector.push(row.device, row.t, row.position, row.velocity);
        detector.poll(row.t);
        for (const auto& knock : detector.take_knocks()) calibrator.hear(knock);
        while (calibrator.next(row.t)) {}
    }
    return calibrator;
}

// Counts the knocks a calibration of `kind` would take from a recording.
int calibration_count(const std::string& name, KnockKind kind) {
    const int counted = calibrate(name, kind).count();
    std::cout << "  calibrating " << to_string(kind) << " on " << name << ": " << counted << " counted\n";
    return counted;
}

// Knocks heard in a surface calibration on the Frame, from application.log: t,
// peak, approach speed, and speed before. At 42.44 s and 48.28 s the controller
// spiked as it started a hard swing, 0.09 to 0.14 s before the knock.
void logged_calibration_test() {
    const double heard[][4] = {{38.180, 52, .65, .12}, {38.320, 39, .80, .28}, {38.982, 31, .20, .59},
        {39.261, 40, 1.64, .35}, {39.520, 33, .32, .67}, {39.621, 34, .41, .66}, {39.981, 268, .99, .21},
        {41.084, 381, 1.09, .07}, {42.441, 37, .08, .02}, {42.584, 146, .96, .02}, {44.021, 67, .71, .02},
        {45.442, 90, .52, .03}, {46.985, 331, 1.82, .19}, {48.279, 37, .29, .03}, {48.364, 461, 1.26, .07},
        {49.758, 173, 1.65, .14}, {51.098, 76, .66, .05}};
    Calibrator calibrator(KnockKind::Surface, DetectorConfig{}, 38);
    for (const auto& h : heard) {
        Knock knock{h[0], KnockKind::Surface, 2, {0, 0, 0}, h[1], h[3], h[2]};
        while (calibrator.next(knock.t)) {}
        calibrator.hear(knock);
    }
    while (calibrator.next(60)) {}
    const auto& peaks = calibrator.peaks();
    const auto has = [&](double peak) { return std::find(peaks.begin(), peaks.end(), peak) != peaks.end(); };
    check(has(146) && has(461) && !has(37), "logged: hard knocks count, not the swing starts before them");
    check(!has(31), "logged: a slow hand movement does not count");
}

// Calibrates each kind on its recording, applies the result, and replays
// every recording with it. Calibration must not add false or wrong actions,
// and must keep about as many real doubles as the defaults.
void calibrated_replay_tests() {
    std::cout << "calibrated detection\n";
    for (const auto kind : {KnockKind::Together, KnockKind::Surface, KnockKind::Headset}) {
        const auto name = std::string(to_string(kind));
        Calibration calibration;
        calibration[kind] = calibrate(name, kind).result();
        DetectorConfig config;
        apply_calibration(calibration, config);
        int doubles = 0;
        for (const auto& event : replay_events(name, config))
            doubles += event.kind == kind && event.count == 2;
        const auto false_actions =
            replay_events("play", config).size() + replay_events("noise", config).size();
        const auto [right, wrong] = mixed_score(config, false);
        std::cout << "  " << name << ": spike " << calibration[kind]->peak << ", approach "
                  << calibration[kind]->approach << ", " << doubles << " doubles, mixed " << right
                  << " right " << wrong << " wrong\n";
        check(false_actions == 0, name + " calibrated: no actions in play and noise");
        check(wrong == 0, name + " calibrated: no wrong actions in mixed");
        const int least = kind == KnockKind::Surface ? 17 : 19;
        check(doubles >= least, name + " calibrated: at least " + std::to_string(least) + " doubles");
    }
    // The calibration that let the strap bumps through. Its soft together knocks
    // peaked as low as 20 m/s^2, under the together floor.
    Calibration soft;
    soft[KnockKind::Together] = KindCalibration{20, 0.203, {}, {}};
    soft[KnockKind::Surface] = KindCalibration{59.8, 0.249, {}, {}};
    soft[KnockKind::Headset] = KindCalibration{25.0, 0.154, {}, {}};
    DetectorConfig config;
    apply_calibration(soft, config);
    check(config.confirmed_peak == Calibrator::floor(KnockKind::Together),
        "soft calibration: together floor applies");
    check(replay_events("straps", config).empty(), "soft calibration: no actions in straps");
}

// Calibration lowers the thresholds, so waving the controllers must not count.
// The knock recordings are doubles, so one knock of each pair counts.
void calibration_tests() {
    std::cout << "calibration\n";
    logged_calibration_test();
    int noise = 0;
    for (const auto* name : {"play", "noise"})
        for (int k = 0; k < 3; ++k) noise += calibration_count(name, static_cast<KnockKind>(k));
    check(noise == 0, "play and noise: no knocks counted in 90 s");
    check(calibration_count("together", KnockKind::Together) >= 10, "together: 10 knocks counted");
    check(calibration_count("surface", KnockKind::Surface) >= 10, "surface: 10 knocks counted");
    check(calibration_count("headset", KnockKind::Headset) >= 10, "headset: 10 knocks counted");
}

} // namespace

// With file arguments, replays each recording, such as a knockthru-knocks.csv.gz
// from a bug report, and prints every knock and action instead of testing.
// KNOCKTHRU_TEST_SET applies the reporter's calibrated thresholds.
int main(int argc, char** argv) {
    if (argc > 1) {
        setenv("KNOCKTHRU_TEST_VERBOSE", "1", 1);
        for (int i = 1; i < argc; ++i) replay(argv[i]);
        return 0;
    }
    synthetic_tests();
    synthetic_finger_tests();
    moving_after_test();
    slow_read_finger_test();
    pose_rate_tests();
    headset_idle_test();
    replay_tests();
    calibration_tests();
    calibrated_replay_tests();
    return finish();
}
