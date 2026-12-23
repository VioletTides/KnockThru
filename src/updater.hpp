#pragma once

#include "panel.hpp"
#include "update.hpp"

#include <atomic>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

namespace knockthru {

// The resident app's update check, install, and restart into the new version. The check and the install
// run on their own threads, and poll() writes their results into the panel's update fields.
class Updater {
public:
    // What poll() found that the app acts on.
    struct Polled {
        bool changed = false; // the panel's update fields changed
        std::string error; // a check the user asked for failed
        bool daily_failed = false; // the daily check failed, so it should try again sooner
    };

    // Reads this version's whats-new.md into `state`.
    explicit Updater(PanelState& state);
    // Downloads stop when the app does, so quitting SteamVR never waits on one.
    // This runs before the members are destroyed, and the job futures wait for their jobs.
    ~Updater() { cancel_ = true; }
    Updater(const Updater&) = delete;

    bool idle() const { return !check_job_.valid() && !install_job_.valid(); }
    bool newer_known() const { return latest_.has_value(); } // ready to install, or installed already
    // `from` is the version before, or empty when it is unknown.
    void show_updated(const std::string& from);
    void show_rolled_back(const std::string& from);
    void check(); // the Check button
    void check_daily(); // fails quietly
    void install();
    void restart(double t);
    // Deletes the files the update replaced once this version has run kKeepUpdateSeconds.
    void keep_update(double t);
    Polled poll(double t);

private:
    using Status = UpdateView::Status;

    void delete_previous();
    void start_check();
    void restart_failed(const std::string& version);
    void take_check(Polled& polled);
    void take_install(Polled& polled);

    PanelState& state_;
    std::vector<VersionNotes> installed_notes_; // this version's whats-new.md
    std::atomic<bool> cancel_{false};
    std::atomic<float> progress_{0}; // 0 to 1, from the install job
    const std::filesystem::path work_;
    std::future<Release> check_job_;
    bool automatic_ = false; // the running check is the daily one, which never shows errors
    std::future<void> install_job_;
    std::optional<Release> latest_; // newer than this version
    double restart_started_ = -1; // when knockthru-ctl was asked to restart into the update
    bool kept_ = false; // the files an update replaced are gone, so no rollback
};

} // namespace knockthru
