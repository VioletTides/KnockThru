#include "app.hpp"

#include "calibrator.hpp"
#include "config.hpp"
#include "dashboard_panel.hpp"
#include "debug_model.hpp"
#include "debug_view.hpp"
#include "diagnostics.hpp"
#include "haptics.hpp"
#include "install.hpp"
#include "knock_detector.hpp"
#include "panel.hpp"
#include "panel_style.hpp"
#include "perf_overlay.hpp"
#include "poses.hpp"
#include "report.hpp"
#include "report_server.hpp"
#include "room_view.hpp"
#include "sound.hpp"
#include "steamvr.hpp"
#include "style.hpp"
#include "update.hpp"
#include "usage.hpp"

#include <openvr.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

namespace knockthru {
namespace {

namespace fs = std::filesystem;

// A Room View read or change running on another thread, because the debug
// port can take a second.
struct RoomViewResult {
    bool on;
    std::string message; // empty for a plain read
    bool changed = true; // false when a switch found Room View already as asked
};

// What handle_knocks did with the sequence the detector just finished, for the debug view.
struct Handled {
    SetOutcome outcome = SetOutcome::NoAction;
    KnockAction action = KnockAction::None; // the one that ran
};

// Advanced and what feeds it. Everything starts fresh each time Advanced opens, and the model takes poses
// only while it is open.
struct DebugParts {
    DebugModel model;
    DebugView view;
    bool open = false; // Advanced showed at the last update
    CpuUsage cpu;
    std::string cpu_text, battery_text; // read once a second, since both cost a file read
    double next_usage = 0, next_fill = 0;
    std::optional<std::pair<double, double>> too_light; // detector time and peak of the last Too light spike
};

const char* sequence_name(const KnockEvent& event) { return event.count == 3 ? "triple" : "double"; }

template <typename T> bool ready(const std::future<T>& job) {
    return job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

// One line for the log: how each knock heard while recording ended.
std::string heard_summary(const Calibrator& calibrator) {
    using Heard = Calibrator::Heard;
    char line[192];
    std::snprintf(line, sizeof line,
        "Recorded %s knocks: %d counted, %d too soon, %d too light, %d other kind, %d ignored",
        to_string(calibrator.kind(), calibrator.finger()), calibrator.heard(Heard::Counted),
        calibrator.heard(Heard::TooSoon), calibrator.heard(Heard::TooLight),
        calibrator.heard(Heard::OtherKind), calibrator.heard(Heard::Ignored));
    return line;
}

// The resident app (--run), which SteamVR starts as a dashboard overlay.
class App {
public:
    App();
    // Downloads stop when the app does, so quitting SteamVR never waits on one.
    // This runs before the members are destroyed, and the job futures wait for their jobs.
    ~App() { cancel_downloads_ = true; }
    App(const App&) = delete;

    // Runs until SteamVR quits, a signal arrives, or the install folder is removed.
    void run();

private:
    using Phase = CalibrationView::Phase;
    using Step = TourView::Step;
    using UpdateStatus = UpdateView::Status;

    bool slow_check(double t); // false when the app should exit
    void handle_click(const PanelClick& click, double t);
    void set_knock_action(int row, int count, KnockAction action);
    void toggle_kind(KnockKind kind);
    void toggle_finger();
    void toggle_blocked_app();
    void factory_reset();
    void end_tour();
    void check_for_update();
    void install_update();
    void restart_for_update(double t);
    void show_report();
    void start_recording(double t);
    void save_report();
    void start_calibration(KnockKind kind, bool finger, double t);
    void cancel_calibration();
    void save_calibration(double t);
    void record_knocks(double t, const std::deque<Knock>& knocks, const std::optional<KnockEvent>& event);
    Handled handle_knocks(double t, const std::deque<Knock>& knocks, const std::optional<KnockEvent>& event);
    void collect_jobs(double t);
    void draw_panel(double t);
    void feed_debug(const Handled& handled);
    void tune_detector(const PanelClick& click);
    void fill_debug_view(double t);
    void update_debug(double t);
#ifdef KNOCKTHRU_TEST_HOOK
    void run_test_commands(double t, std::deque<Knock>& knocks, std::optional<KnockEvent>& event);
    void run_test_command(
        const std::string& line, double t, std::deque<Knock>& knocks, std::optional<KnockEvent>& event);
    void replay_poses(double t);
#endif

    void note_versions();
    void load_haptics();
    void save_app_state();
    std::string config_stamp() const;
    void show(const std::string& message, bool error = false);
    // Reads the settings again. With `keep`, unsaved Tuning numbers stay in the detector. A bad file is
    // skipped, and its error is thrown after the rest load.
    void reload(bool keep = true);
    void note_calibrated();
    void play_click();
    void prepare_click();
    void start_tour();
    void read_room_view();
    void read_opaque();
    // With `to`, switches only if Room View is not already `to`.
    bool toggle_room_view(const std::string& why, std::optional<bool> to = std::nullopt);
    bool toggle_setting(KnockAction action, const std::string& why);
    bool run_action(KnockAction action, const KnockEvent& event, const std::string& why, double t);
    bool save(const std::function<void()>& write, bool keep = true);
    void start_check();
    void restart_failed(const std::string& version);
    void end_calibration();
    std::string room_view_text() const;

    AppState app_state_ = load_state();
    // Set when an update ran since the last start. Empty when the old version is unknown.
    std::optional<std::string> updated_from_;
    Haptics haptics_;
    std::unique_ptr<DashboardPanel> panel_;
    DebugParts debug_;

    const std::array<fs::path, 3> config_files_{install_directory() / "config.json",
        user_directory() / "config.json", user_directory() / "calibration.json"};
    std::string startup_error_;
    AppConfig config_ = load_config_or_defaults(install_directory(), startup_error_);
    std::string stamp_ = config_stamp();
    KnockDetector detector_{config_.detector};
    std::optional<Calibrator> calibrator_;
    // The detector's numbers and the saved ones when calibration started, so unsaved tuning outlasts it.
    DetectorConfig live_before_calibration_, saved_before_calibration_;
    std::optional<CalibrationView> calibration_;
    std::optional<TourView> tour_;

    Clock clock_;
    PoseThread poses_{clock_};
    std::vector<PoseSample> samples_; // kept, so take() never allocates
    PanelState state_;
    bool santa_day_ = false; // from santa_hat_day, every 2 s
    std::string last_error_; // for the report link

    std::future<RoomViewResult> room_view_job_;
    bool room_view_job_toggles_ = false;
    double room_view_started_ = 0; // clock time the job started
    std::optional<double> room_view_ms_; // how long the last job took
    bool room_view_failed_ = false;
    bool dashboard_changed_ = false; // the button went missing and the log says so
    std::future<void> tint_job_;
    std::future<void> hide_dashboard_job_;
    bool update_kept_ = false; // the files an update replaced are gone, so no rollback
    std::optional<double> peek_end_; // clock time the running peek turns passthrough off

    std::atomic<bool> cancel_downloads_{false};
    std::atomic<float> install_progress_{0}; // 0 to 1, from the install job
    const fs::path update_work_ = user_directory() / "update";
    std::future<Release> check_job_;
    bool check_is_automatic_ = false; // the daily check, which never shows errors
    std::future<void> install_job_;
    std::optional<Release> latest_; // newer than this version
    std::vector<VersionNotes> installed_notes_; // this version's whats-new.md
    double restart_started_ = -1; // when knockthru-ctl was asked to restart into the update

    double next_slow_check_ = 0;
    HeadsetIdle headset_idle_;
    bool idle_ = false; // the last answer from headset_idle_, false while finger knocks are off
    double next_activity_check_ = 0;
    const fs::path binary_ = executable();
    double binary_missing_since_ = -1;

    std::optional<KnockRecording> recording_; // while the report card records knocks
    std::future<void> recording_job_;
    std::unique_ptr<ReportServer> report_server_; // while the report card shows
#ifdef KNOCKTHRU_TEST_HOOK
    fs::path test_commands_;
    std::uintmax_t test_read_ = 0; // bytes already run
    std::deque<PoseSample> replay_; // recorded poses still to come, stamped in app time
#endif
};

App::App() {
    // The flag is cleared on the way out of run(), so a crash or a power loss leaves it set.
    if (app_state_.running) log("The last run ended without a clean stop");
    app_state_.running = true;
    save_app_state();
    note_versions();
#ifdef KNOCKTHRU_TEST_HOOK
    test_commands_ = user_directory() / "test-commands";
    std::ofstream(test_commands_, std::ios::app).close();
    test_read_ = fs::file_size(test_commands_); // a restart never repeats old commands
    log("Test hook reads " + test_commands_.string());
#endif

    const auto pid = static_cast<uint32_t>(getpid());
    std::array<char, vr::k_unMaxApplicationKeyLength> key{};
    vr::VRApplications()->GetApplicationKeyByProcessId(pid, key.data(), static_cast<uint32_t>(key.size()));
    if (std::string(key.data()) != kAppKey && vr::VRApplications()->IsApplicationInstalled(kAppKey))
        vr::VRApplications()->IdentifyApplication(pid, kAppKey);

    load_haptics();
    try {
        panel_ = std::make_unique<DashboardPanel>(install_directory() / "fonts");
    } catch (const std::exception& error) {
        log(error.what());
    }

    // Someone with settings or a calibration already knows KnockThru, so the tour
    // only shows itself to new users. General can replay it.
    if (!config_.tour_done
        && (fs::exists(user_directory() / "config.json")
            || fs::exists(user_directory() / "calibration.json"))) {
        try {
            save_tour_done(true);
            config_ = load_config(install_directory());
            stamp_ = config_stamp();
        } catch (const std::exception& error) {
            log(std::string("Tour not marked done: ") + error.what());
        }
    }

    if (!startup_error_.empty()) show("A settings file did not load: " + startup_error_, true);

    state_.version = kVersion;
    {
        std::ifstream notes(install_directory() / "whats-new.md");
        std::stringstream text;
        text << notes.rdbuf();
        installed_notes_ = parse_whats_new(text.str());
        state_.release_notes = installed_notes_;
    }
    note_calibrated();
    if (updated_from_) {
        state_.update = {UpdateStatus::Updated, *updated_from_, ""};
        const auto had = updated_from_->empty() ? "" : " You had version " + *updated_from_ + ".";
        state_.update_notice =
            UpdateNotice{false, std::string("You now have version ") + kVersion + "." + had};
        state_.whats_new = notes_between(state_.release_notes, *updated_from_, kVersion);
    }
    if (!app_state_.rolled_back_from.empty()) {
        state_.update_notice = UpdateNotice{true,
            "Version " + app_state_.rolled_back_from + " did not start, so you are back on version "
                + kVersion + "."};
        log("Back on " + std::string(kVersion) + " after " + app_state_.rolled_back_from + " did not start");
        app_state_.rolled_back_from.clear();
        save_app_state();
    }
}

// Logs each SteamVR update, the usual cause when Room View control breaks. A newer KnockThru
// than at the last start means an update ran, from Updates or FrameDrop, and the panel says so.
void App::note_versions() {
    // A state file without knockthru_version comes from an older KnockThru.
    const bool ran_before = !app_state_.steamvr_version.empty();
    const auto before = app_state_.steamvr_version;
    const auto previous = note_steamvr_version(app_state_, steamvr_version(), time_text("%F"));
    if (!previous.empty()) log("SteamVR changed from " + previous + " to " + app_state_.steamvr_version);
    if (app_state_.steamvr_version != before) save_app_state();
    if (app_state_.knockthru_version == kVersion) return;
    if (app_state_.knockthru_version.empty() ? ran_before
                                             : compare_versions(kVersion, app_state_.knockthru_version) > 0) {
        updated_from_ = app_state_.knockthru_version;
        log("Updated from " + (updated_from_->empty() ? "an older version" : *updated_from_));
    }
    app_state_.knockthru_version = kVersion;
    save_app_state();
}

void App::load_haptics() {
    vr::VRActionSetHandle_t action_set = vr::k_ulInvalidActionSetHandle;
    vr::VRActionHandle_t left = vr::k_ulInvalidActionHandle, right = vr::k_ulInvalidActionHandle;
    const auto actions = (install_directory() / "actions.json").string();
    if (vr::VRInput()->SetActionManifestPath(actions.c_str()) == vr::VRInputError_None
        && vr::VRInput()->GetActionSetHandle("/actions/knockthru", &action_set) == vr::VRInputError_None
        && vr::VRInput()->GetActionHandle("/actions/knockthru/out/haptic_left", &left)
            == vr::VRInputError_None
        && vr::VRInput()->GetActionHandle("/actions/knockthru/out/haptic_right", &right)
            == vr::VRInputError_None) {
        haptics_.use_actions(action_set, left, right);
    } else {
        log("SteamVR input actions unavailable. Using direct haptic pulses.");
    }
}

void App::run() {
    std::string actions;
    for (const int count : kKnockCounts) {
        const auto shared = config_.knock_actions.shared(count);
        actions += std::string(" Knocking ") + count_word(count) + ": "
            + (shared ? to_string(*shared) : "different for each kind") + ".";
    }
    log("Ready." + actions);
    while (!stopping) {
        const double t = clock_.now();
        vr::VREvent_t event{};
        while (vr::VRSystem()->PollNextEvent(&event, sizeof event)) {
            if (event.eventType == vr::VREvent_Quit) {
                vr::VRSystem()->AcknowledgeQuit_Exiting();
                stopping = 1;
            }
        }
        if (t >= next_slow_check_ && !slow_check(t)) break;
        if (panel_) {
            bool shown = false;
            for (const auto& click : panel_->poll(shown, t)) handle_click(click, t);
            if (shown) {
                if (!config_.tour_done && !tour_ && !calibrator_) {
                    log("Starting the first-run tour");
                    start_tour();
                }
                prepare_click();
                read_room_view();
                read_opaque();
            }
        }

        // A knock recording for a report, calibration, and the tour's practice act while paused, so they read
        // too. Only a tour the panel shows, as practice needs, so one left open doesn't keep reads going.
        const bool guided = recording_ || calibrator_ || (tour_ && panel_ && panel_->visible());
        const auto& detector = detector_.config();
        const bool finger = detector.finger;
        // A blocked game ignores every knock, so it needs no fast reads either.
        const bool blocked = config_.blocked_apps.count(state_.app_key) > 0;
        // Nobody knocks on a headset that is off, so finger reads stop while HeadsetIdle says it is idle. In
        // use is openvr.h's definition, and an unknown level counts as in use. SteamVR is asked at most every
        // 90 ms, so a 100 ms loop step that wakes a little early still asks every pass.
        if (!finger)
            idle_ = false;
        else if (t >= next_activity_check_) {
            const auto activity =
                vr::VRSystem()->GetTrackedDeviceActivityLevel(vr::k_unTrackedDeviceIndex_Hmd);
            const bool idle_level = activity != vr::k_EDeviceActivityLevel_Unknown
                && activity != vr::k_EDeviceActivityLevel_UserInteraction
                && activity != vr::k_EDeviceActivityLevel_UserInteraction_Timeout;
            const bool idle = headset_idle_.update(t, idle_level);
            if (idle != idle_)
                log(idle ? "Headset idle: finger reads stopped" : "Headset in use: finger reads started");
            idle_ = idle;
            next_activity_check_ = t + 0.09;
        }
        poses_.set_finger(finger && (guided || (!idle_ && !config_.paused && !blocked)));
        poses_.take(samples_);
#ifdef KNOCKTHRU_TEST_HOOK
        replay_poses(t);
#endif
        bool controllers = false;
        for (const auto& sample : samples_) {
            controllers |= sample.device != Device::Hmd;
            detector_.push(sample.device, sample.t, sample.position, sample.velocity, sample.angular);
            if (debug_.open) debug_.model.push({sample.device, sample.t, sample.position, sample.velocity});
            if (recording_) recording_->samples.push_back(sample);
        }
        detector_.set_explain(debug_.open);
        auto knock_event = detector_.poll(t);
        auto knocks = detector_.take_knocks();
#ifdef KNOCKTHRU_TEST_HOOK
        run_test_commands(t, knocks, knock_event);
#endif
        if (recording_) record_knocks(t, knocks, knock_event);
        feed_debug(handle_knocks(t, knocks, knock_event));
        collect_jobs(t);
        // A knock during a peek moves its end to now, in handle_knocks. Waits out a switch still running.
        if (peek_end_ && t >= *peek_end_ && !(room_view_job_.valid() && room_view_job_toggles_)
            && toggle_room_view(", the peek ended", false))
            peek_end_.reset();
        update_debug(t);
        draw_panel(t);
        haptics_.update(t);
        // Knocks are judged 50 ms late anyway, and the pose thread keeps sampling every 1 ms.
        // With no controller tracked, as in standby, no controller knock can start, so 100 ms is enough. A
        // finger knock can, and then the set gets 20 ms, so its action waits no longer than with controllers.
        // The open panel wakes the loop for its next frame, or every 5 ms while the laser moves on it.
        // Queued buzzes get 5 ms for pulse spacing.
        int step = (controllers || (finger && !detector_.sequence().empty())) ? 20 : 100;
        if (panel_ && panel_->visible()) step = std::min(step, panel_->wait_ms(t));
        if (haptics_.pending()) step = std::min(step, 5);
        clock_.tick(std::chrono::milliseconds(step));
    }
    app_state_.running = false;
    save_app_state();
    log("KnockThru stopped");
}

// Runs every 2 s: the bar icon tint, the Santa hat date, the app in front, the daily update check,
// changed settings files, and a removed install folder.
bool App::slow_check(double t) {
    next_slow_check_ = t + 2;
    // Keeps the click stream open while the panel shows, so a press clicks at once.
    if (panel_ && panel_->visible()) prepare_click();
    // Restyles the bar icon while the dashboard is open, in case the bar page
    // reloaded. If this fails, the icon stays undimmed. The classic icon has no tint.
    if (vr::VROverlay()->IsDashboardVisible() && (!tint_job_.valid() || ready(tint_job_))) {
        if (tint_job_.valid()) try {
                tint_job_.get();
            } catch (const std::exception&) {}
        const RoomView bar(config_.debug_port);
        const bool tint = !config_.classic_bar_icon;
        tint_job_ = std::async(std::launch::async, [bar, tint] { bar.tint_icon(kPanelKey, tint); });
    }
    state_.app_key = scene_app_key();
    state_.app_name = app_name(state_.app_key);
    const std::time_t now_time = std::time(nullptr);
    santa_day_ = santa_hat_day(*std::localtime(&now_time));
    if (!update_kept_ && t > kKeepUpdateSeconds) {
        update_kept_ = true;
        std::error_code ignored;
        if (fs::remove_all(previous_directory(install_directory()), ignored) > 0)
            log("Keeping the update: KnockThru " + std::string(kVersion) + " is running");
    }
    // The daily check waits a minute after start, for the Wi-Fi. It fails quietly.
    const auto now_epoch = static_cast<long long>(now_time);
    if (config_.check_updates && t > 60 && !check_job_.valid() && !install_job_.valid()
        && (state_.update.status == UpdateStatus::Idle || state_.update.status == UpdateStatus::Updated)
        && now_epoch - app_state_.last_update_check >= 24 * 3600) {
        app_state_.last_update_check = now_epoch;
        save_app_state();
        check_is_automatic_ = true;
        log("Daily update check");
        start_check();
    }
    if (const auto now_stamp = config_stamp(); now_stamp != stamp_) {
        stamp_ = now_stamp;
        try {
            reload();
            log("Settings reloaded");
        } catch (const std::exception& error) {
            show(std::string("A settings file did not load: ") + error.what(), true);
        }
    }
    // Room View can also change from the bar or the side button
    if (panel_ && panel_->visible()) {
        read_room_view();
        read_opaque();
    }
    // FrameDrop updates delete the install directory, then copy the new
    // one. A binary gone for 15 s means the app was removed.
    if (fs::exists(binary_)) {
        binary_missing_since_ = -1;
    } else if (binary_missing_since_ < 0) {
        binary_missing_since_ = t;
    } else if (t - binary_missing_since_ > 15) {
        log("Install directory removed. Unregistering and exiting.");
        unregister();
        return false;
    }
    return true;
}

void App::handle_click(const PanelClick& click, double t) {
    if (click.command != PanelCommand::RoomView) play_click();
    switch (click.command) {
    case PanelCommand::RoomView: toggle_room_view(""); break;
    case PanelCommand::Style: toggle_setting(KnockAction::Style, ""); break;
    case PanelCommand::Navigate: break;
    case PanelCommand::Pause:
        if (save([&] { save_paused(!config_.paused); }))
            show(config_.paused ? "KnockThru off" : "KnockThru on");
        break;
    case PanelCommand::Sounds:
        if (save([&] { save_sounds(!config_.sounds); })) show(config_.sounds ? "Sounds on" : "Sounds off");
        break;
    case PanelCommand::SetKnockAction: set_knock_action(click.row, click.count, click.action); break;
    case PanelCommand::SetLogo:
        if (save([&] { save_logo(click.logo); })) show(std::string("Logo: ") + logo_name(click.logo));
        break;
    case PanelCommand::Kind: toggle_kind(click.kind); break;
    case PanelCommand::Finger: toggle_finger(); break;
    case PanelCommand::TurnOnKind:
        if (click.finger && !config_.detector.finger)
            toggle_finger();
        else if (!click.finger && !config_.detector.enabled[static_cast<int>(click.kind)])
            toggle_kind(click.kind);
        break;
    case PanelCommand::BlockApp: toggle_blocked_app(); break;
    case PanelCommand::FactoryReset: factory_reset(); break;

    case PanelCommand::StartTour: start_tour(); break;
    case PanelCommand::TourNext:
        if (tour_ && tour_->step != Step::Done)
            tour_->step = static_cast<Step>(static_cast<int>(tour_->step) + 1);
        break;
    case PanelCommand::TourBack:
        if (tour_ && tour_->step != Step::Welcome)
            tour_->step = static_cast<Step>(static_cast<int>(tour_->step) - 1);
        break;
    case PanelCommand::TourSkip: end_tour(); break;

    case PanelCommand::CheckUpdate: check_for_update(); break;
    case PanelCommand::InstallUpdate: install_update(); break;
    case PanelCommand::RestartForUpdate: restart_for_update(t); break;
    case PanelCommand::DismissUpdateNotice: state_.update_notice.reset(); break;

    case PanelCommand::ShowReport: show_report(); break;
    case PanelCommand::RecordKnocks: start_recording(t); break;
    case PanelCommand::SaveReport: save_report(); break;
    case PanelCommand::CloseReport: report_server_.reset(); break;

    case PanelCommand::Calibrate: start_calibration(click.kind, click.finger, t); break;
    case PanelCommand::CancelCalibration: cancel_calibration(); break;
    case PanelCommand::SaveCalibration: save_calibration(t); break;

    case PanelCommand::TuneDown:
    case PanelCommand::TuneUp:
    case PanelCommand::UndoTuning:
    case PanelCommand::KeepTuning:
    case PanelCommand::RestoreDefaults: tune_detector(click); break;
    case PanelCommand::HideAdvancedWarning: save([] { save_advanced_warning_off(true); }); break;
    case PanelCommand::TestBuzz: haptics_.buzz(1, t); break;
    case PanelCommand::TestClick:
        // With Sounds on, handle_click already played it. The test plays it with Sounds off too.
        if (!config_.sounds) knockthru::play_click();
        break;
    }
}

// `row` is an action_row value, or -1 for every row.
void App::set_knock_action(int row, int count, KnockAction action) {
    auto actions = config_.knock_actions;
    if (row < 0)
        actions.set_all(count, action);
    else
        actions.set(row, count, action);
    if (save([&] { save_knock_actions(actions); }))
        show(std::string("Knocking ") + count_word(count) + ": " + to_string(action));
}

void App::toggle_kind(KnockKind kind) {
    const auto i = static_cast<int>(kind);
    auto enabled = config_.detector.enabled;
    enabled[i] = !enabled[i];
    if (save([&] { save_knock_types(enabled, config_.detector.finger); }))
        show(std::string(to_string(kind)) + " knocks " + (config_.detector.enabled[i] ? "on" : "off"));
}

void App::toggle_finger() {
    if (save([&] { save_knock_types(config_.detector.enabled, !config_.detector.finger); }))
        show(std::string("Finger knocks ") + (config_.detector.finger ? "on" : "off"));
}

void App::toggle_blocked_app() {
    if (state_.app_key.empty()) return;
    auto blocked = config_.blocked_apps;
    if (!blocked.erase(state_.app_key)) blocked.insert(state_.app_key);
    const auto name = state_.game_name();
    if (!save([&] { save_blocked_apps(blocked); })) return;
    const bool off = config_.blocked_apps.count(state_.app_key) > 0;
    show(std::string("Knocks ") + (off ? "off" : "on") + " in " + name);
}

void App::factory_reset() {
    calibrator_.reset();
    calibration_.reset();
    try {
        reset_user_settings();
        reload(false);
        log("Factory reset: settings and calibration deleted");
        state_.message.clear();
        state_.message_is_error = false;
        state_.calibration_saved.reset();
        start_tour();
    } catch (const std::exception& error) {
        detector_ = KnockDetector(config_.detector);
        show(std::string("Factory reset failed: ") + error.what(), true);
    }
}

// The tour closes even if the flag cannot be saved, so it never traps anyone.
void App::end_tour() {
    if (!config_.tour_done) save([&] { save_tour_done(true); });
    if (tour_) log(tour_->step == Step::Done ? "Tour finished" : "Tour skipped");
    tour_.reset();
}

void App::check_for_update() {
    if (install_job_.valid() || (check_job_.valid() && !check_is_automatic_)) return;
    check_is_automatic_ = false;
    state_.update = {UpdateStatus::Checking, "", ""};
    // A daily check already running answers this press too.
    if (!check_job_.valid()) start_check();
}

void App::install_update() {
    if (!latest_ || check_job_.valid() || install_job_.valid()) return;
    log("Installing KnockThru " + latest_->version + " from " + latest_->url);
    state_.update.status = UpdateStatus::Installing;
    install_progress_ = 0;
    install_job_ = std::async(std::launch::async,
        [release = *latest_, work = update_work_, cancel = &cancel_downloads_,
            progress = &install_progress_] {
            install_release(release, install_directory(), work, cancel, progress);
        });
}

void App::restart_for_update(double t) {
    if (state_.update.status != UpdateStatus::Installed) return;
    log("Restarting into KnockThru " + state_.update.latest);
    try {
        // knockthru-ctl --install stops this process and starts the new one.
        start_detached({(install_directory() / "knockthru-ctl").string(), "--install"});
        state_.update.status = UpdateStatus::Restarting;
        restart_started_ = t;
    } catch (const std::exception& error) {
        log(std::string("Restart failed: ") + error.what());
        restart_failed(state_.update.latest);
    }
}

// The QR code opens a page this headset serves, with the full report. Without a
// network, it opens the GitHub form directly, which only has room for the versions.
void App::show_report() {
    const auto issue = issue_url({kVersion, steamvr_version(), room_view_text(), last_error_});
    report_server_.reset();
    try {
        report_server_ = std::make_unique<ReportServer>(report_text(true, room_view_text()), issue);
        state_.report_url = report_server_->url();
        state_.report_full = true;
        // A recording made before the card closed belongs to this report too.
        std::error_code missing;
        if (state_.recorded && fs::exists(recording_path(), missing))
            report_server_->set_recording(recording_path());
        log("Serving the bug report at " + state_.report_url);
    } catch (const std::exception& error) {
        state_.report_url = issue;
        state_.report_full = false;
        log(std::string("Bug report page unavailable: ") + error.what());
    }
    state_.report_saved.clear();
    state_.report_error.clear();
}

void App::start_recording(double t) {
    if (recording_ || recording_job_.valid()) return;
    recording_.emplace();
    recording_->start = t;
    recording_->samples.reserve(70000); // 20 s of three devices at 1 kHz, with room to spare
    state_.recording_knocks = 0;
    state_.recorded = false;
    log("Recording knocks for a bug report");
}

void App::save_report() {
    try {
        state_.report_saved = write_report(true, room_view_text()).string();
        state_.report_error.clear();
        log("Bug report saved to " + state_.report_saved);
    } catch (const std::exception& error) {
        state_.report_error = error.what();
        log(std::string("Bug report not saved: ") + error.what());
    }
}

void App::start_calibration(KnockKind kind, bool finger, double t) {
    live_before_calibration_ = detector_.config();
    saved_before_calibration_ = config_.detector;
    calibrator_.emplace(kind, finger, config_.detector, t);
    detector_ = KnockDetector(calibrator_->detector_config());
    calibration_.emplace();
    calibration_->kind = kind;
    calibration_->finger = finger;
    calibration_->wanted = Calibrator::kWanted;
    calibration_->started_t = t;
    show(std::string("Calibrating ") + to_string(kind, finger) + ": knock "
        + std::to_string(Calibrator::kWanted) + " times, about 1 s apart");
}

void App::cancel_calibration() {
    if (calibrator_ && calibration_ && calibration_->phase == Phase::Recording)
        log(heard_summary(*calibrator_));
    end_calibration();
    show("Calibration canceled. Nothing saved");
}

void App::save_calibration(double t) {
    if (!calibrator_ || !calibration_ || !calibration_->trial_passed.value_or(false)) return;
    const auto kind = calibrator_->kind();
    const bool finger = calibrator_->finger();
    try {
        log(std::string("Calibrated ") + to_string(kind, finger)
            + " knocks: " + thresholds_text(calibrator_->save(), finger));
    } catch (const std::exception& error) {
        show(std::string("Calibration not saved: ") + error.what(), true);
        return;
    }
    // The file is written, so the calibration ends even when another settings file does not load.
    std::string reload_error;
    try {
        reload(false);
    } catch (const std::exception& error) {
        reload_error = error.what();
    }
    end_calibration();
    if (!reload_error.empty()) {
        show("Calibration saved, but a settings file did not load: " + reload_error, true);
        return;
    }
    show("Calibration saved");
    // The tour's Calibrate step marks its card, so the Saved screen is only for Knocks.
    if (tour_)
        tour_->calibrated[CalibrationTarget{kind, finger}.card()] = true;
    else
        state_.calibration_saved = CalibrationTarget{kind, finger};
    haptics_.buzz(2, t);
}

// Saves the recording when its 20 s are up.
void App::record_knocks(double t, const std::deque<Knock>& knocks, const std::optional<KnockEvent>& event) {
    char line[160];
    for (const auto& knock : knocks) {
        std::snprintf(line, sizeof line, "%6.2f s  %s knock, peak %.0f m/s^2", knock.t - recording_->start,
            to_string(knock.kind, knock.finger), knock.peak);
        recording_->heard.push_back(line);
    }
    if (event) {
        std::snprintf(line, sizeof line, "%6.2f s  %s %s knock", event->t - recording_->start,
            sequence_name(*event), to_string(event->kind, event->finger));
        recording_->heard.push_back(line);
    }
    state_.recording_knocks += static_cast<int>(knocks.size());
    const double left = KnockRecording::kSeconds - (t - recording_->start);
    state_.recording_left = static_cast<int>(std::ceil(std::max(left, 0.0)));
    if (left <= 0) {
        state_.recording_left = -1;
        log("Recorded " + std::to_string(recording_->samples.size()) + " samples and "
            + std::to_string(recording_->heard.size()) + " knocks and actions");
        recording_job_ = std::async(
            std::launch::async, [finished = std::move(*recording_)] { write_recording(finished); });
        recording_.reset();
    }
    if (panel_) panel_->invalidate();
}

Handled App::handle_knocks(
    double t, const std::deque<Knock>& knocks, const std::optional<KnockEvent>& event) {
    // Opens the click stream on the first knock, so it is ready if a triple knock follows.
    if (!config_.paused && !knocks.empty()) prepare_click();

    if (calibrator_ && calibration_ && calibration_->phase == Phase::Recording) {
        for (const auto& knock : knocks) calibrator_->hear(knock);
        while (const auto result = calibrator_->next(t)) {
            const auto& knock = result->knock;
            switch (result->heard) {
            case Calibrator::Heard::Counted:
                haptics_.buzz(1, t);
                calibration_->peaks = calibrator_->peaks();
                calibration_->speeds = calibrator_->speeds();
                calibration_->counted_t = t;
                calibration_->knocked_t = knock.t;
                break;
            case Calibrator::Heard::OtherKind:
                calibration_->ignored = knock.kind;
                calibration_->ignored_finger = knock.finger;
                calibration_->ignored_t = t;
                break;
            case Calibrator::Heard::TooLight: calibration_->too_light_t = t; break;
            case Calibrator::Heard::TooSoon: calibration_->too_soon_t = t; break;
            default: break;
            }
        }
        calibration_->seconds_left = static_cast<int>(std::ceil(calibrator_->seconds_left(t)));
        if (calibrator_->done()) {
            // Straight on to the try step, which judges knocks at the new thresholds.
            calibration_->phase = Phase::Trying;
            detector_ = KnockDetector(calibrator_->trial_config(config_.detector));
            haptics_.buzz(2, t + 0.3);
            log(heard_summary(*calibrator_)
                + ". Trying thresholds: " + thresholds_text(calibrator_->result(), calibrator_->finger()));
        } else if (calibrator_->seconds_left(t) <= 0) {
            log(heard_summary(*calibrator_));
            show("Time ran out after " + std::to_string(calibrator_->count()) + " of "
                    + std::to_string(Calibrator::kWanted) + " knocks. Nothing saved",
                true);
            end_calibration();
        }
        return {};
    }
    if (!event) return {};
    const std::string what = std::string(" (") + to_string(event->kind, event->finger) + " knock "
        + count_word(event->count) + ")";
    if (calibrator_ && calibration_ && calibration_->phase == Phase::Trying) {
        // The try step judges knocks at the new threshold and never switches passthrough.
        const bool passed =
            event->kind == calibrator_->kind() && event->finger == calibrator_->finger() && event->count == 2;
        calibration_->trial_passed = passed;
        calibration_->trial_heard = std::string("you knock ") + count_word(event->count) + " with "
            + panel_style::kWayPhrases[way_of(event->kind, event->finger)];
        calibration_->trial_t = t;
        log("Try step heard " + calibration_->trial_heard + (passed ? ": passed" : ": missed"));
        haptics_.buzz(passed ? 1 : 3, t);
        return {};
    }
    if (calibrator_) return {};
    // The tour's knock steps act even when paused or off in this game, so the user can practice.
    // Only while the panel shows them, so a tour left open never overrides the settings in a game.
    const bool practicing =
        tour_ && (tour_->step == Step::Double || tour_->step == Step::Triple) && panel_ && panel_->visible();
    if (config_.paused && !practicing) {
        log("Ignored" + what + ": paused");
        return {SetOutcome::Paused};
    }
    if (config_.blocked_apps.count(state_.app_key) && !practicing) {
        log("Ignored" + what + ": knocks are off in " + state_.app_key);
        return {SetOutcome::Blocked};
    }
    if (peek_end_) {
        log("Ending the peek" + what);
        peek_end_ = t;
        haptics_.buzz(event->count - 1, t);
        return {SetOutcome::Ran, KnockAction::Peek};
    }
    // The tour teaches the default actions, whatever `knock_actions` says.
    const auto action = practicing
        ? KnockActions::default_for(event->count)
        : config_.knock_actions.get(event->kind, event->count, event->finger, event->source);
    const bool ran = run_action(action, *event, what, t);
    if (action == KnockAction::None) return {SetOutcome::NoAction, action};
    return {ran ? SetOutcome::Ran : SetOutcome::Failed, action};
}

void App::collect_jobs(double t) {
    if (ready(recording_job_)) {
        try {
            recording_job_.get();
            state_.recorded = true;
            log("Knock recording saved to " + recording_path().string());
            if (report_server_) {
                report_server_->set_report(report_text(true, room_view_text()));
                report_server_->set_recording(recording_path());
            }
        } catch (const std::exception& error) {
            state_.report_error = std::string("recording not saved: ") + error.what();
            log(std::string("Knock recording not saved: ") + error.what());
        }
        if (panel_) panel_->invalidate();
    }

    if (ready(room_view_job_)) {
        room_view_ms_ = (clock_.now() - room_view_started_) * 1000;
        const bool toggled = room_view_job_toggles_;
        room_view_job_toggles_ = false;
        try {
            const auto result = room_view_job_.get();
            if (state_.room_view != result.on && panel_) panel_->invalidate();
            state_.room_view = result.on;
            // A peek that found passthrough already on leaves it on.
            if (!result.changed) peek_end_.reset();
            state_.room_view_error.clear();
            room_view_failed_ = false;
            dashboard_changed_ = false;
            if (!result.message.empty()) show(result.message);
        } catch (const DashboardChanged& error) {
            // Logged once per change, with the SteamVR version, for bug reports.
            if (!dashboard_changed_)
                log(std::string(error.what()) + ". SteamVR " + steamvr_version()
                    + ". A Steam update may have changed the dashboard.");
            dashboard_changed_ = true;
            room_view_failed_ = true;
            state_.room_view.reset();
            state_.room_view_error = "A Steam update moved the Room View button. Update KnockThru in Updates";
            if (toggled) {
                show("Passthrough not changed: Room View button not found", true);
                haptics_.buzz(3, t);
                peek_end_.reset(); // a peek that did not start has nothing to end
            }
        } catch (const std::exception& error) {
            room_view_failed_ = true;
            state_.room_view.reset();
            const std::string reason = error.what();
            state_.room_view_error = reason.find("debug port") != std::string::npos
                ? "Turn on CEF Remote Debugging in the Frame's Developer settings"
                : reason;
            // The passthrough tile shows the reason, so only a press gets a message too.
            if (toggled) {
                show("Passthrough not changed: " + reason, true);
                haptics_.buzz(3, t);
                peek_end_.reset();
            }
        }
    }

    if (ready(hide_dashboard_job_)) {
        try {
            hide_dashboard_job_.get();
        } catch (const std::exception& error) {
            show(std::string("Dashboard not closed: ") + error.what(), true);
            haptics_.buzz(3, t);
        }
    }

    if (ready(check_job_)) {
        try {
            const auto release = check_job_.get();
            const bool newer = compare_versions(release.version, kVersion) > 0;
            if (newer)
                latest_ = release;
            else
                latest_.reset();
            // What's new lists the ready version's notes above this version's.
            state_.release_notes = newer ? notes_between(release.whats_new, kVersion, release.version)
                                         : std::vector<VersionNotes>{};
            state_.release_notes.insert(
                state_.release_notes.end(), installed_notes_.begin(), installed_notes_.end());
            // An automatic check that finds nothing leaves the header as it was.
            if (newer || !check_is_automatic_)
                state_.update = {
                    newer ? UpdateStatus::Available : UpdateStatus::Current, release.version, ""};
            log("Update check: " + release.version + (newer ? " is available" : " is the latest"));
        } catch (const std::exception& error) {
            if (check_is_automatic_) {
                // Try again in an hour, not a day, since the Wi-Fi may only have been down.
                app_state_.last_update_check = static_cast<long long>(std::time(nullptr)) - 23 * 3600;
                save_app_state();
                log(std::string("Daily update check failed: ") + error.what());
            } else {
                state_.update = {UpdateStatus::Failed, "", error.what()};
                show(error.what(), true); // Updates says "Check failed"
            }
        }
        if (panel_) panel_->invalidate();
    }

    // The Installing button fills as the download runs. Whole percents are enough to redraw for.
    if (install_job_.valid() && std::abs(install_progress_ - state_.update_progress) >= 0.01f) {
        state_.update_progress = install_progress_;
        if (panel_) panel_->invalidate();
    }
    if (ready(install_job_)) {
        const auto version = latest_ ? latest_->version : "";
        try {
            install_job_.get();
            // The Restart button in Updates starts the new version now. Otherwise SteamVR starts it at its
            // next launch.
            log("Installed KnockThru " + version);
            state_.update = {UpdateStatus::Installed, version, ""};
        } catch (const std::exception& error) {
            std::string reason = error.what();
            if (!reason.empty() && reason.back() != '.') reason += '.';
            state_.update = {UpdateStatus::Failed, version, error.what()};
            state_.update_notice = UpdateNotice{true,
                "Version " + version + " was not installed. " + reason + " You still have version " + kVersion
                    + "."};
            log("Update not installed: " + reason);
        }
        if (panel_) panel_->invalidate();
    }

    // knockthru-ctl stops this process within seconds, so one still running after 30 s missed its restart.
    if (restart_started_ >= 0 && t - restart_started_ > 30) {
        restart_started_ = -1;
        log("Restart after the update did not happen");
        restart_failed(latest_ ? latest_->version : "");
        if (panel_) panel_->invalidate();
    }
}

void App::draw_panel(double t) {
    if (!panel_) return;
    state_.busy = room_view_job_.valid() && room_view_job_toggles_;
    state_.paused = config_.paused;
    state_.sounds = config_.sounds;
    state_.knock_actions = config_.knock_actions;
    state_.peek_seconds = config_.peek_seconds;
    state_.tour = tour_;
    state_.logo = config_.logo;
    state_.santa_day = santa_day_;
    panel_->set_bar_icon(config_.classic_bar_icon, wears_santa_hat(config_.logo, santa_day_));
    state_.enabled = config_.detector.enabled;
    state_.finger = config_.detector.finger;
    state_.app_blocked = config_.blocked_apps.count(state_.app_key) > 0;
    state_.debug = &debug_.view;
    state_.advanced_warning_off = config_.advanced_warning_off;
    state_.calibration = calibration_;
    panel_->draw(state_, t);
}

// Hands the detector's candidates and finished sequences to the debug model. The detector keeps them only
// while Advanced is open.
void App::feed_debug(const Handled& handled) {
    if (!debug_.open) return;
    const auto candidates = detector_.take_candidates();
    const auto sequences = detector_.take_sequences();
    for (const auto& candidate : candidates) {
        // The graph's line follows only a Too light spike the feed shows.
        if (debug_.model.add_candidate(candidate) && candidate.verdict == Verdict::BelowPeak)
            debug_.too_light = std::make_pair(candidate.knock.t, candidate.threshold);
    }
    // Only an Action sequence reaches handle_knocks, so only it has an outcome.
    for (const auto& sequence : sequences)
        debug_.model.add_set(sequence,
            sequence.verdict == SequenceVerdict::Action ? handled.outcome : SetOutcome::NoAction,
            handled.action);
}

// Steps, undoes, saves, or restores the detector numbers Advanced tunes.
void App::tune_detector(const PanelClick& click) {
    if (calibrator_) {
        show("Tuning waits until the calibration ends");
        return;
    }
    auto live = detector_.config();
    switch (click.command) {
    case PanelCommand::TuneDown:
    case PanelCommand::TuneUp:
        step_tunable(live, click.tunable, click.command == PanelCommand::TuneUp ? 1 : -1);
        detector_.set_config(live);
        break;
    case PanelCommand::UndoTuning: detector_.set_config(config_.detector); break;
    case PanelCommand::KeepTuning: {
        // Loading puts calibrated peaks back inside their limits, so the saved numbers can differ from the
        // tuned ones. The detector takes what was saved, and the message says when that differs.
        if (!save([&] { save_detector(live, config_); }, false)) break;
        const auto rows = tunables(live, config_);
        const bool moved =
            std::any_of(rows.begin(), rows.end(), [](const Tunable& row) { return row.changed(); });
        show(moved ? "Detector settings saved. Some numbers changed to fit their limits"
                   : "Detector settings saved");
        break;
    }
    case PanelCommand::RestoreDefaults:
        if (save(restore_detector_defaults, false)) show("Knock numbers restored to the defaults");
        break;
    default: break;
    }
}

void App::fill_debug_view(double t) {
    auto& d = debug_;
    auto& view = d.view;
    for (std::size_t i = 0; i < view.accel.size(); ++i)
        view.accel[i] = d.model.accel(static_cast<Device>(i), t, DebugModel::kGraphSeconds);

    const auto& feed = d.model.feed();
    view.last.reset();
    view.recent.clear();
    if (!feed.empty()) {
        view.last = feed.back();
        for (auto it = std::next(feed.rbegin()); it != feed.rend() && view.recent.size() < 3; ++it)
            view.recent.push_back(*it);
    }

    // The graph's line is the peak the newest feed entry missed, when that entry is a Too light spike.
    // Otherwise it is the peak a surface knock needs now.
    const bool missed = d.too_light && view.last && view.last->t == d.too_light->first;
    view.threshold = missed ? d.too_light->second : detector_.config().controller_peak;
    view.set_knocks = static_cast<int>(std::min<std::size_t>(3, detector_.sequence().size()));
    view.tunables = tunables(detector_.config(), config_);

    if (t >= d.next_usage) {
        d.next_usage = t + 1;
        d.cpu_text = number(d.cpu.sample(), 1) + "%";
        const auto power = battery_mw();
        d.battery_text = power ? std::to_string(std::lround(*power)) + " mW" : "Plugged in";
    }
    StatusRow game{"Game", state_.game_name(), "", false};
    if (game.value.empty()) game.value = "None";
    StatusRow passthrough{"Passthrough", "Checking", "", false};
    if (!state_.room_view_error.empty()) {
        passthrough = {"Passthrough", "Error", state_.room_view_error, true};
    } else if (state_.busy) {
        passthrough.value = "Switching";
    } else if (state_.room_view) {
        passthrough.value = *state_.room_view ? "On" : "Off";
    }
    std::string port_text =
        room_view_ms_ ? std::to_string(std::lround(*room_view_ms_)) + " ms" : "Not read yet";
    if (room_view_failed_) port_text = room_view_ms_ ? "Failed after " + port_text : "Failed";
    const StatusRow port{"Debug port", port_text, "Switches passthrough", room_view_failed_};
    const double rate = std::max(d.model.pose_rate(Device::Left, t), d.model.pose_rate(Device::Right, t));
    view.status = {game, passthrough, port,
        {"Pose rate", std::to_string(std::lround(rate)) + "/s", "", false}, {"CPU", d.cpu_text, "", false},
        {"Battery", d.battery_text, "", false}};
}

// Advanced counts as open while the dashboard shows it. While open, it fills the view at most 30 times a
// second, and the dashboard tab draws it.
void App::update_debug(double t) {
    if (!panel_) return;
    const bool open = panel_->visible() && panel_->debug_open();
    if (open != debug_.open) {
        debug_ = DebugParts();
        debug_.open = open;
        if (open) {
            read_room_view();
            // Advanced shows every message. One left from another screen would read as a result here.
            if (!state_.message_is_error) state_.message.clear();
        }
    }
    if (open && t >= debug_.next_fill) {
        debug_.next_fill = t + 1.0 / 30;
        fill_debug_view(t);
    }
}

#ifdef KNOCKTHRU_TEST_HOOK
// While a replay runs, its poses due by `t` replace the live ones.
void App::replay_poses(double t) {
    if (replay_.empty()) return;
    samples_.clear();
    while (!replay_.empty() && replay_.front().t <= t) {
        samples_.push_back(replay_.front());
        replay_.pop_front();
    }
}

// Development builds only (KNOCKTHRU_TEST_HOOK). Runs each line appended to
// ~/.config/knockthru/test-commands, so a script can drive the app over SSH:
//   open | close             the dashboard opens or closes the panel
//   click X Y                the laser pointer clicks panel pixel (X, Y), from the top left
//   press COMMAND [KIND]     a panel button by its PanelCommand name, such as CheckUpdate
//   knock KIND PEAK APPROACH one knock, with its spike in m/s^2 and approach speed in m/s
//   action KIND COUNT        a double (2) or triple (3) knock
//   snapshot PATH            saves the panel as a PNG
//   replay PATH FROM TO      plays seconds FROM to TO of a .csv.gz knock recording in place of the live poses
// KIND is together, surface, headset, or finger. For `action`, surface_right is a right hand surface knock.
// The sidebar items are at x 148: `click 148 Y` with Y 158 (Home), 250 (Knocks), 326 (Actions), 418
// (General), 494 (Updates), or 586 (Advanced). On the Advanced warning, `click 900 441` flips "Don't remind
// me" and `click 812 551` opens. `click X 68` then picks a tab, with X 780 (Live), 932 (Tuning), or 1084
// (Status). Reopens the file for each read, because glibc keeps a stream at end of file once it got there, so
// an open stream never sees lines added later.
void App::run_test_commands(double t, std::deque<Knock>& knocks, std::optional<KnockEvent>& event) {
    std::error_code error;
    const auto size = fs::file_size(test_commands_, error);
    if (error || size <= test_read_) return;
    std::ifstream file(test_commands_, std::ios::binary);
    file.seekg(static_cast<std::streamoff>(test_read_));
    std::string text(size - test_read_, '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    const auto end = text.rfind('\n'); // a line still being written waits for the next loop
    if (end == std::string::npos) return;
    test_read_ += end + 1;
    std::istringstream lines(text.substr(0, end));
    for (std::string line; std::getline(lines, line);)
        if (!line.empty()) run_test_command(line, t, knocks, event);
}

void App::run_test_command(
    const std::string& line, double t, std::deque<Knock>& knocks, std::optional<KnockEvent>& event) {
    static const std::map<std::string, PanelCommand> commands{{"RoomView", PanelCommand::RoomView},
        {"Style", PanelCommand::Style}, {"Pause", PanelCommand::Pause}, {"Kind", PanelCommand::Kind},
        {"TurnOnKind", PanelCommand::TurnOnKind}, {"Finger", PanelCommand::Finger},
        {"BlockApp", PanelCommand::BlockApp}, {"Calibrate", PanelCommand::Calibrate},
        {"CancelCalibration", PanelCommand::CancelCalibration},
        {"SaveCalibration", PanelCommand::SaveCalibration}, {"Sounds", PanelCommand::Sounds},
        {"StartTour", PanelCommand::StartTour}, {"TourNext", PanelCommand::TourNext},
        {"TourBack", PanelCommand::TourBack}, {"TourSkip", PanelCommand::TourSkip},
        {"FactoryReset", PanelCommand::FactoryReset}, {"CheckUpdate", PanelCommand::CheckUpdate},
        {"InstallUpdate", PanelCommand::InstallUpdate}, {"RestartForUpdate", PanelCommand::RestartForUpdate},
        {"DismissUpdateNotice", PanelCommand::DismissUpdateNotice}, {"ShowReport", PanelCommand::ShowReport},
        {"CloseReport", PanelCommand::CloseReport}, {"SaveReport", PanelCommand::SaveReport},
        {"RecordKnocks", PanelCommand::RecordKnocks}};
    log("Test: " + line);
    std::istringstream in(line);
    std::string verb, name;
    in >> verb;
    // The kind, and whether it is a finger knock.
    const auto kind_of = [&](const std::string& text) {
        if (text == "finger") return std::pair{KnockKind::Headset, true};
        const auto kind = parse_knock_kind(text);
        if (!kind) throw std::runtime_error("unknown knock kind " + text);
        return std::pair{*kind, false};
    };
    try {
        if (!panel_ && verb != "knock" && verb != "action")
            throw std::runtime_error("the panel did not load");
        if (verb == "open") {
            panel_->test_open();
        } else if (verb == "close") {
            panel_->test_close();
        } else if (verb == "click") {
            float x = 0, y = 0;
            if (!(in >> x >> y)) throw std::runtime_error("click needs X and Y");
            panel_->test_click(x, y);
        } else if (verb == "press") {
            in >> name;
            const auto command = commands.find(name);
            if (command == commands.end()) throw std::runtime_error("unknown command " + name);
            PanelClick click{command->second};
            if (std::string kind; in >> kind) std::tie(click.kind, click.finger) = kind_of(kind);
            panel_->test_press(click);
        } else if (verb == "knock") {
            double peak = 0, approach = 0;
            if (!(in >> name >> peak >> approach)) throw std::runtime_error("knock needs KIND PEAK APPROACH");
            const auto [kind, finger] = kind_of(name);
            int source = 2; // the right controller, for a surface knock
            if (kind == KnockKind::Together) source = -1;
            if (kind == KnockKind::Headset) source = 0;
            knocks.push_back(Knock{t, kind, source, {0, 0, 0}, peak, 0, approach, finger});
        } else if (verb == "action") {
            int count = 0;
            if (!(in >> name >> count) || (count != 2 && count != 3))
                throw std::runtime_error("action needs KIND 2 or 3");
            const bool right = name == "surface_right";
            const auto [kind, finger] = kind_of(right ? "surface" : name);
            event = KnockEvent{t, kind, count, finger, right ? static_cast<int>(Device::Right) : -1};
        } else if (verb == "replay") {
            std::string path;
            double from = 0, to = 0;
            if (!(in >> path >> from >> to)) throw std::runtime_error("replay needs PATH FROM TO");
            FILE* pipe = popen(("gzip -dc '" + path + "'").c_str(), "r");
            if (!pipe) throw std::runtime_error("cannot read " + path);
            replay_.clear();
            char buffer[512];
            while (std::fgets(buffer, sizeof buffer, pipe)) {
                std::stringstream row(buffer);
                std::vector<std::string> f;
                for (std::string field; std::getline(row, field, ',');) f.push_back(field);
                if (f.size() < 12 || f[2] != "1") continue; // the header, or an untracked pose
                const double at = std::stod(f[0]);
                if (at < from || at > to) continue;
                const Device device = f[1] == "hmd" ? Device::Hmd
                    : f[1] == "left"                ? Device::Left
                                                    : Device::Right;
                replay_.push_back({device, at - from + t, {std::stod(f[3]), std::stod(f[4]), std::stod(f[5])},
                    {std::stod(f[6]), std::stod(f[7]), std::stod(f[8])},
                    {std::stod(f[9]), std::stod(f[10]), std::stod(f[11])}});
            }
            pclose(pipe);
            log("Replaying " + std::to_string(replay_.size()) + " poses");
        } else if (verb == "snapshot") {
            std::string path;
            std::getline(in >> std::ws, path);
            if (!panel_->test_snapshot(state_, t, path)) throw std::runtime_error("cannot write " + path);
        } else {
            throw std::runtime_error("unknown test command");
        }
    } catch (const std::exception& error) {
        log(std::string("Test failed: ") + error.what());
    }
}
#endif

void App::save_app_state() {
    try {
        save_state(app_state_);
    } catch (const std::exception& error) {
        log(std::string("State not saved: ") + error.what());
    }
}

// Modification times, to notice an edit.
std::string App::config_stamp() const {
    std::string stamp;
    for (const auto& path : config_files_) {
        std::error_code error;
        stamp += std::to_string(
                     static_cast<long long>(fs::last_write_time(path, error).time_since_epoch().count()))
            + ",";
    }
    return stamp;
}

void App::show(const std::string& message, bool error) {
    log(message);
    if (error) last_error_ = message;
    state_.message = message;
    state_.message_is_error = error;
    state_.calibration_saved.reset();
    if (panel_) panel_->invalidate();
}

void App::reload(bool keep) {
    const auto saved = config_.detector;
    // The files that load count even when one fails, so the next toggle starts from what was saved.
    std::string error;
    config_ = load_config_or_defaults(install_directory(), error);
    stamp_ = config_stamp();
    if (!calibrator_) {
        auto next = config_.detector;
        if (keep) keep_tuning(next, detector_.config(), saved);
        detector_ = KnockDetector(next);
    }
    note_calibrated();
    if (!error.empty()) throw std::runtime_error(error);
}

// Which ways have a calibration and which were tuned by hand, for the Knocks page.
void App::note_calibrated() {
    try {
        auto calibration = load_calibration();
        for (int card = 0; card < 4; ++card)
            state_.calibrated[card] =
                calibration.at(static_cast<KnockKind>(std::min(card, 2)), card == 3).has_value();
    } catch (const std::exception& error) {
        state_.calibrated = {}; // the app skips a calibration file it cannot read
        log(error.what());
    }
    // Each way's strength, by card. Advanced saves only the numbers it changed, so a strength from the user's
    // config.json was set by hand.
    static constexpr const char* kStrengths[4] = {
        "confirmed_peak", "controller_peak", "headset_knock_peak", "finger_peak"};
    const DetectorConfig defaults;
    for (int card = 0; card < 4; ++card) {
        const auto source = config_.detector_sources.find(kStrengths[card]);
        const auto member = detector_member(kStrengths[card]);
        state_.tuned[card] = !state_.calibrated[card] && source != config_.detector_sources.end()
            && source->second == Source::User && config_.detector.*member != defaults.*member;
    }
}

// SteamVR's dashboard click. Steam already clicks when the Room View button
// is pressed, so a double knock and the panel's Room View button stay silent.
void App::play_click() {
    if (config_.sounds) knockthru::play_click();
}

void App::prepare_click() {
    if (config_.sounds) knockthru::prepare_click();
}

// A new tour counts kinds calibrated earlier as done, so a replay only asks for the rest.
void App::start_tour() {
    tour_.emplace();
    note_calibrated();
    tour_->calibrated = state_.calibrated;
}

void App::read_room_view() {
    if (room_view_job_.valid()) return;
    const RoomView room_view(config_.debug_port);
    room_view_job_toggles_ = false;
    room_view_started_ = clock_.now();
    room_view_job_ =
        std::async(std::launch::async, [room_view] { return RoomViewResult{room_view.active(), ""}; });
}

void App::read_opaque() {
    try {
        state_.opaque = read_style() == RoomViewStyle::Opaque;
    } catch (const std::exception&) {
        state_.opaque.reset();
    }
}

bool App::toggle_room_view(const std::string& why, std::optional<bool> to) {
    if (room_view_job_.valid() && room_view_job_toggles_) {
        log("Ignored" + why + ": passthrough is still switching");
        return false;
    }
    // A plain read still running moves into the new job, which waits for it on its own thread. A hung debug
    // port then holds up only the switch, never this loop.
    auto read = std::move(room_view_job_);
    const RoomView room_view(config_.debug_port);
    room_view_job_toggles_ = true;
    room_view_started_ = clock_.now();
    room_view_job_ = std::async(std::launch::async, [room_view, why, to, read = std::move(read)] {
        if (read.valid()) read.wait();
        if (to && room_view.active() == *to)
            return RoomViewResult{
                *to, std::string("Passthrough already ") + (*to ? "on" : "off") + why, false};
        const bool on = room_view.toggle();
        return RoomViewResult{on, std::string("Passthrough ") + (on ? "on" : "off") + why};
    });
    return true;
}

// One buzz after a double, two after a triple, three on failure. Returns whether the action started.
bool App::run_action(KnockAction action, const KnockEvent& event, const std::string& why, double t) {
    const int buzzes = event.count - 1;
    const auto tick_tour = [&] {
        if (!tour_) return;
        if (tour_->step == Step::Double && event.count == 2) tour_->double_t = t;
        if (tour_->step == Step::Triple && event.count == 3) tour_->triple_t = t;
    };
    switch (action) {
    case KnockAction::Passthrough:
        if (toggle_room_view(why)) {
            // Buzz now, because the switch can take a second. A failure buzzes 3 times later.
            haptics_.buzz(buzzes, t);
            tick_tour();
            return true;
        }
        return false;
    case KnockAction::Style:
    case KnockAction::PerfGraph: {
        // Steam clicks when passthrough switches, so KnockThru clicks only for these.
        const bool changed = toggle_setting(action, why);
        if (changed) play_click();
        haptics_.buzz(changed ? buzzes : 3, t);
        if (changed) tick_tour();
        return changed;
    }
    case KnockAction::Dashboard:
        if (!vr::VROverlay()->IsDashboardVisible()) {
            vr::VROverlay()->ShowDashboard("valve.steam.gamepadui.main"); // Steam's own tab
            show("Dashboard open" + why);
        } else if (hide_dashboard_job_.valid()) {
            log("Ignored" + why + ": the dashboard is still closing");
            return false;
        } else {
            const RoomView bar(config_.debug_port);
            hide_dashboard_job_ = std::async(std::launch::async, [bar] { bar.hide_dashboard(); });
            show("Dashboard closed" + why);
        }
        haptics_.buzz(buzzes, t);
        return true;
    case KnockAction::Recenter:
        vr::VRChaperone()->ResetZeroPose(vr::TrackingUniverseStanding);
        show("Recentered" + why);
        haptics_.buzz(buzzes, t);
        return true;
    case KnockAction::Peek:
        if (state_.room_view == true) {
            log("Ignored" + why + ": passthrough is already on");
            haptics_.buzz(3, t);
            return false;
        }
        if (!toggle_room_view(why, true)) return false;
        peek_end_ = t + config_.peek_seconds;
        haptics_.buzz(buzzes, t);
        return true;
    case KnockAction::None: log("Ignored" + why + ": Knock actions says do nothing"); return false;
    }
    return false;
}

// Toggles the room view style for Style, or the performance graph for PerfGraph.
bool App::toggle_setting(KnockAction action, const std::string& why) {
    const bool style = action == KnockAction::Style;
    const std::string label = style ? "Style" : "Performance graph";
    try {
        std::string now;
        if (style) {
            const auto next = toggle_style();
            state_.opaque = next == RoomViewStyle::Opaque;
            now = to_string(next);
        } else {
            now = toggle_perf_overlay() ? "on" : "off";
        }
        show(label + " " + now + why);
        return true;
    } catch (const std::exception& error) {
        show(label + " not changed: " + error.what(), true);
        return false;
    }
}

// Runs `write`, then reloads the settings. Shows the error if either throws, and returns whether both worked.
bool App::save(const std::function<void()>& write, bool keep) {
    try {
        write();
    } catch (const std::exception& error) {
        show(std::string("Settings not saved: ") + error.what(), true);
        return false;
    }
    try {
        reload(keep);
        return true;
    } catch (const std::exception& error) {
        show(std::string("Settings saved, but a settings file did not load: ") + error.what(), true);
        return false;
    }
}

void App::start_check() {
    check_job_ = std::async(std::launch::async,
        [work = update_work_, cancel = &cancel_downloads_] { return fetch_latest_release(work, cancel); });
}

// The new files stay in place when a restart fails, so Updates keeps its Restart button.
void App::restart_failed(const std::string& version) {
    state_.update = {UpdateStatus::Installed, version, ""};
    state_.update_notice = UpdateNotice{true,
        "Version " + version
            + " is installed, but KnockThru did not restart. Press Restart in Updates to try again, or "
              "restart SteamVR."};
}

// Keeps each unsaved tuned number whose saved value the calibration left alone.
void App::end_calibration() {
    calibrator_.reset();
    calibration_.reset();
    auto next = config_.detector;
    keep_tuning(next, live_before_calibration_, saved_before_calibration_);
    detector_ = KnockDetector(next);
}

std::string App::room_view_text() const {
    return !state_.room_view_error.empty() ? state_.room_view_error
        : !state_.room_view                ? "not read yet"
        : *state_.room_view                ? "on"
                                           : "off";
}

} // namespace

int run_app() {
    open_log();
    log(std::string("KnockThru ") + kVersion + " starting");
#ifdef KNOCKTHRU_TEST_HOOK
    // The version named in this file stops at start, so scripts/frame-check.sh can test the update rollback.
    if (std::string version;
        std::ifstream(user_directory() / "test-fail-start") >> version && version == kVersion) {
        log("Test: stopping at start, as test-fail-start asks");
        return 1;
    }
#endif
    VrSession session(vr::VRApplication_Overlay, true);
    log("SteamVR " + steamvr_version());
    App().run();
    return 0;
}

} // namespace knockthru
