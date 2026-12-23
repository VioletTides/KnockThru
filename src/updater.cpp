#include "updater.hpp"

#include "config.hpp"
#include "job.hpp"
#include "steamvr.hpp"

#include <cmath>
#include <fstream>
#include <sstream>

namespace knockthru {

namespace fs = std::filesystem;

Updater::Updater(PanelState& state) : state_(state), work_(user_directory() / "update") {
    std::ifstream notes(install_directory() / "whats-new.md");
    std::stringstream text;
    text << notes.rdbuf();
    installed_notes_ = parse_whats_new(text.str());
    state_.release_notes = installed_notes_;
}

void Updater::show_updated(const std::string& from) {
    state_.update = {Status::Updated, from, ""};
    const auto had = from.empty() ? "" : " You had version " + from + ".";
    state_.update_notice = UpdateNotice{false, std::string("You now have version ") + kVersion + "." + had};
    state_.whats_new = notes_between(state_.release_notes, from, kVersion);
}

void Updater::show_rolled_back(const std::string& from) {
    state_.update_notice = UpdateNotice{
        true, "Version " + from + " did not start, so you are back on version " + kVersion + "."};
    log("Back on " + std::string(kVersion) + " after " + from + " did not start");
}

void Updater::check() {
    if (install_job_.valid() || (check_job_.valid() && !automatic_)) return;
    automatic_ = false;
    state_.update = {Status::Checking, "", ""};
    // A daily check already running answers this press too.
    if (!check_job_.valid()) start_check();
}

void Updater::check_daily() {
    automatic_ = true;
    log("Daily update check");
    start_check();
}

void Updater::install() {
    if (!latest_ || !idle()) return;
    log("Installing KnockThru " + latest_->version + " from " + latest_->url);
    if (!kept_) delete_previous(); // the files this install replaces are the next version's rollback
    state_.update.status = Status::Installing;
    progress_ = 0;
    install_job_ = std::async(
        std::launch::async, [release = *latest_, work = work_, cancel = &cancel_, progress = &progress_] {
            install_release(release, install_directory(), work, cancel, progress);
        });
}

void Updater::restart(double t) {
    if (state_.update.status != Status::Installed) return;
    log("Restarting into KnockThru " + state_.update.latest);
    try {
        // knockthru-ctl --install stops this process and starts the new one.
        start_detached({(install_directory() / "knockthru-ctl").string(), "--install"});
        state_.update.status = Status::Restarting;
        restart_started_ = t;
    } catch (const std::exception& error) {
        log(std::string("Restart failed: ") + error.what());
        restart_failed(state_.update.latest);
    }
}

void Updater::keep_update(double t) {
    if (!kept_ && t > kKeepUpdateSeconds) delete_previous();
}

void Updater::delete_previous() {
    kept_ = true;
    std::error_code ignored;
    if (fs::remove_all(previous_directory(install_directory()), ignored) > 0)
        log("Keeping the update: KnockThru " + std::string(kVersion) + " is running");
}

Updater::Polled Updater::poll(double t) {
    Polled polled;
    if (ready(check_job_)) take_check(polled);
    // The Installing button fills as the download runs. Whole percents are enough to redraw for.
    if (install_job_.valid() && std::abs(progress_ - state_.update_progress) >= 0.01f) {
        state_.update_progress = progress_;
        polled.changed = true;
    }
    if (ready(install_job_)) take_install(polled);
    // knockthru-ctl stops this process within seconds, so one still running after 30 s missed its restart.
    if (restart_started_ >= 0 && t - restart_started_ > 30) {
        restart_started_ = -1;
        log("Restart after the update did not happen");
        restart_failed(latest_ ? latest_->version : "");
        polled.changed = true;
    }
    return polled;
}

void Updater::take_check(Polled& polled) {
    polled.changed = true;
    try {
        const auto release = check_job_.get();
        const bool newer = compare_versions(release.version, kVersion) > 0;
        if (newer)
            latest_ = release;
        else
            latest_.reset();
        // What's new lists the ready version's notes above this version's.
        state_.release_notes =
            newer ? notes_between(release.whats_new, kVersion, release.version) : std::vector<VersionNotes>{};
        state_.release_notes.insert(
            state_.release_notes.end(), installed_notes_.begin(), installed_notes_.end());
        // An automatic check that finds nothing leaves the header as it was.
        if (newer || !automatic_)
            state_.update = {newer ? Status::Available : Status::Current, release.version, ""};
        log("Update check: " + release.version + (newer ? " is available" : " is the latest"));
    } catch (const std::exception& error) {
        if (automatic_) {
            polled.daily_failed = true;
            log(std::string("Daily update check failed: ") + error.what());
        } else {
            state_.update = {Status::Failed, "", error.what()};
            polled.error = error.what(); // Updates says "Check failed"
        }
    }
}

void Updater::take_install(Polled& polled) {
    polled.changed = true;
    const auto version = latest_ ? latest_->version : "";
    try {
        install_job_.get();
        // The Restart button in Updates starts the new version now. Otherwise SteamVR starts it at its
        // next launch.
        log("Installed KnockThru " + version);
        state_.update = {Status::Installed, version, ""};
    } catch (const std::exception& error) {
        std::string reason = error.what();
        if (!reason.empty() && reason.back() != '.') reason += '.';
        state_.update = {Status::Failed, version, error.what()};
        state_.update_notice = UpdateNotice{true,
            "Version " + version + " was not installed. " + reason + " You still have version " + kVersion
                + "."};
        log("Update not installed: " + reason);
    }
}

void Updater::start_check() {
    check_job_ = std::async(
        std::launch::async, [work = work_, cancel = &cancel_] { return fetch_latest_release(work, cancel); });
}

// The new files stay in place when a restart fails, so Updates keeps its Restart button.
void Updater::restart_failed(const std::string& version) {
    state_.update = {Status::Installed, version, ""};
    state_.update_notice = UpdateNotice{true,
        "Version " + version
            + " is installed, but KnockThru did not restart. Press Restart in Updates to try again, or "
              "restart SteamVR."};
}

} // namespace knockthru
