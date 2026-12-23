// Detector tests: synthetic sequences, then replays of the Steam Frame
// recordings in tests/data/.
#include "check.hpp"
#include "calibrator.hpp"
#include "config.hpp"
#include "knock_detector.hpp"
#include "pose_csv.hpp"
#include "pose_rate.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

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

// The app polls every 20 ms, or 100 ms without controllers, and later when it stalls. The gap between knocks
// decides which ones belong together, not when the poll came.
void poll_interval_test() {
    for (const int every_ms : {1, 20, 100, 400}) {
        KnockDetector detector;
        std::vector<KnockEvent> events;
        for (int ms = 0; ms < 3000; ++ms) {
            const double t = ms / 1000.0;
            double speed = 0;
            for (const double k : {1.0, 1.25, 1.61}) // the third knock comes 360 ms after the second
                if (t > k - 0.06 && t <= k) speed = 0.8;
            detector.push(Device::Right, t, {0.2, 0.8, -0.3}, {0.001 * (ms % 2 ? 1 : -1), -speed, 0});
            if (ms % every_ms == every_ms - 1) drain(detector, t, events);
        }
        check(events.size() == 1 && events[0].count == 2,
            "a knock past max_gap_s stays out of a double, polling every " + std::to_string(every_ms)
                + " ms");
    }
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
    check(!events.empty() && events[0].source == static_cast<int>(Device::Right)
            && action_row(events[0].kind, events[0].finger, events[0].source) == kRightHandRow,
        "a surface double names the hand that knocked, and picks that hand's action row");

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

    // The rebound comes 140 ms after the first knock, and the second knock 95 ms after the rebound.
    DetectorConfig wide_merge;
    wide_merge.merge_s = 0.1;
    events = synthetic({1.0, 1.14, 1.235}, wide_merge);
    check(events.size() == 1 && events[0].count == 2, "a rebound does not hide the knock right after it");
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

// Without finger reads, the pose thread reads the headset every 50 ms with no controller tracked, or every
// 10 ms with still controllers. Two head jolts across those slow reads must not make a finger double, and
// finger knocks once 1 ms reads resume must still count. A 7 ms read stall before the second knock must not
// lose it either, though the sample after the knock, 1 ms later, is the one that counts there.
void slow_read_finger_test() {
    for (const int slow_ms : {50, 10}) {
        DetectorConfig config;
        config.finger = true;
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
            if (ms > 2243 && ms < 2250) continue; // the 7 ms stall before the second knock
            const bool knock = ms == 2000 || ms == 2250;
            push(ms / 1000.0, knock ? 0.12 : 0, knock ? 1.5 : 0);
        }
        check(events.size() == 1 && events[0].finger && events[0].count == 2 && events[0].t >= 2,
            "slow reads every " + std::to_string(slow_ms)
                + " ms: head jolts across them make no finger double, knocks after fast reads resume do");
    }
}

// KNOCKTHRU_TEST_DECIMATE=N keeps every Nth sample of each device, to try a
// slower pose rate. The recordings were sampled every millisecond.
int decimate() {
    const char* value = std::getenv("KNOCKTHRU_TEST_DECIMATE");
    return value ? std::max(1, std::atoi(value)) : 1;
}

// The recording's tracked poses, keeping every decimate()th sample of each device. Parsing takes longer than
// a replay, so each file is read once.
const std::vector<PoseSample>& load(const std::string& path) {
    static std::map<std::string, std::vector<PoseSample>> loaded;
    const auto [entry, fresh] = loaded.try_emplace(path);
    auto& rows = entry->second;
    if (!fresh) return rows;
    const int every = decimate();
    std::map<Device, int> seen;
    for (const auto& sample : read_recording_file(path))
        if (seen[sample.device]++ % every == 0) rows.push_back(sample);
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
std::vector<PoseSample> as_read(
    const std::vector<PoseSample>& rows, int* reads = nullptr, bool finger = false) {
    auto rate = test_rate();
    if (rate) rate->finger = finger;
    std::array<std::optional<PoseSample>, 3> latest;
    std::vector<PoseSample> out;
    double next = -1e9;
    int count = 0;
    for (std::size_t i = 0; i < rows.size();) {
        const double t = rows[i].t;
        for (; i < rows.size() && rows[i].t == t; ++i) latest[static_cast<int>(rows[i].device)] = rows[i];
        // Reads land about 1 ms apart, a little early or late. Half a fast step
        // of slack keeps the fast rate reading every row.
        if (rate && t < next - 0.0005) continue;
        int controllers = 0;
        double fastest = 0;
        for (const auto& row : latest) {
            if (!row) continue;
            out.push_back({row->device, t, row->position, row->velocity, row->angular});
            if (row->device == Device::Hmd) continue;
            ++controllers;
            const auto& v = row->velocity;
            fastest = std::max(fastest, std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
        }
        if (rate) next = t + std::chrono::duration<double>(rate->next(t, controllers, fastest)).count();
        ++count;
    }
    if (reads) *reads = count;
    return out;
}

// Returns the rows the pose thread would push with finger knocks on, wake by wake, timed by PoseRate::after
// as PoseThread does. Every 7th finger wake is 1 ms late. A late 1 ms wake would read twice at one time, so
// those stay on time.
std::vector<PoseSample> as_read_on_schedule(const std::vector<PoseSample>& rows) {
    PoseRate rate;
    rate.finger = true;
    std::array<std::optional<PoseSample>, 3> latest;
    std::vector<PoseSample> out;
    using Seconds = std::chrono::duration<double>;
    Seconds due(rows.front().t);
    std::chrono::milliseconds step{0};
    std::size_t i = 0;
    for (int wakes = 0;; ++wakes) {
        const double t = due.count() + (wakes % 7 == 6 && step == rate.finger_fast ? 0.001 : 0);
        if (t > rows.back().t) return out;
        for (; i < rows.size() && rows[i].t <= t; ++i) latest[static_cast<int>(rows[i].device)] = rows[i];
        int controllers = 0;
        double fastest = 0;
        for (const auto& row : latest) {
            if (!row) continue;
            out.push_back({row->device, t, row->position, row->velocity, row->angular});
            if (row->device == Device::Hmd) continue;
            ++controllers;
            fastest = std::max(fastest, norm(row->velocity));
        }
        step = rate.next(t, controllers, fastest);
        due = rate.after(due, Seconds(t), step);
    }
}

// The headset alone reads at the idle rate. Once a controller turns on, the
// next read sees it, and a double half a second later counts.
void pose_rate_tests() {
    std::cout << "pose rate\n";
    std::vector<PoseSample> rows;
    for (int ms = 0; ms < 3000; ++ms) {
        const double t = ms / 1000.0;
        const double jitter = 0.001 * (ms % 2 ? 1 : -1);
        rows.push_back({Device::Hmd, t, {0, 1.6, 0}, {0, jitter, 0}});
        if (ms < 1000 || ms % 4) continue;
        double speed = 0;
        for (const double k : {1.5, 1.75})
            if (t > k - 0.06 && t <= k) speed = 0.8;
        // Controllers update about every 4 ms. Each update jitters a little,
        // so every one counts as a new measurement.
        const double controller_jitter = 0.001 * (ms / 4 % 2 ? 1 : -1);
        rows.push_back({Device::Right, t, {0.2, 0.8, -0.3}, {controller_jitter, -speed, 0}});
    }
    const auto read = as_read(rows);
    const auto first_controller = std::find_if(
        read.begin(), read.end(), [](const PoseSample& row) { return row.device == Device::Right; });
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
    const auto reads_between = [](const std::vector<PoseSample>& rows_read, double from, double to) {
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
        "with finger knocks on, the headset alone reads at 333 Hz");
    check(reads_between(finger_read, 1.05, 1.4) >= 110 && reads_between(finger_read, 1.05, 1.4) <= 120,
        "with finger knocks on, a still controller reads at 333 Hz");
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
        // finger=1 turns finger knocks on, which are off by default.
        if (item.substr(0, eq) == "finger" && eq != std::string::npos) {
            config.finger = std::stod(item.substr(eq + 1)) != 0;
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

// A name in tests/data, or a path to any .csv.gz recording.
std::string recording_path(const std::string& name) {
    const bool path = name.find('/') != std::string::npos || name.find(".csv") != std::string::npos;
    return path ? name : std::string(KNOCKTHRU_TEST_DATA) + "/" + name + ".csv.gz";
}

// The rows the pose thread would push for a recording, at the finger rate if `finger`.
std::vector<PoseSample> read_recording(const std::string& name, int* reads = nullptr, bool finger = false) {
    return as_read(load(recording_path(name)), reads, finger);
}

// Feeds rows to a detector, with explain mode on if `explain`. `verbose` prints every knock, spike, sequence,
// and action as it goes, and needs explain mode for the spikes and sequences.
std::vector<KnockEvent> replay_rows(const std::vector<PoseSample>& rows, const DetectorConfig& config,
    bool explain = false, bool verbose = false) {
    KnockDetector detector(config);
    detector.set_explain(explain);
    std::vector<KnockEvent> events;
    for (const auto& row : rows) {
        detector.push(row.device, row.t, row.position, row.velocity, row.angular);
        const auto event = detector.poll(row.t);
        if (verbose) {
            for (const auto& knock : detector.take_knocks())
                std::cout << "    knock " << knock.t << " " << to_string(knock.kind, knock.finger)
                          << " source " << knock.source << " peak " << knock.peak << "\n";
            for (const auto& c : detector.take_candidates())
                std::cout << "    spike " << c.knock.t << " " << to_string(c.knock.kind, c.knock.finger)
                          << " source " << c.knock.source << " peak " << c.knock.peak << " of " << c.threshold
                          << ": " << to_string(c.verdict) << "\n";
            for (const auto& sequence : detector.take_sequences())
                std::cout << "    sequence of " << sequence.knocks.size() << ": "
                          << to_string(sequence.verdict) << "\n";
            if (event)
                std::cout << "    " << event->t << " " << to_string(event->kind, event->finger) << "x"
                          << event->count << "\n";
        }
        if (event) events.push_back(*event);
    }
    if (!rows.empty())
        if (auto event = detector.poll(rows.back().t + 1)) events.push_back(*event);
    return events;
}

// Reads at the finger rate when `config` has finger knocks on, as the app does.
std::vector<KnockEvent> replay_events(const std::string& name, const DetectorConfig& config) {
    return replay_rows(read_recording(name, nullptr, config.finger), config);
}

std::map<std::string, int> tally(const std::vector<KnockEvent>& events) {
    std::map<std::string, int> counts;
    for (const auto& event : events)
        ++counts[std::string(to_string(event.kind, event.finger)) + "x" + std::to_string(event.count)];
    return counts;
}

std::map<std::string, int> replay(const std::string& name, const DetectorConfig& config = test_config()) {
    int reads = 0;
    const auto rows = read_recording(name, &reads, config.finger);
    const auto events = replay_rows(rows, config);
    const auto counts = tally(events);
    // Explain mode only records verdicts, so it finds the same actions.
    const auto explained = replay_rows(rows, config, true, std::getenv("KNOCKTHRU_TEST_VERBOSE") != nullptr);
    check(std::equal(events.begin(), events.end(), explained.begin(), explained.end(),
              [](const KnockEvent& a, const KnockEvent& b) {
                  return a.t == b.t && a.kind == b.kind && a.count == b.count && a.finger == b.finger;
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
        const bool ok = match && match->kind == event.kind && match->count == event.count && !event.finger;
        ok ? ++right : ++wrong;
        if (verbose && (!ok || std::getenv("KNOCKTHRU_TEST_VERBOSE")))
            std::cout << "    " << (ok ? "right" : "WRONG") << " " << event.t << " "
                      << to_string(event.kind, event.finger) << "x" << event.count << "\n";
    }
    return {right, wrong};
}

void mixed_test() {
    const auto [right, wrong] = mixed_score(test_config(), true);
    std::cout << "  mixed: " << right << " of 24 right, " << wrong << " wrong\n";
    check(wrong == 0, "mixed: no wrong actions");
    check(right >= 20, "mixed: at least 20 of 24 right");
}

// The finger recordings: finger knocks with a finger or knuckles on the side of the headset, controllers on
// the table, read every 3 ms as the app does with finger knocks on.
void finger_replay_tests() {
    std::cout << "finger knocks\n";
    auto config = test_config();
    config.finger = true;
    auto off = config;
    off.finger = false;
    // `least` doubles and nothing else, or no actions when `least` is 0.
    const auto only_doubles = [](const std::string& what, std::map<std::string, int> counts, int least) {
        const int doubles = counts["headset (finger)x2"];
        check(least ? doubles >= least && doubles == total(counts) : total(counts) == 0,
            least ? what + ": at least " + std::to_string(least)
                    + " finger doubles, nothing else: " + std::to_string(doubles)
                  : what + ": no actions, got " + std::to_string(total(counts)));
    };
    // The pose thread reads every 1 ms for 0.5 s after a controller moves, so a finger knock must judge the
    // same at 1 ms: every 1 ms poll, as recorded. It also keeps the pose thread's schedule, late wakes
    // included.
    const auto other_reads = [&](const std::string& name, int least) {
        const auto rows = load(recording_path(name));
        only_doubles(name + " read every 1 ms", tally(replay_rows(rows, config)), least);
        only_doubles(name + " on the pose thread's schedule",
            tally(replay_rows(as_read_on_schedule(rows), config)), least);
    };
    // finger: 21 doubles, left side then right. finger-soft: 23, the softest that should still count.
    // finger-soft2 and finger-soft3: 20 each, made later and not tuned on, finger-soft3 the lightest, from
    // 3.45 m/s². finger-sway: 30 while walking and turning, the head moving at up to 0.55 m/s at each knock.
    for (const auto& [name, least] : {std::pair{"finger", 19}, {"finger-soft", 20}, {"finger-soft2", 17},
             {"finger-soft3", 17}, {"finger-sway", 27}}) {
        only_doubles(name, replay(name, config), least);
        other_reads(name, least);
    }
    auto controllers_off = load(recording_path("finger"));
    controllers_off.erase(std::remove_if(controllers_off.begin(), controllers_off.end(),
                              [](const PoseSample& row) { return row.device != Device::Hmd; }),
        controllers_off.end());
    only_doubles("finger without controllers",
        tally(replay_rows(as_read(controllers_off, nullptr, true), config)), 19);
    check(replay_events("finger", off).empty(), "finger: no actions with finger off");
    // Finger knocks have their own switch, so they count with every controller kind off, and controller
    // knocks on the headset stay off.
    auto finger_only = config;
    finger_only.enabled = {false, false, false};
    only_doubles("finger with every controller kind off", replay("finger", finger_only), 19);
    check(total(replay("headset", finger_only)) == 0, "headset: no actions with only finger on");
    // 12 doubles and 12 triples, alternating, so a miscounted set breaks the pattern.
    replay("finger-mixed", config); // the only finger triples through the explain mode check
    const auto sets = replay_events("finger-mixed", config);
    bool alternating = sets.size() >= 20;
    for (std::size_t i = 0; i < sets.size(); ++i)
        alternating = alternating && sets[i].finger && sets[i].count == (i % 2 ? 3 : 2);
    check(
        alternating, "finger-mixed: every set found in order, doubles and triples alternating, at least 20");
    for (const auto* name : {"finger-noise", "finger-handling", "finger-handling2", "finger-idle",
             "finger-remove", "finger-desk", "finger-desk2"}) {
        check(total(replay(name, config)) == 0, std::string(name) + ": no actions with finger on");
        other_reads(name, 0);
    }
    // A stray finger knock next to a controller knock would spoil its set, so the controller recordings keep
    // their bars with finger on.
    for (const auto& [name, least] : {std::pair{"fast", 12}, {"together", 18}, {"surface", 16},
             {"headset", 15}, {"leg", 14}, {"leg-doubles", 23}}) {
        auto counts = replay(name, config);
        check(total(counts) >= least && counts["headset (finger)x2"] + counts["headset (finger)x3"] == 0,
            std::string(name) + ": at least " + std::to_string(least)
                + " actions and no finger ones with finger on");
    }
    for (const auto* name : {"play", "noise", "straps"})
        check(total(replay(name, config)) == 0, std::string(name) + ": no actions with finger on");
    const auto [right, wrong] = mixed_score(config, true);
    std::cout << "  mixed with finger on: " << right << " of 24 right, " << wrong << " wrong\n";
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

// Runs a calibration of `kind`, or of finger knocks, on a recording, as the app would.
Calibrator calibrate(const std::string& name, KnockKind kind, bool finger = false) {
    const auto rows = read_recording(name, nullptr, finger);
    Calibrator calibrator(kind, finger, DetectorConfig{}, 0);
    KnockDetector detector(calibrator.detector_config());
    for (const auto& row : rows) {
        detector.push(row.device, row.t, row.position, row.velocity, row.angular);
        detector.poll(row.t);
        for (const auto& knock : detector.take_knocks()) calibrator.hear(knock);
        while (calibrator.next(row.t)) {}
    }
    return calibrator;
}

// Counts the knocks a calibration of `kind`, or of finger knocks, would take from a recording.
int calibration_count(const std::string& name, KnockKind kind, bool finger = false) {
    const int counted = calibrate(name, kind, finger).count();
    std::cout << "  calibrating " << to_string(kind, finger) << " on " << name << ": " << counted
              << " counted\n";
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
    Calibrator calibrator(KnockKind::Surface, false, DetectorConfig{}, 38);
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

// The thresholds come from the weakest spike and the second slowest approach, and the try step uses them.
void calibration_result_test() {
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    const auto surface = [](double weakest) {
        Calibrator calibrator(KnockKind::Surface, false, DetectorConfig{}, 0);
        for (int i = 0; i < Calibrator::kWanted; ++i) {
            const double t = 5 + 2 * i;
            calibrator.hear({t, KnockKind::Surface, 1, {0, 0, 0}, weakest + 10 * i, 0, 0.4 + 0.2 * i});
            while (calibrator.next(t + 1)) {}
        }
        return calibrator;
    };
    const auto calibrator = surface(100);
    const auto result = calibrator.result();
    check(calibrator.done(), "calibration result: 10 knocks finish it");
    check(near(result.peak, 60), "calibration result: 0.6 of the weakest spike");
    check(near(result.approach, 0.33), "calibration result: 0.55 of the second slowest approach");
    check(near(surface(60).result().peak, Calibrator::floor(KnockKind::Surface)),
        "calibration result: soft knocks give the floor");
    check(near(surface(400).result().peak, 150), "calibration result: hard knocks give at most 150");
    check(near(calibrator.seconds_left(30), 60) && calibrator.seconds_left(100) == 0,
        "calibration result: counts down from 90 s to 0");

    DetectorConfig base;
    base.enabled = {false, false, false};
    base.finger = true;
    const auto trial = calibrator.trial_config(base);
    check(near(trial.controller_peak, result.peak)
            && near(trial.min_approach[static_cast<int>(KnockKind::Surface)], result.approach),
        "try step: uses the new thresholds");
    check(trial.enabled == std::array{true, true, true} && !trial.finger,
        "try step: hears every kind of controller knock");
}

// Calibrates finger knocks on each finger recording and replays it, then checks the finger floor, the
// lowest spike a calibration can set, on the recordings without finger knocks.
void calibrated_finger_tests() {
    for (const auto& [name, least] : {std::pair{"finger", 19}, {"finger-soft", 20}, {"finger-soft2", 17},
             {"finger-soft3", 17}, {"finger-sway", 27}}) {
        Calibration calibration;
        calibration.finger = calibrate(name, KnockKind::Headset, true).result();
        DetectorConfig config;
        config.finger = true;
        apply_calibration(calibration, config);
        auto counts = replay(name, config);
        const int doubles = counts["headset (finger)x2"];
        std::cout << "  " << name << ": spike " << config.finger_peak << ", " << doubles << " doubles\n";
        check(doubles >= least && doubles == total(counts),
            std::string(name) + " calibrated: at least " + std::to_string(least)
                + " finger doubles, nothing else");
    }
    Calibration lowest;
    lowest.finger = KindCalibration{1, 0, {}, {}};
    DetectorConfig config;
    config.finger = true;
    apply_calibration(lowest, config);
    check(config.finger_peak == Calibrator::floor(KnockKind::Headset, true),
        "finger calibration: floor applies");
    for (const auto* name : {"finger-noise", "finger-handling", "finger-handling2", "finger-idle",
             "finger-remove", "finger-desk", "finger-desk2", "play", "noise", "straps"})
        check(total(replay(name, config)) == 0, std::string(name) + ": no actions at the finger floor");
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
    // One hand often holds still while the other comes in, and either can spike first.
    DetectorConfig fast_approach;
    fast_approach.min_approach[static_cast<int>(KnockKind::Together)] = 0.5;
    for (const auto* name : {"together", "fast", "mixed"})
        check(replay_events(name, fast_approach).size() == replay_events(name, {}).size(),
            std::string(name) + ": a still hand spiking first keeps the approach");
    calibrated_finger_tests();
}

// Finger calibration records at a lower spike than finger_peak. It counts 10 on each finger recording,
// and none when the headset sits still or the controllers move. Handling or taking off the headset can
// still give spikes that count, so the finger floor keeps any calibration from those safe.
void finger_calibration_tests() {
    for (const auto* name : {"finger", "finger-soft", "finger-soft2", "finger-soft3", "finger-sway"})
        check(calibration_count(name, KnockKind::Headset, true) >= 10,
            std::string(name) + ": 10 knocks counted");
    int noise = 0;
    for (const auto* name :
        {"finger-noise", "finger-idle", "finger-desk2", "headset", "play", "noise", "straps"})
        noise += calibration_count(name, KnockKind::Headset, true);
    check(noise == 0, "finger calibration: no knocks counted without finger knocks");
}

// Calibration lowers the thresholds, so waving the controllers must not count.
// The knock recordings are doubles, so one knock of each pair counts.
void calibration_tests() {
    std::cout << "calibration\n";
    logged_calibration_test();
    calibration_result_test();
    int noise = 0;
    for (const auto* name : {"play", "noise"})
        for (int k = 0; k < 3; ++k) noise += calibration_count(name, static_cast<KnockKind>(k));
    check(noise == 0, "play and noise: no knocks counted in 90 s");
    check(calibration_count("together", KnockKind::Together) >= 10, "together: 10 knocks counted");
    check(calibration_count("surface", KnockKind::Surface) >= 10, "surface: 10 knocks counted");
    check(calibration_count("headset", KnockKind::Headset) >= 10, "headset: 10 knocks counted");
    finger_calibration_tests();
}

// A knock recording for a bug report reads back as it was written.
void recording_format_test() {
    const auto path = std::filesystem::temp_directory_path()
        / ("knockthru-detector-test-" + std::to_string(getpid()) + ".csv");
    const std::vector<PoseSample> written{{Device::Hmd, 0.25, {1, 2, 3}, {4, 5, 6}, {7, 8, 9}},
        {Device::Left, 0.5, {-1, -2, -3}, {-4, -5, -6}, {-7, -8, -9}},
        {Device::Right, 0.75, {0.5, 1.5, 2.5}, {3.5, 4.5, 5.5}, {6.5, 7.5, 8.5}}};
    std::ofstream out(path);
    out << kCsvHeader;
    for (const auto& s : written) write_csv_row(out, s.t, s.device, s.position, s.velocity, s.angular);
    out.close();
    check(std::system(("gzip -f '" + path.string() + "'").c_str()) == 0, "recording: gzip runs");
    const auto read = read_recording_file(path.string() + ".gz");
    std::filesystem::remove(path.string() + ".gz");
    check(std::equal(read.begin(), read.end(), written.begin(), written.end(),
              [](const PoseSample& a, const PoseSample& b) {
                  return a.device == b.device && a.t == b.t && a.position == b.position
                      && a.velocity == b.velocity && a.angular == b.angular;
              }),
        "recording: every row reads back as written");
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
    recording_format_test();
    synthetic_tests();
    poll_interval_test();
    moving_after_test();
    slow_read_finger_test();
    pose_rate_tests();
    headset_idle_test();
    replay_tests();
    calibration_tests();
    calibrated_replay_tests();
    return finish();
}
