// Writes the dashboard panel and the debug view in sample states to PNG files.
// Usage: panel_preview OUTPUT_DIRECTORY
//        panel_preview --readme OUTPUT_DIRECTORY
//        panel_preview --bench
// The calibration steps also get frame sequences in OUTPUT_DIRECTORY/frames, at 25
// frames a second, to review the animations. The --readme form writes clean states for
// the README images instead. The --bench form prints microseconds per frame for
// the screens the headset redraws most.
#include "debug_view.hpp"
#include "panel.hpp"
#include "report_server.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace knockthru;

// Writes `seconds` of frames, starting at `start`, as NAME-000.png and up.
void frames(Panel& panel, const PanelState& state, const std::filesystem::path& out, const std::string& name,
    double start, double seconds) {
    std::filesystem::create_directories(out / "frames");
    for (int i = 0; i < static_cast<int>(seconds * 25); ++i) {
        std::ostringstream file;
        file << name << "-" << std::setw(3) << std::setfill('0') << i << ".png";
        panel.render(state, std::nullopt, start + i / 25.0).write_png(out / "frames" / file.str());
    }
}

// Writes a frame at `t`, after one at `t` - 0.5 so a new screen has finished rising in.
void shot(Panel& panel, const PanelState& state, double t, const std::filesystem::path& path,
    std::optional<std::pair<float, float>> hover = std::nullopt) {
    panel.render(state, hover, t - 0.5);
    panel.render(state, hover, t).write_png(path);
}

// The centres of the sidebar items.
constexpr std::pair<float, float> kHome{148, 166}, kKnocks{148, 258}, kActions{148, 334}, kGeneral{148, 426},
    kUpdates{148, 502}, kAdvanced{148, 594};

// The Calibrate button on a Knocks row: 0 together, 1 surface, 2 headset, 3 finger.
std::pair<float, float> calibrate_button(int way) { return {947, 200 + way * 152.5f}; }

// Beat Saber running with passthrough off, where most screens start.
PanelState beat_saber_idle() {
    PanelState state;
    state.room_view = false;
    state.opaque = false;
    state.app_key = "steam.app.620980";
    state.app_name = "Beat Saber";
    return state;
}

// The report card's sample link to the page the headset serves.
constexpr const char* kReportUrl = "http://192.168.2.222:39841/5f0c9a2e81d34b7a";

// A quiet baseline with a few knocks, 10 ms per point, like the debug graph's mockup.
std::vector<float> trace(unsigned seed, float scale, const std::vector<std::pair<int, float>>& spikes) {
    std::vector<float> out;
    float v = 3;
    for (int i = 0; i < 1000; ++i) {
        seed = (seed * 9301 + 49297) % 233280;
        v = std::clamp(v + (seed / 233280.0f - 0.5f) * 1.2f, 1.0f, 7.0f);
        out.push_back(v * scale);
    }
    for (const auto& [at, height] : spikes) {
        out[at - 1] += height * 0.2f;
        out[at] = height;
        out[at + 1] = height * 0.35f;
    }
    return out;
}

FeedEntry feed(const std::string& title, const std::string& verdict, const std::string& detail, bool good) {
    return {0, title, verdict, detail, good};
}

// The debug view's three tabs, one PNG each, and the Live tab while a controller swings fast.
void debug_view(const std::filesystem::path& out, const PanelState& idle) {
    Panel panel(KNOCKTHRU_FONTS);
    DebugView view;
    view.accel = {trace(3, 0.6f, {{540, 34}}), trace(1, 1, {{120, 91}, {144, 84}, {440, 52}, {620, 91}}),
        trace(7, 1, {{260, 71}, {760, 71}})};
    view.set_knocks = 2;
    view.last = feed("Right controller", "Too light", "52 m/s² (min 60)", false);
    view.recent = {feed("Surface knock twice", "Passthrough", "", true),
        feed("Right controller", "Kept moving", "0.83 m/s after (max 0.55)", false),
        feed("Together knock twice", "Too soon", "0.4 s after the last set (min 0.8)", false)};

    AppConfig saved;
    saved.detector_sources = {{"controller_peak", Source::Calibration}, {"max_speed_after", Source::User}};
    DetectorConfig live = saved.detector;
    live.controller_peak = 60;
    live.confirmed_peak = 34;
    view.tunables = tunables(live, saved);

    view.status = {{"Game", "Half-Life: Alyx", "", false}, {"Passthrough", "On", "", false},
        {"Debug port", "140 ms", "Switches passthrough", false}, {"Pose rate", "1000/s", "", false},
        {"CPU", "2.3%", "", false}, {"Battery", "Plugged in", "", false}};

    PanelState state = idle;
    state.debug = &view;
    const auto click = [&](float x, float y) {
        panel.render(state);
        panel.click(x, y);
    };
    click(kAdvanced.first, kAdvanced.second);
    panel.render(state).write_png(out / "debug-warning.png");
    click(900, 441); // Don't remind me
    panel.render(state).write_png(out / "debug-warning-remind.png");
    click(812, 551); // Open
    const std::array<std::pair<float, const char*>, 3> tabs{
        {{780, "live"}, {932, "tuning"}, {1084, "status"}}};
    for (const auto& [x, name] : tabs) {
        click(x, 68);
        panel.render(state).write_png(out / (std::string("debug-") + name + ".png"));
    }
    click(932, 68);
    click(700, 554); // All settings
    panel.render(state).write_png(out / "debug-tuning-all.png");
    click(1051, 554); // Next
    panel.render(state).write_png(out / "debug-tuning-all-2.png");
    view.tunables = tunables(saved.detector, saved);
    panel.render(state).write_png(out / "debug-tuning-saved.png");
    click(1022, 677); // Restore defaults
    panel.render(state).write_png(out / "debug-restore.png");
    click(388, 496); // Cancel

    // A fast swing: the right controller passes the 100 m/s² full scale for 0.5 s, and one bucket is not a
    // number. The left trace has a run of off-scale buckets and an infinite one.
    view.tunables = tunables(live, saved);
    click(780, 68);
    auto& right = view.accel[static_cast<int>(Device::Right)];
    for (int i = 0; i < 50; ++i) right[700 + i] = 60 + 340 * std::sin(i * 3.14159f / 49);
    right[760] = std::nanf("");
    auto& left = view.accel[static_cast<int>(Device::Left)];
    left[820] = left[821] = 450;
    left[822] = INFINITY;
    left[823] = 180;
    panel.render(state, std::make_pair(100.0f, 68.0f)).write_png(out / "debug-live-swing.png");
}

// Walks through the calibration steps, as clicks and the app would.
void calibration(const std::filesystem::path& out, const PanelState& idle) {
    Panel panel(KNOCKTHRU_FONTS);
    panel.render(idle, std::nullopt, 10);
    panel.click(kKnocks.first, kKnocks.second);
    panel.render(idle, std::nullopt, 10.2);
    panel.click(calibrate_button(1).first, calibrate_button(1).second);
    shot(panel, idle, 30.6, out / "calibrate-2-learn.png");
    frames(panel, idle, out, "learn", 40, 2);

    PanelState state = idle;
    state.message.clear();
    CalibrationView view;
    view.kind = KnockKind::Surface;
    view.peaks = {92, 118, 76};
    view.speeds = {1.1, 1.5, 0.8};
    view.counted_t = 50;
    view.knocked_t = 49.7;
    view.seconds_left = 74;
    state.calibration = view;
    shot(panel, state, 50.6, out / "calibrate-3-record.png");
    frames(panel, state, out, "record", 50, 1.2);
    state.calibration->ignored = KnockKind::Together;
    state.calibration->ignored_t = 51.5;
    shot(panel, state, 51.8, out / "calibrate-3-record-hint.png");
    // The get-ready ring after Start, with a knock that came too soon.
    PanelState ready = state;
    ready.calibration->peaks.clear();
    ready.calibration->speeds.clear();
    ready.calibration->started_t = 55;
    ready.calibration->too_soon_t = 55.8;
    shot(panel, ready, 56.2, out / "calibrate-3-record-ready.png");

    // Robin's surface calibration on the Frame, 2026-10-15, with its one too-light knock raised to 64.
    view.peaks = {80, 401, 115, 342, 446, 91, 57, 234, 64, 147};
    view.speeds = {1.21, 0.85, 0.71, 0.81, 0.62, 0.77, 0.63, 0.53, 0.72, 1.71};
    view.phase = CalibrationView::Phase::Trying;
    state.calibration = view;
    shot(panel, state, 70.6, out / "calibrate-4-try.png");
    frames(panel, state, out, "try", 71, 2.6);
    state.calibration->trial_passed = false;
    state.calibration->trial_heard = "you knock thrice with a controller on a surface";
    state.calibration->trial_t = 74;
    shot(panel, state, 74.6, out / "calibrate-4-try-miss.png");
    state.calibration->trial_passed = true;
    shot(panel, state, 75.6, out / "calibrate-4-try-pass.png");
    state.message = "Calibration not saved: Cannot write calibration.json";
    state.message_is_error = true;
    shot(panel, state, 76.6, out / "calibrate-4-try-save-failed.png");
    state.message.clear();
    state.message_is_error = false;

    state.calibration.reset();
    state.calibration_saved = CalibrationTarget{KnockKind::Surface};
    shot(panel, state, 80, out / "calibrate-saved.png");
    state.enabled[static_cast<int>(KnockKind::Surface)] = false;
    shot(panel, state, 81, out / "calibrate-saved-kind-off.png");
    state.enabled[static_cast<int>(KnockKind::Surface)] = true;
    state.paused = true;
    shot(panel, state, 82, out / "calibrate-saved-paused.png");
}

// Finger knock calibration: the Learn screen, recording with a controller knock on the headset ignored,
// a missed try, and the Saved screen with finger knocks off.
void finger_calibration(const std::filesystem::path& out, const PanelState& idle) {
    Panel panel(KNOCKTHRU_FONTS);
    panel.render(idle, std::nullopt, 10);
    panel.click(kKnocks.first, kKnocks.second);
    panel.render(idle, std::nullopt, 10.2);
    panel.click(calibrate_button(3).first, calibrate_button(3).second);
    shot(panel, idle, 30.6, out / "calibrate-finger-2-learn.png");

    PanelState state = idle;
    state.message.clear();
    CalibrationView view;
    view.kind = KnockKind::Headset;
    view.finger = true;
    view.peaks = {9.9, 6.5, 13.0};
    view.speeds = {0, 0, 0};
    view.counted_t = 50;
    view.knocked_t = 49.7;
    view.seconds_left = 74;
    view.ignored = KnockKind::Headset;
    view.ignored_t = 51.5;
    state.calibration = view;
    shot(panel, state, 51.8, out / "calibrate-finger-3-record-hint.png");

    view.peaks = {9.9, 6.5, 13.0, 7.4, 11.2, 8.8, 17.5, 10.1, 7.9, 12.6};
    view.speeds.assign(10, 0);
    view.ignored.reset();
    view.phase = CalibrationView::Phase::Trying;
    view.trial_passed = false;
    view.trial_heard = "you knock thrice with a finger on the headset";
    view.trial_t = 74;
    state.calibration = view;
    shot(panel, state, 74.6, out / "calibrate-finger-4-try-miss.png");

    state.calibration.reset();
    state.calibration_saved = CalibrationTarget{KnockKind::Headset, true};
    state.finger = false;
    shot(panel, state, 81, out / "calibrate-saved-finger-off.png");
}

// The tour's six steps, with the knock and calibrate steps before and after they finish.
void tour(const std::filesystem::path& out, const PanelState& idle) {
    Panel panel(KNOCKTHRU_FONTS);
    PanelState state = idle;
    state.message.clear();
    TourView view;
    state.tour = view;
    shot(panel, state, 10, out / "tour-1-welcome.png");
    state.tour->step = TourView::Step::Kinds;
    state.enabled = {true, true, false};
    shot(panel, state, 20, out / "tour-2-kinds.png");
    state.finger = true;
    shot(panel, state, 21, out / "tour-2-kinds-finger.png");
    state.tour->step = TourView::Step::Calibrate;
    shot(panel, state, 30, out / "tour-3-calibrate.png", std::make_pair(457.0f, 380.0f));
    panel.click(457, 380); // the surface card opens the Learn screen
    shot(panel, state, 32, out / "tour-3-calibrate-learn.png");
    panel.click(110, 68); // Back returns to the tour
    state.tour->calibrated[CalibrationTarget{KnockKind::Surface}.card()] = true;
    shot(panel, state, 34, out / "tour-3-calibrate-saved.png");
    state.finger = false;
    state.tour->step = TourView::Step::Double;
    frames(panel, state, out, "tour-double", 36.4, 2.6); // one 2.6 s loop of the knock card
    shot(panel, state, 40, out / "tour-4-double.png");
    const auto kinds = state.enabled;
    state.enabled = {false, false, false};
    state.finger = true;
    shot(panel, state, 42.12, out / "tour-4-double-finger.png"); // just as the finger lands
    state.enabled = kinds;
    state.finger = false;
    state.tour->double_t = 49;
    state.room_view = true;
    shot(panel, state, 50, out / "tour-4-double-heard.png");
    state.tour->step = TourView::Step::Triple;
    shot(panel, state, 60, out / "tour-5-triple.png");
    frames(panel, state, out, "tour-triple", 62.4, 2.6);
    state.tour->triple_t = 69;
    state.opaque = true;
    shot(panel, state, 70, out / "tour-5-triple-heard.png");
    state.room_view = false;
    shot(panel, state, 70, out / "tour-5-triple-heard-off.png");
    state.room_view = true;
    state.tour->step = TourView::Step::Done;
    shot(panel, state, 80, out / "tour-6-done.png");
    state.tour->step = TourView::Step::Triple;
    panel.render(state, std::nullopt, 89);
    panel.click(788, 692); // Skip opens the confirm card
    shot(panel, state, 90, out / "tour-skip-confirm.png");
    panel.click(388, 496); // Keep going
    state.tour->step = TourView::Step::Kinds;
    state.enabled = {false, false, false};
    state.message = "Settings not saved: Cannot write config.json";
    state.message_is_error = true;
    shot(panel, state, 100, out / "tour-2-kinds-none.png");
}

// Writes 25 frames a second of one screen, numbered on from earlier calls, and moves the clock on.
// It also moves a pointer, which hovers what it rests on, and logs where it is for the README
// script to draw.
struct Recorder {
    using Point = std::pair<float, float>;
    Panel* panel;
    std::filesystem::path dir;
    double t = 100;
    int index = 0;
    Point rest{300, 730}; // hovers nothing on Home, Knocks, or the Saved screen
    std::optional<Point> pointer = rest; // starts and ends the loop at rest
    std::optional<Point> from, bend, to; // a pointer move in progress, along a curve through bend
    double move_t = 0, move_s = 0;
    std::vector<int> cuts; // frames where the clock jumps, to cross-fade
    std::vector<int> clicks; // frames where the pointer clicks
    std::ofstream log{(std::filesystem::create_directories(dir), dir / "pointer.txt")};

    Recorder(Panel* p, std::filesystem::path d) : panel(p), dir(std::move(d)) {}

    void play(const PanelState& state, double seconds) { until(state, t + seconds); }
    void until(const PanelState& state, double end) {
        for (; t < end - 1e-6; t += 1 / 25.0) {
            if (to) {
                // Minimum-jerk timing, as a hand moves: a smooth start and a long settle.
                const float p = std::min(1.0f, static_cast<float>((t - move_t) / move_s));
                const float e = p * p * p * (10 - 15 * p + 6 * p * p);
                const auto at = [&](float a, float b, float c) {
                    return (1 - e) * (1 - e) * a + 2 * (1 - e) * e * b + e * e * c;
                };
                pointer = Point{
                    at(from->first, bend->first, to->first), at(from->second, bend->second, to->second)};
                if (p >= 1) to.reset();
            }
            std::ostringstream file;
            file << std::setw(4) << std::setfill('0') << index++ << ".png";
            panel->render(state, pointer, t).write_png(dir / file.str());
            log << pointer->first << " " << pointer->second << "\n";
        }
    }
    // Moves the pointer to (x, y) along a slight arc. Longer moves take longer, as with a real pointer.
    void aim(float x, float y) {
        const Point start = *pointer;
        from = start;
        to = Point{x, y};
        const float dx = x - start.first, dy = y - start.second, length = std::hypot(dx, dy);
        bend = Point{(start.first + x) / 2 + dy * 0.12f, (start.second + y) / 2 - dx * 0.12f};
        move_t = t;
        move_s = 0.35 + length / 1600;
    }
    void click() {
        clicks.push_back(index);
        panel->click(pointer->first, pointer->second);
    }
    // Moves the pointer back where the loop starts and holds for `seconds`, then writes the
    // marks. The README script cross-fades the last 0.4 s to the first frame.
    void finish(const PanelState& state, double seconds) {
        aim(rest.first, rest.second);
        play(state, seconds);
        std::ofstream marks(dir / "marks.txt");
        marks << "cuts";
        for (int cut : cuts) marks << " " << cut;
        marks << "\nclicks";
        for (int click : clicks) marks << " " << click;
        marks << "\n";
    }
    // The first time after the clock where `phase` seconds into a `loop` long animation comes round.
    double next(double loop, double phase) const {
        return t + std::fmod(phase - std::fmod(t, loop) + 2 * loop, loop);
    }
};

// A surface calibration from Knocks to the Saved screen and back Home, as frames in `dir`.
// Counted knocks land on the contacts of the panel's own knock drawing.
void readme_calibration(const std::filesystem::path& dir) {
    Panel panel(KNOCKTHRU_FONTS);
    PanelState state = beat_saber_idle();
    state.version = "0.2.0";
    Recorder rec{&panel, dir};
    rec.play(state, 0.5);
    rec.aim(kKnocks.first, kKnocks.second);
    rec.play(state, 1.0);
    rec.click();
    rec.play(state, 0.4);
    rec.aim(calibrate_button(1).first, calibrate_button(1).second); // Calibrate on the surface row
    rec.play(state, 1.4);
    rec.click();
    rec.play(state, 1.2);
    rec.aim(1040, 692); // Start, which the app answers by recording
    rec.play(state, 1.0);
    rec.click();

    // Robin's surface calibration on the Frame, 2026-10-15, as in calibration().
    const std::vector<double> peaks{80, 401, 115, 342, 446, 91, 64, 234, 64, 147};
    const std::vector<double> speeds{1.21, 0.85, 0.71, 0.81, 0.62, 0.77, 0.63, 0.53, 0.72, 1.71};
    CalibrationView view;
    view.kind = KnockKind::Surface;
    view.started_t = rec.t - 2.0; // most of the get-ready time skipped
    view.seconds_left = 88;
    state.calibration = view;
    rec.aim(760, 730); // out of the way while knocking
    const auto knock = [&](std::size_t i) {
        auto& v = *state.calibration;
        rec.until(state, rec.next(2.0, 0.5)); // the record screen knocks once every 2 s
        v.peaks.push_back(peaks[i]);
        v.speeds.push_back(speeds[i]);
        v.knocked_t = v.counted_t = rec.t;
        v.seconds_left = 90 - static_cast<int>(rec.t - v.started_t);
    };
    knock(0);
    knock(1);
    rec.play(state, 1.0);
    // Skip ahead to just before the tenth knock, which lands as the cross-fade ends.
    rec.cuts.push_back(rec.index);
    rec.t += 14.6;
    for (std::size_t i = 2; i < 9; ++i)
        state.calibration->peaks.push_back(peaks[i]), state.calibration->speeds.push_back(speeds[i]);
    state.calibration->knocked_t = state.calibration->counted_t = rec.t - 1.6;
    state.calibration->seconds_left = 90 - static_cast<int>(rec.t - state.calibration->started_t);
    knock(9);
    rec.play(state, 0.9);

    state.calibration->phase = CalibrationView::Phase::Trying;
    rec.play(state, 1.0);
    rec.until(state, rec.next(2.6, 1.2)); // the try screen knocks twice every 2.6 s, then waits 0.4 s
    state.calibration->trial_passed = true;
    state.calibration->trial_t = rec.t;
    rec.play(state, 0.5);
    rec.aim(1030, 696); // Save
    rec.play(state, 1.2);
    rec.click();
    state.calibration.reset();
    state.calibration_saved = CalibrationTarget{KnockKind::Surface};
    state.calibrated[CalibrationTarget{KnockKind::Surface}.card()] = true; // as the app notes after a save
    rec.play(state, 0.8);
    rec.aim(1030, 692); // Done on the Saved screen, back to Knocks
    rec.play(state, 1.2);
    rec.click();
    rec.play(state, 0.5);
    rec.aim(kHome.first, kHome.second); // Home, the screen the loop starts on
    rec.play(state, 1.0);
    rec.click();
    rec.play(state, 0.4);
    rec.finish(state, 1.6);
}

// Installing an update from the dot on Updates to the restarted app, as frames in `dir`.
void readme_update(const std::filesystem::path& dir) {
    Panel panel(KNOCKTHRU_FONTS);
    PanelState state = beat_saber_idle();
    state.version = "1.0.0";
    state.update = {UpdateView::Status::Available, "1.1.0", ""};
    state.release_notes = {{"1.0.0", {"First release"}}}; // from assets/whats-new.md
    Recorder rec{&panel, dir};
    rec.play(state, 1.2);
    rec.aim(kUpdates.first, kUpdates.second); // Updates, with its yellow dot
    rec.play(state, 1.1);
    rec.click();
    rec.play(state, 0.6);
    rec.aim(1016, 170); // Install 1.1.0
    rec.play(state, 1.4);
    rec.click();
    state.update.status = UpdateView::Status::Installing;
    for (int i = 0; i <= 60; ++i) { // the download fills the button over 2.4 s
        const float p = i / 60.0f;
        state.update_progress = p * p * (3 - 2 * p);
        rec.play(state, 0.04);
    }
    state.update_progress = 0;
    state.update.status = UpdateView::Status::Installed;
    rec.play(state, 1.2);
    rec.click(); // Restart, where Install was
    state.update.status = UpdateView::Status::Restarting;
    rec.play(state, 1.2);
    // KnockThru restarts from the new files. Its panel opens on the main screen with the update card.
    rec.cuts.push_back(rec.index);
    Panel restarted(KNOCKTHRU_FONTS);
    rec.panel = &restarted;
    state.version = "1.1.0";
    state.update = {UpdateView::Status::Updated, "1.0.0", ""};
    state.release_notes.insert(
        state.release_notes.begin(), {"1.1.0", {"Choose what knocking twice or thrice does in Settings"}});
    state.update_notice = UpdateNotice{false, "You now have version 1.1.0. You had version 1.0.0."};
    rec.play(state, 1.0);
    rec.aim(832, 466); // OK on the card
    rec.play(state, 1.8);
    rec.click();
    state.update_notice.reset();
    rec.play(state, 0.4);
    rec.finish(state, 1.8);
}

// Sending a report: General, Report, then Done once the phone has the report, as frames in
// `dir`. The README script draws the phone beside it, timed from the Report click.
void readme_report(const std::filesystem::path& dir) {
    Panel panel(KNOCKTHRU_FONTS);
    PanelState state = beat_saber_idle();
    state.version = "0.2.0";
    state.report_url = kReportUrl;
    state.report_full = true;
    Recorder rec{&panel, dir};
    rec.play(state, 0.8);
    rec.aim(kGeneral.first, kGeneral.second);
    rec.play(state, 1.1);
    rec.click();
    rec.play(state, 0.5);
    rec.aim(1051, 462); // Report on the Something wrong? row
    rec.play(state, 1.3);
    rec.click();
    rec.play(state, 0.3);
    rec.aim(rec.rest.first, rec.rest.second); // out of the way while the phone works
    rec.play(state, 17.5);
    rec.aim(951, 627); // Done, back to General
    rec.play(state, 1.1);
    rec.click();
    rec.play(state, 0.4);
    rec.aim(kHome.first, kHome.second);
    rec.play(state, 1.0);
    rec.click();
    rec.play(state, 0.4);
    rec.finish(state, 1.8);
}

// Writes the passthrough off, on, and opaque states with no hover highlight.
int readme(const std::filesystem::path& out) {
    Panel panel(KNOCKTHRU_FONTS);
    PanelState state = beat_saber_idle();
    shot(panel, state, 10, out / "readme-off.png");
    // The report card, opened from General. The README script dims its sample QR code.
    Panel report_panel(KNOCKTHRU_FONTS);
    PanelState report = state;
    report.version = "0.2.0";
    report.report_url = kReportUrl;
    report.report_full = true;
    report_panel.render(report, std::nullopt, 40);
    report_panel.click(kGeneral.first, kGeneral.second);
    report_panel.render(report, std::nullopt, 41);
    report_panel.click(1051, 462); // Report on the Something wrong? row
    shot(report_panel, report, 43, out / "readme-report.png");
    // The page the phone opens from the QR code, as the headset serves it.
    std::ofstream(out / "readme-phone.html") << report_page(
        "KnockThru bug report, 2026-10-15 14:02:11\n\nKnockThru: 0.2.0\nSteamVR: 2.18.2\n"
        "Registered with SteamVR: yes\nStarts with SteamVR: yes\nCurrent app: steam.app.620980\n",
        "https://github.com/VioletTides/KnockThru/issues/new?template=bug.yml&version=0.2.0", "report.txt");
    readme_calibration(out / "calibrate");
    readme_update(out / "update");
    readme_report(out / "report");
    std::cout << "Wrote README panel states to " << out << "\n";
    return 0;
}

// Actions: the defaults, the list for every knock thrice, picking the performance graph there, and
// a config.json that gives ways different actions. The state changes as the app would.
void knock_actions(const std::filesystem::path& out, PanelState state) {
    state.message.clear();
    Panel panel(KNOCKTHRU_FONTS);
    panel.render(state, std::nullopt, 60);
    panel.click(kActions.first, kActions.second);
    shot(panel, state, 62, out / "actions-default.png", std::make_pair(1005.0f, 222.0f));
    panel.click(1005, 222); // Every knock, knock thrice
    shot(panel, state, 62.6, out / "actions-list.png", std::make_pair(600.0f, 328.0f));
    panel.click(600, 328); // Performance graph
    state.knock_actions.set_all(3, KnockAction::PerfGraph);
    shot(panel, state, 63, out / "actions-changed.png");
    state.knock_actions.set(KnockKind::Headset, 2, KnockAction::None);
    state.knock_actions.set(kRightHandRow, 2, KnockAction::Dashboard);
    shot(panel, state, 64, out / "actions-kinds-differ.png");
}

// General, and the Logo list it opens.
void general(const std::filesystem::path& out, PanelState state) {
    state.message.clear();
    Panel panel(KNOCKTHRU_FONTS);
    panel.render(state, std::nullopt, 60);
    panel.click(kGeneral.first, kGeneral.second);
    shot(panel, state, 61, out / "panel-general.png", std::make_pair(700.0f, 262.0f));
    panel.click(700, 262); // the Logo row
    shot(panel, state, 62, out / "panel-logo-list.png");
    state.santa_day = true;
    shot(panel, state, 63, out / "panel-logo-list-santa-day.png");
}

// Times 300 frames of `state`, a frame each 1/30 s from `start`. Also times the
// compare and copy that DashboardPanel::upload in app.cpp does with each frame.
// With `next`, the state switches between the two every 9 frames, so most frames are a screen rising in.
void bench_screen(
    Panel& panel, const PanelState& state, double start, const char* name, const PanelState* next = nullptr) {
    using Clock = std::chrono::steady_clock;
    constexpr int kFrames = 300;
    std::vector<std::uint8_t> uploaded;
    std::uint64_t hash = 0;
    int changed = 0;
    double render_s = 0, hash_s = 0, copy_s = 0;
    for (int i = 0; i < kFrames; ++i) {
        const auto t0 = Clock::now();
        const auto& shown = next && i / 9 % 2 ? *next : state;
        const auto& canvas = panel.render(shown, std::make_pair(600.0f, 400.0f), start + i / 30.0);
        const auto t1 = Clock::now();
        const auto frame_hash = panel.frame_hash();
        const auto t2 = Clock::now();
        // As DashboardPanel::draw does, a changed frame is copied, as its upload would.
        if (frame_hash != hash) {
            ++changed;
            uploaded = canvas.pixels();
        }
        hash = frame_hash;
        const auto t3 = Clock::now();
        render_s += std::chrono::duration<double>(t1 - t0).count();
        hash_s += std::chrono::duration<double>(t2 - t1).count();
        copy_s += std::chrono::duration<double>(t3 - t2).count();
    }
    const auto us = [](double s) { return s * 1e6 / kFrames; };
    std::cout << std::fixed << std::setprecision(2) << std::setw(10) << name << "  render " << std::setw(8)
              << us(render_s) << " us  hash " << us(hash_s) << " us  copy " << std::setw(7) << us(copy_s)
              << " us  total " << std::setw(8) << us(render_s + hash_s + copy_s) << " us  changed " << changed
              << " of " << kFrames << "\n";
}

int bench() {
    PanelState idle = beat_saber_idle();

    Panel main_panel(KNOCKTHRU_FONTS);
    bench_screen(main_panel, idle, 10, "main");

    Panel settings_panel(KNOCKTHRU_FONTS);
    settings_panel.render(idle, std::nullopt, 1);
    settings_panel.click(kKnocks.first, kKnocks.second);
    bench_screen(settings_panel, idle, 10, "knocks");

    Panel learn_panel(KNOCKTHRU_FONTS);
    learn_panel.render(idle, std::nullopt, 1);
    learn_panel.click(kKnocks.first, kKnocks.second);
    learn_panel.render(idle, std::nullopt, 2);
    learn_panel.click(calibrate_button(1).first, calibrate_button(1).second);
    bench_screen(learn_panel, idle, 10, "learn");

    Panel together_panel(KNOCKTHRU_FONTS);
    together_panel.render(idle, std::nullopt, 1);
    together_panel.click(kKnocks.first, kKnocks.second);
    together_panel.render(idle, std::nullopt, 2);
    together_panel.click(calibrate_button(0).first, calibrate_button(0).second);
    bench_screen(together_panel, idle, 10, "together");

    PanelState recording = idle;
    CalibrationView view;
    view.kind = KnockKind::Surface;
    view.peaks = {92, 118, 76};
    view.speeds = {1.1, 1.5, 0.8};
    view.counted_t = 9;
    view.knocked_t = 8.7;
    view.seconds_left = 74;
    recording.calibration = view;
    Panel record_panel(KNOCKTHRU_FONTS);
    bench_screen(record_panel, recording, 10, "record");

    PanelState touring = idle;
    TourView tour;
    tour.step = TourView::Step::Double;
    touring.tour = tour;
    Panel tour_panel(KNOCKTHRU_FONTS);
    bench_screen(tour_panel, touring, 10, "tour");

    PanelState next_step = touring;
    next_step.tour->step = TourView::Step::Triple;
    Panel rise_panel(KNOCKTHRU_FONTS);
    bench_screen(rise_panel, touring, 10, "rise", &next_step);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--bench") return bench();
    if (argc > 2 && std::string(argv[1]) == "--readme") return readme(argv[2]);
    const std::filesystem::path out = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(out);
    Panel panel(KNOCKTHRU_FONTS);

    PanelState idle = beat_saber_idle();
    idle.message = "Knocks on in Beat Saber";
    panel.render(idle, std::make_pair(900.0f, 300.0f)).write_png(out / "panel-idle.png");

    PanelState ready = idle;
    ready.update = {UpdateView::Status::Available, "0.2.0", ""};
    panel.render(ready).write_png(out / "panel-update-ready.png");

    PanelState busy = idle;
    busy.room_view = true;
    busy.opaque = true;
    busy.paused = true;
    busy.app_blocked = true;
    busy.enabled = {true, false, true};
    panel.render(busy).write_png(out / "panel-paused.png");
    // Paused with no game running, where the rows draw disabled.
    busy.app_key.clear();
    busy.app_name.clear();
    panel.render(busy).write_png(out / "panel-paused-no-game.png");

    PanelState finger_only = idle;
    finger_only.enabled = {true, true, false};
    finger_only.finger = true;
    panel.render(finger_only, std::make_pair(900.0f, 492.0f)).write_png(out / "panel-finger-only.png");

    PanelState broken;
    broken.room_view_error = "Turn on CEF Remote Debugging in the Frame's Developer settings.";
    broken.opaque = false;
    panel.render(broken).write_png(out / "panel-broken.png");
    broken.room_view_error = "A Steam update moved the Room View button. Update KnockThru in Updates.";
    panel.render(broken).write_png(out / "panel-dashboard-changed.png");

    calibration(out, idle);
    finger_calibration(out, idle);

    PanelState none = idle;
    none.enabled = {false, false, false};
    Panel back_panel(KNOCKTHRU_FONTS);
    back_panel.render(none).write_png(out / "panel-no-kinds.png");

    // Knocks, with one way calibrated and finger knocks off.
    {
        Panel knocks_panel(KNOCKTHRU_FONTS);
        knocks_panel.render(idle);
        knocks_panel.click(kKnocks.first, kKnocks.second);
        PanelState knocks = idle;
        knocks.calibrated = {false, true, false, false};
        knocks_panel.render(knocks, std::make_pair(600.0f, 282.0f)).write_png(out / "panel-knocks.png");
        knocks.tuned = {true, false, false, false}; // Together's strength changed in Advanced
        knocks_panel.render(knocks).write_png(out / "panel-knocks-tuned.png");
        knocks.tuned = {};
        knocks.paused = true;
        knocks_panel.render(knocks).write_png(out / "panel-knocks-paused.png");
    }

    // Opens Updates through the sidebar, as a click would.
    Panel settings_panel(KNOCKTHRU_FONTS);
    settings_panel.render(idle);
    settings_panel.click(kUpdates.first, kUpdates.second);
    PanelState update = idle;
    update.version = "0.1.0";
    update.release_notes = {{"0.1.0", {"First release"}}};
    settings_panel.render(update).write_png(out / "panel-settings-update-idle.png");
    update.update = {UpdateView::Status::Checking, "", ""};
    settings_panel.render(update).write_png(out / "panel-settings-update-checking.png");
    // A check that finds 0.2.0 lists its notes above this version's.
    update.release_notes.insert(update.release_notes.begin(),
        {"0.2.0", {"Knock on the headset with a finger", "Settings has a sidebar"}});
    update.update = {UpdateView::Status::Available, "0.2.0", ""};
    settings_panel.render(update, std::make_pair(1016.0f, 170.0f))
        .write_png(out / "panel-settings-update-available.png");
    {
        PanelState current = update;
        current.release_notes.erase(current.release_notes.begin());
        current.update = {UpdateView::Status::Current, "0.1.0", ""};
        settings_panel.render(current).write_png(out / "panel-settings-update-current.png");
    }
    update.update = {UpdateView::Status::Installing, "0.2.0", ""};
    update.update_progress = 0.45f;
    settings_panel.render(update).write_png(out / "panel-settings-update-installing.png");
    update.update_progress = 0;
    update.update = {UpdateView::Status::Installed, "0.2.0", ""};
    settings_panel.render(update).write_png(out / "panel-settings-update-installed.png");
    update.update = {UpdateView::Status::Restarting, "0.2.0", ""};
    settings_panel.render(update).write_png(out / "panel-settings-update-restarting.png");
    update.version = "0.2.0";
    update.update = {UpdateView::Status::Updated, "0.1.0", ""};
    settings_panel.render(update).write_png(out / "panel-settings-update-updated.png");
    {
        PanelState updated = idle;
        updated.version = "0.2.0";
        updated.update = {UpdateView::Status::Updated, "0.1.0", ""};
        updated.update_notice = UpdateNotice{false, "You now have version 0.2.0. You had version 0.1.0."};
        Panel main_panel(KNOCKTHRU_FONTS);
        main_panel.render(updated).write_png(out / "panel-updated.png");
        updated.version = "1.2.1";
        updated.update = {UpdateView::Status::Updated, "1.2.0", ""};
        updated.update_notice = UpdateNotice{false, "You now have version 1.2.1. You had version 1.2.0."};
        updated.whats_new = {{"1.2.1", {"Added patch notes :3"}}};
        main_panel.render(updated).write_png(out / "panel-updated-notes.png");
        updated.update_notice = UpdateNotice{false, "You now have version 1.2.1. You had version 1.0.0."};
        updated.whats_new = {updated.whats_new[0],
            {"1.2.0", {"Uses less battery while controllers are off or still"}},
            {"1.1.0", {"Choose what knocking twice or thrice does in Settings"}},
            {"1.0.2", {"Knocks on your leg count as surface knocks"}},
            {"1.0.1", {"Uses less CPU while idle", "Settings opens faster"}}};
        main_panel.render(updated).write_png(out / "panel-updated-whats-new.png");
        updated.release_notes = updated.whats_new;
        main_panel.click(590, 466); // What's new, which opens Updates
        updated.update_notice.reset();
        shot(main_panel, updated, 5, out / "panel-whats-new-1.png");
        main_panel.click(1075, 266); // Older
        shot(main_panel, updated, 6, out / "panel-whats-new-2.png");
        updated.update_notice = UpdateNotice{
            true, "Version 0.2.0 was not installed. The download was damaged. You still have version 0.1.0."};
        main_panel.render(updated).write_png(out / "panel-update-failed.png");
    }
    update.version = "0.1.0";
    update.update = {UpdateView::Status::Failed, "", "Cannot reach GitHub: check the Wi-Fi"};
    update.message = "Cannot reach GitHub: check the Wi-Fi";
    update.message_is_error = true;
    settings_panel.render(update).write_png(out / "panel-settings-update-failed.png");
    update.update = {};
    update.message.clear();
    update.message_is_error = false;
    update.report_url = kReportUrl;
    update.report_full = true;
    settings_panel.render(update);
    settings_panel.click(kGeneral.first, kGeneral.second);
    settings_panel.render(update);
    settings_panel.click(1051, 462); // Report on the Something wrong? row
    settings_panel.render(update, std::nullopt, 0);
    settings_panel.render(update).write_png(out / "panel-report.png");
    update.recording_left = 14;
    update.recording_knocks = 3;
    settings_panel.render(update).write_png(out / "panel-report-recording.png");
    update.recording_left = -1;
    update.recorded = true;
    update.report_saved = "/home/steamos/knockthru-report.txt";
    settings_panel.render(update).write_png(out / "panel-report-saved.png");
    update.report_saved.clear();
    update.report_full = false;
    update.report_url = "https://github.com/VioletTides/KnockThru/issues/new?template=bug.yml&version=0.1.0"
                        "&steamvr=2.18.2&passthrough=on";
    settings_panel.render(update).write_png(out / "panel-report-offline.png");
    settings_panel.click(900, 638); // Done, back to General
    settings_panel.render(idle);
    settings_panel.click(1051, 570); // Reset on the Factory reset row
    settings_panel.render(idle, std::make_pair(800.0f, 500.0f)).write_png(out / "panel-reset-confirm.png");

    tour(out, idle);
    knock_actions(out, idle);
    general(out, idle);
    debug_view(out, idle);

    Canvas icon(256, 256);
    Panel::draw_icon(icon);
    icon.write_png(out / "icon.png");
    Panel::draw_icon(icon, IconStyle::BarWhite);
    icon.write_png(out / "icon-dashboard.png");
    Panel::draw_icon(icon, IconStyle::BarColor);
    icon.write_png(out / "icon-dashboard-classic.png");
    Panel::draw_icon(icon, IconStyle::Tile, true);
    icon.write_png(out / "icon-santa-hat.png");
    Panel::draw_icon(icon, IconStyle::BarWhite, true);
    icon.write_png(out / "icon-dashboard-santa-hat.png");
    Panel::draw_icon(icon, IconStyle::BarColor, true);
    icon.write_png(out / "icon-dashboard-classic-santa-hat.png");
    std::cout << "Wrote panel previews to " << out << "\n";
}
