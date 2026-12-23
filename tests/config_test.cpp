// Config tests: settings, knock actions, the state file, detector sources, and saving, in a scratch user
// directory.
#include "check.hpp"
#include "calibrator.hpp"
#include "config.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

#include <unistd.h>

using namespace knockthru;
namespace fs = std::filesystem;

namespace {

// The tour flag, and factory reset deleting settings and calibration but not the log.
void reset_tests(const fs::path& user, const fs::path& install) {
    check(!expect_throw([] { reset_user_settings(); }), "reset with no files does not throw");

    check(!load_config(install).tour_done, "tour_done starts false");
    save_tour_done(true);
    check(load_config(install).tour_done, "save_tour_done(true) loads back");
    save_paused(true);
    check(load_config(install).tour_done, "saving another setting keeps tour_done");

    Calibration calibration;
    calibration.surface = KindCalibration{120, 0.5, {}, {}};
    save_calibration(calibration);
    std::ofstream(user / "application.log") << "log line\n";

    reset_user_settings();
    check(!fs::exists(user / "config.json"), "reset deletes config.json");
    check(!fs::exists(user / "calibration.json"), "reset deletes calibration.json");
    check(fs::exists(user / "application.log"), "reset keeps application.log");
    const auto after = load_config(install);
    check(!after.tour_done && !after.paused, "settings are back to defaults after reset");
    check(after.check_updates, "the daily update check is on by default");
}

// True or false settings, and the number settings rejecting values out of range.
void setting_tests(const fs::path& user, const fs::path& install) {
    check(load_config(install).peek_seconds == 10, "a peek lasts 10 s by default");
    std::ofstream(user / "config.json") << R"({"paused": true, "classic_bar_icon": true, "sounds": false,
        "tour_done": true, "check_updates": false})";
    const auto flags = load_config(install);
    check(flags.paused && flags.classic_bar_icon && !flags.sounds && flags.tour_done && !flags.check_updates,
        "every true or false setting loads from config.json");
    std::ofstream(user / "config.json") << R"({"sounds": "yes"})";
    check(expect_throw([&] { load_config(install); }, "sounds must be true or false"),
        "a setting that is not true or false is rejected");
    std::ofstream(user / "config.json", std::ios::trunc) << R"({"debug_port": 70000})";
    check(expect_throw([&] { load_config(install); }, "debug_port must be a whole number from 1 to 65535"),
        "a debug_port that is no port is rejected");
    std::ofstream(user / "config.json", std::ios::trunc)
        << R"({"peek_seconds": 30, "knock_actions": {"headset": {"2": "peek"}}})";
    const auto peek = load_config(install);
    check(
        peek.peek_seconds == 30 && peek.knock_actions.get(KnockKind::Headset, 2, false) == KnockAction::Peek,
        "peek_seconds and the peek action load from config.json");
    std::ofstream(user / "config.json", std::ios::trunc) << R"({"peek_seconds": 1})";
    check(expect_throw([&] { load_config(install); }, "peek_seconds must be a whole number from 2 to 60"),
        "a peek shorter than 2 s is rejected");
    for (const auto* edge :
        {R"({"peek_seconds": 2, "debug_port": 1})", R"({"peek_seconds": 60, "debug_port": 65535})"}) {
        std::ofstream(user / "config.json", std::ios::trunc) << edge;
        check(!expect_throw([&] { load_config(install); }), std::string("the range ends load: ") + edge);
    }
    for (const auto* bad : {R"({"peek_seconds": 61})", R"({"debug_port": 0})", R"({"debug_port": 65536})",
             R"({"debug_port": "8080"})"}) {
        std::ofstream(user / "config.json", std::ios::trunc) << bad;
        check(expect_throw([&] { load_config(install); }, "must be a whole number"),
            std::string("a number out of range is rejected: ") + bad);
    }
    fs::remove(user / "config.json");
}

// Apps where knocks do nothing: a user list replaces the installed one.
void blocked_app_tests(const fs::path& user, const fs::path& install) {
    fs::create_directories(install);
    std::ofstream(install / "config.json") << R"({"blocked_apps": ["steam.app.1"]})";
    check(load_config(install).blocked_apps == std::set<std::string>{"steam.app.1"},
        "blocked_apps loads from the install");
    const std::set<std::string> apps{"steam.app.2", "steam.app.3"};
    save_blocked_apps(apps);
    check(load_config(install).blocked_apps == apps, "saved blocked_apps replace the installed list");
    save_blocked_apps({});
    check(load_config(install).blocked_apps.empty(), "an empty list unblocks every app");
    for (const auto* bad : {R"({"blocked_apps": "steam.app.1"})", R"({"blocked_apps": [1]})"}) {
        std::ofstream(user / "config.json", std::ios::trunc) << bad;
        check(expect_throw([&] { load_config(install); }, "blocked_apps must be a list of app keys"),
            std::string("blocked_apps rejects ") + bad);
    }
    fs::remove(user / "config.json");
    fs::remove(install / "config.json");
}

// Keys the loader does not know: comments pass, and saving never touches a file with a bad key.
void unknown_key_tests(const fs::path& user, const fs::path& install) {
    std::ofstream(user / "config.json") << R"({"_note": "a comment", "sounds": false})";
    check(!load_config(install).sounds, "a key that starts with _ is a comment");
    const std::string bad = R"({"sound_": false})";
    std::ofstream(user / "config.json", std::ios::trunc) << bad;
    check(
        expect_throw([&] { load_config(install); }, "unknown setting sound_"), "an unknown key is rejected");
    check(expect_throw([] { save_paused(true); }, "unknown setting sound_")
            && read(user / "config.json") == bad,
        "a save leaves a file with an unknown key as it is");
    fs::remove(user / "config.json");
}

// The settings folder follows XDG_CONFIG_HOME when that is an absolute path, and HOME otherwise.
void user_directory_tests() {
    const std::string xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    const std::string old_home = home ? home : "";
    setenv("HOME", "/home/someone", 1);
    for (const auto* unusable : {"", "relative/config"}) {
        setenv("XDG_CONFIG_HOME", unusable, 1);
        check(user_directory() == "/home/someone/.config/knockthru",
            std::string("an unusable XDG_CONFIG_HOME falls back to HOME: \"") + unusable + "\"");
    }
    setenv("HOME", "", 1);
    check(expect_throw([] { user_directory(); }, "HOME is not set"), "an empty HOME is an error");
    if (home)
        setenv("HOME", old_home.c_str(), 1);
    else
        unsetenv("HOME");
    setenv("XDG_CONFIG_HOME", xdg.c_str(), 1);
}

// Finger knocks: off by default, on when knock_types lists "finger", and saved only while on.
void finger_type_tests(const fs::path& user, const fs::path& install) {
    check(!load_config(install).detector.finger, "finger knocks are off by default");
    std::ofstream(user / "config.json") << R"({"knock_types": ["headset", "finger"]})";
    const auto finger = load_config(install).detector;
    check(finger.finger && finger.enabled == std::array<bool, 3>{false, false, true},
        "knock_types finger turns on finger knocks");
    std::ofstream(user / "config.json", std::ios::trunc) << R"({"knock_types": ["elbow"]})";
    check(expect_throw([&] { load_config(install); }, "headset, and finger"),
        "the unknown knock kind error lists finger");
    save_knock_types({true, false, true}, true);
    const auto saved = load_config(install).detector;
    check(saved.finger && saved.enabled == std::array<bool, 3>{true, false, true},
        "save_knock_types keeps finger while it is on");
    save_knock_types({true, true, true}, false);
    check(read(user / "config.json").find("finger") == std::string::npos
            && !load_config(install).detector.finger,
        "save_knock_types never writes finger while it is off");
    fs::remove(user / "config.json");
}

// knock_actions: defaults, a partial table from the file, bad actions, and saving.
void knock_action_tests(const fs::path& user, const fs::path& install) {
    const auto defaults = load_config(install).knock_actions;
    check(defaults.is_default() && defaults.get(KnockKind::Headset, 2) == KnockAction::Passthrough
            && defaults.get(KnockKind::Headset, 3) == KnockAction::Style,
        "twice switches passthrough and thrice switches the style by default");
    std::ofstream(user / "config.json")
        << R"({"knock_actions": {"headset": {"3": "perf_graph"}, "surface": {"2": "none"}}})";
    const auto loaded = load_config(install).knock_actions;
    check(loaded.get(KnockKind::Headset, 3) == KnockAction::PerfGraph
            && loaded.get(KnockKind::Surface, 2) == KnockAction::None
            && loaded.get(KnockKind::Together, 3) == KnockAction::Style && !loaded.shared(3),
        "knock_actions loads, and kinds and counts it leaves out keep their default");
    check(loaded.get(KnockKind::Headset, 3, true) == KnockAction::PerfGraph
            && loaded.get(KnockKind::Headset, 2, true) == KnockAction::Passthrough,
        "without a finger entry, finger knocks do what headset knocks do");
    std::ofstream(user / "config.json", std::ios::trunc)
        << R"({"knock_actions": {"headset": {"3": "perf_graph"}, "finger": {"3": "none"}}})";
    const auto finger_actions = load_config(install).knock_actions;
    check(finger_actions.get(KnockKind::Headset, 3, true) == KnockAction::None
            && finger_actions.get(KnockKind::Headset, 3) == KnockAction::PerfGraph,
        "a finger entry sets finger knocks apart from headset knocks");
    for (const auto* bad : {R"({"knock_actions": {"headset": {"3": "fly"}}})",
             R"({"knock_actions": {"headset": {"4": "style"}}})",
             R"({"knock_actions": {"elbow": {"2": "style"}}})"}) {
        std::ofstream(user / "config.json", std::ios::trunc) << bad;
        check(expect_throw([&] { load_config(install); }, "knock_actions maps"),
            std::string("knock_actions rejects ") + bad);
    }
    fs::remove(user / "config.json");
    auto changed = KnockActions{};
    changed.set_all(3, KnockAction::PerfGraph);
    save_sounds(false);
    save_knock_actions(changed);
    check(load_config(install).knock_actions == changed && changed.shared(3) == KnockAction::PerfGraph,
        "save_knock_actions loads back");
    check(KnockActions::default_for(2) == KnockAction::Passthrough
            && KnockActions::default_for(3) == KnockAction::Style,
        "each count has its own default");
    for (int row = 0; row < kActionRows; ++row) {
        auto one_differs = changed;
        one_differs.set(row, 3, KnockAction::None);
        check(!one_differs.shared(3) && one_differs.shared(2) == KnockAction::Passthrough,
            "no action is shared when row " + std::to_string(row) + " differs");
    }
    changed.set(KnockKind::Headset, 2, KnockAction::None, true);
    save_knock_actions(changed);
    check(load_config(install).knock_actions == changed
            && load_config(install).knock_actions.get(KnockKind::Headset, 2) == KnockAction::Passthrough,
        "save_knock_actions keeps the finger row apart");
    check(read(user / "config.json").find("surface_") == std::string::npos,
        "save_knock_actions writes one surface entry while the hands match");
    changed.set(kRightHandRow, 2, KnockAction::Dashboard);
    save_knock_actions(changed);
    check(load_config(install).knock_actions == changed
            && read(user / "config.json").find("surface_right") != std::string::npos,
        "save_knock_actions writes each hand once the hands differ");
    std::ofstream(user / "config.json", std::ios::trunc)
        << R"({"sounds": false, "knock_actions": {"surface": {"2": "recenter"}, "surface_left": {"2": "none"}}})";
    const auto hands = load_config(install).knock_actions;
    check(hands.get(KnockKind::Surface, 2, false, static_cast<int>(Device::Left)) == KnockAction::None
            && hands.get(KnockKind::Surface, 2, false, static_cast<int>(Device::Right))
                == KnockAction::Recenter,
        "surface sets both hands, and a hand's own entry wins");
    save_knock_actions(KnockActions{});
    check(load_config(install).knock_actions.is_default() && !load_config(install).sounds
            && std::ifstream(user / "config.json")
            && read(user / "config.json").find("knock_actions") == std::string::npos,
        "saving the defaults removes knock_actions and keeps other settings");
    fs::remove(user / "config.json");
}

// The logo setting: automatic by default, saved, and rejecting unknown names.
void logo_tests(const fs::path& user, const fs::path& install) {
    check(load_config(install).logo == Logo::Automatic, "the logo is automatic by default");
    save_logo(Logo::SantaHat);
    check(load_config(install).logo == Logo::SantaHat, "save_logo loads back");
    save_logo(Logo::Automatic);
    check(read(user / "config.json").find("logo") == std::string::npos, "saving Automatic removes logo");
    std::ofstream(user / "config.json", std::ios::trunc) << R"({"logo": "reindeer"})";
    check(expect_throw([&] { load_config(install); }, "logo must be"), "logo rejects an unknown name");
    fs::remove(user / "config.json");
}

// state.json: defaults, SteamVR version changes, and a damaged file.
void state_tests(const fs::path& user) {
    AppState state = load_state();
    check(state.steamvr_version.empty() && state.last_update_check == 0 && !state.running,
        "state defaults without a file");
    check(note_steamvr_version(state, "2.18.2", "2026-10-15").empty() && state.steamvr_since == "2026-10-15",
        "the first SteamVR version is not a change");
    check(note_steamvr_version(state, "2.18.2", "2026-10-16").empty() && state.steamvr_since == "2026-10-15",
        "the same SteamVR version is not a change");
    check(note_steamvr_version(state, "2.19.0", "2026-10-20") == "2.18.2"
            && state.steamvr_previous == "2.18.2" && state.steamvr_since == "2026-10-20",
        "a new SteamVR version reports the old one");
    state.last_update_check = 1792000000;
    state.running = true;
    save_state(state);
    const auto loaded = load_state();
    check(loaded.steamvr_version == "2.19.0" && loaded.steamvr_previous == "2.18.2"
            && loaded.last_update_check == 1792000000 && loaded.running,
        "state survives a save and load");
    std::ofstream(user / "state.json") << "{}";
    check(!load_state().running, "a state file without running did not crash");
    std::ofstream(user / "state.json") << "not json";
    check(load_state().steamvr_version.empty(), "a damaged state file gives defaults");
}

// The Advanced warning flag, and Restore defaults keeping settings that are not detector numbers.
void restore_defaults_tests(const fs::path& user, const fs::path& install) {
    check(!load_config(install).advanced_warning_off, "the Advanced warning starts on");
    save_advanced_warning_off(true);
    check(load_config(install).advanced_warning_off, "Don't remind me saves");
    std::ofstream(user / "config.json") << R"({"sounds": false, "detector": {"merge_s": 0.06}})";
    std::ofstream(user / "calibration.json") << R"({"surface": {"peak": 30, "approach": 0.4}})";
    restore_detector_defaults();
    const auto restored = load_config(install);
    check(restored.detector.merge_s == DetectorConfig{}.merge_s && !restored.sounds
            && !fs::exists(user / "calibration.json"),
        "Restore defaults drops tuned and calibrated numbers and keeps other settings");
    fs::remove(user / "config.json");
}

// Which file each detector number comes from. Leaves surface and together calibrated for the tests after it.
void detector_source_tests(const fs::path& user, const fs::path& install) {
    fs::create_directories(install);
    std::ofstream(install / "config.json")
        << R"({"detector": {"max_gap_s": 0.3, "merge_s": 0.07, "partner_peak": 40}})";
    std::ofstream(user / "config.json") << R"({"detector": {"merge_s": 0.06, "same_spot": 0.05}})";
    Calibration calibration;
    calibration.surface = KindCalibration{90, 0.5, {}, {}};
    calibration.together = KindCalibration{45, 0.5, {}, {}};
    save_calibration(calibration);
    const auto loaded = load_config(install);
    const auto& sources = loaded.detector_sources;
    check(sources.size() == 20 && sources.at("headset_peak") == Source::Default,
        "every detector key has a source, and untouched keys are Default");
    check(sources.at("max_gap_s") == Source::Install, "an install value has the Install source");
    check(sources.at("merge_s") == Source::User && loaded.detector.merge_s == 0.06,
        "a user value overrides the install value and has the User source");
    check(sources.at("same_spot") == Source::User, "a user value has the User source");
    check(sources.at("controller_peak") == Source::Calibration && loaded.detector.controller_peak == 90
            && sources.at("confirmed_peak") == Source::Calibration
            && sources.at("headset_knock_peak") == Source::Default,
        "calibrated kinds have the Calibration source");
    check(sources.at("partner_peak") == Source::Calibration && loaded.detector.partner_peak == 30,
        "partner_peak is Calibration when calibration lowers it");
    calibration.together->peak = 90;
    save_calibration(calibration);
    check(load_config(install).detector_sources.at("partner_peak") == Source::Install,
        "partner_peak keeps its source when calibration leaves it");
    calibration.together->peak = 45;
    save_calibration(calibration);
}

// Saving tuned detector numbers, each to config.json or calibration.json.
void save_detector_tests(const fs::path& user, const fs::path& install) {
    std::ofstream(user / "config.json") << R"({"sounds": false, "detector": {"same_spot": 0.05}})";
    const auto loaded = load_config(install);
    auto tuned = loaded.detector;
    save_detector(tuned, loaded);
    check(read(user / "config.json").find("merge_s") == std::string::npos
            && read(user / "calibration.json").find("\"peak\": 90") != std::string::npos,
        "unchanged values are not written");
    tuned.max_gap_s = 0.33;
    tuned.controller_peak = 100;
    save_detector(tuned, loaded);
    const auto saved = load_config(install);
    check(saved.detector.max_gap_s == 0.33 && saved.detector_sources.at("max_gap_s") == Source::User,
        "a plain value goes to config.json");
    check(!saved.sounds && saved.detector.same_spot == 0.05, "saving a detector keeps the other keys");
    check(read(user / "config.json").find("controller_peak") == std::string::npos,
        "a calibrated peak stays out of config.json");
    check(saved.detector.controller_peak == 100
            && saved.detector_sources.at("controller_peak") == Source::Calibration,
        "a calibrated peak goes to calibration.json and loads back");
    check(load_calibration().surface->approach == 0.5, "saving a peak keeps the rest of the calibration");
    tuned = saved.detector;
    tuned.controller_peak = 10;
    save_detector(tuned, saved);
    check(load_config(install).detector.controller_peak == Calibrator::floor(KnockKind::Surface),
        "a calibrated peak under the floor loads back at the floor");
}

// A finger calibration sets finger_peak alone, and tuning finger_peak keeps it in calibration.json.
void finger_calibration_tests(const fs::path& user, const fs::path& install) {
    auto calibrated = load_calibration();
    calibrated.finger = KindCalibration{4.5, 0, {4.5, 7.5}, {}};
    save_calibration(calibrated);
    const auto loaded = load_config(install);
    check(load_calibration().finger->peaks.size() == 2 && loaded.detector.finger_peak == 4.5
            && loaded.detector_sources.at("finger_peak") == Source::Calibration
            && loaded.detector_sources.at("headset_peak") == Source::Default,
        "a finger calibration saves, loads, and sets finger_peak alone");
    auto tuned = loaded.detector;
    tuned.finger_peak = 1;
    save_detector(tuned, loaded);
    check(read(user / "config.json").find("finger_peak") == std::string::npos
            && load_config(install).detector.finger_peak == Calibrator::floor(KnockKind::Headset, true),
        "a tuned finger_peak goes to calibration.json and loads back at the finger floor");
    check(load_calibration().surface->approach == 0.5, "a finger calibration keeps the other kinds");
}

// A bad file is skipped, and the files that load still count.
void bad_file_tests(const fs::path& user, const fs::path& install) {
    std::ofstream(user / "config.json", std::ios::trunc) << R"({"sounds": false})";
    std::ofstream(user / "calibration.json", std::ios::trunc) << R"({"surface": {)";
    std::string error;
    const auto loaded = load_config_or_defaults(install, error);
    check(!loaded.sounds && error.find("calibration.json") != std::string::npos,
        "a bad calibration.json keeps the config.json settings");
    check(expect_throw([&] { load_config(install); }), "load_config throws on a bad file");
    std::ofstream(user / "calibration.json", std::ios::trunc) << R"({"surface": {"peak": 90}})";
    std::ofstream(user / "config.json", std::ios::trunc) << "{";
    error.clear();
    const auto calibrated = load_config_or_defaults(install, error);
    check(calibrated.detector_sources.at("controller_peak") == Source::Calibration
            && error.find("config.json") != std::string::npos,
        "a bad config.json keeps the calibration");
    fs::remove(user / "calibration.json");
    fs::remove(user / "config.json");
}

// A temp file that is a symlink to /dev/full fails every flush, like a full disk.
void failed_write_tests(const fs::path& user) {
    if (!fs::exists("/dev/full")) return;
    save_paused(false);
    const auto before = read(user / "config.json");
    fs::create_symlink("/dev/full", user / "config.json.tmp");
    check(expect_throw([] { save_paused(true); }), "a failed write throws");
    check(read(user / "config.json") == before, "a failed write keeps the old config.json");
    check(!fs::is_symlink(user / "config.json.tmp") && !fs::exists(user / "config.json.tmp"),
        "a failed write removes the temp file");
}

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("knockthru-config-test-" + std::to_string(getpid()));
    fs::remove_all(root);
    fs::create_directories(root);
    setenv("XDG_CONFIG_HOME", root.c_str(), 1);
    const auto user = user_directory();
    const auto install = root / "install"; // has no config.json, so defaults apply

    reset_tests(user, install);
    setting_tests(user, install);
    blocked_app_tests(user, install);
    unknown_key_tests(user, install);
    user_directory_tests();
    finger_type_tests(user, install);
    knock_action_tests(user, install);
    logo_tests(user, install);
    state_tests(user);
    restore_defaults_tests(user, install);
    detector_source_tests(user, install);
    save_detector_tests(user, install);
    finger_calibration_tests(user, install);
    bad_file_tests(user, install);
    failed_write_tests(user);

    fs::remove_all(root);
    return finish();
}
