#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace knockthru {

// GitHub redirects this to the newest v* release's manifest.
constexpr const char* kLatestManifestUrl =
    "https://github.com/VioletTides/KnockThru/releases/latest/download/knockthru.framedrop.json";

// One version's entry in whats-new.md.
struct VersionNotes {
    std::string version;
    std::vector<std::string> notes;
    bool operator==(const VersionNotes&) const = default;
};

struct Release {
    std::string version; // from the ZIP name, knockthru-X.Y.Z-linux-arm64.zip
    std::string url;
    std::string sha256;
    std::vector<VersionNotes> whats_new = {}; // the release's whats-new.md, empty if it could not be read
};

// Compares number by number, like strcmp: 0.2.0 < 0.10.1-rc1 < 0.10.1.
int compare_versions(const std::string& a, const std::string& b);

// Reads whats-new.md: "## X.Y.Z" starts a version, and "- " starts a note under it. Other lines are skipped.
std::vector<VersionNotes> parse_whats_new(const std::string& text);

// The versions newer than `from`, up to and including `to`, newest first. An empty `from` means an older
// KnockThru that did not record its version, so every version up to `to` counts.
std::vector<VersionNotes> notes_between(
    const std::vector<VersionNotes>& all, const std::string& from, const std::string& to);

// Where `version`'s whats-new.md lives: beside `manifest_url` when that is not the GitHub manifest, so a
// test release brings its own, otherwise in the GitHub repository at the version's tag.
std::string whats_new_url(const std::string& version, const std::string& manifest_url = kLatestManifestUrl);

// Throws without a usable ZIP entry. ZIP URLs must be HTTPS, or file:// with `allow_local`.
Release parse_manifest(const std::string& text, bool allow_local = false);

struct Canceled : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Runs a program from PATH without a shell, output to /dev/null, and returns its exit
// code, -1 if it never started, or -2 if `cancel` stopped it. With `cancel`, it polls
// every 50 ms and calls `on_poll` each time.
int run_program(const std::vector<std::string>& args, const std::atomic<bool>* cancel = nullptr,
    const std::function<void()>& on_poll = {});

// In its own session, so it outlives this process.
void start_detached(const std::vector<std::string>& args);

// Fetches the manifest with curl. KNOCKTHRU_UPDATE_MANIFEST replaces the GitHub URL,
// to test a release before it is published, and may point at file:// manifests and ZIPs.
// It then fetches the release's whats-new.md, and a failure there only leaves `whats_new` empty.
Release fetch_latest_release(const std::filesystem::path& work, const std::atomic<bool>* cancel = nullptr);

// Downloads, checks the SHA-256, unpacks, then calls replace_files. `cancel` can stop the
// download and unpack (Canceled, nothing changed) but never the swap, so it cannot stop
// halfway. `progress` runs 0 to 1, and the download is the first 0.9.
void install_release(const Release& release, const std::filesystem::path& install_directory,
    const std::filesystem::path& work, const std::atomic<bool>* cancel = nullptr,
    std::atomic<float>* progress = nullptr);

// Writes each file beside its target under a temporary name and renames it over, so a
// running binary keeps its old inode and a failed copy changes nothing. Extra files in
// `install` stay. Throws unless knockthru-ctl is a byte-identical copy of knockthru.
// The files it replaces stay in previous_directory(install), for restore_previous.
void replace_files(const std::filesystem::path& staging, const std::filesystem::path& install);

// The new app deletes this folder once it has run kKeepUpdateSeconds. knockthru-ctl --install
// waits up to kRollbackWaitSeconds for that, and otherwise calls restore_previous.
inline constexpr double kKeepUpdateSeconds = 10;
inline constexpr int kRollbackWaitSeconds = 30;
std::filesystem::path previous_directory(const std::filesystem::path& install);

// Moves the files replace_files kept back into `install`, then deletes previous_directory.
// Files the update added stay. Returns false when there was nothing to restore.
bool restore_previous(const std::filesystem::path& install);

} // namespace knockthru
