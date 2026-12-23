// Update tests: version order, manifest parsing, SHA-256, the file swap, and the issue link,
// in a scratch directory. The install test reads a local ZIP through curl's file:// support.
#include "check.hpp"
#include "report.hpp"
#include "report_server.hpp"
#include "update.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace knockthru;
namespace fs = std::filesystem;

namespace {

std::string manifest(const std::string& url, const std::string& hash) {
    return R"({"schema": "framedrop.install/v1", "name": "KnockThru", "files": [{"url": ")" + url
        + R"(", "sha256": ")" + hash + R"("}]})";
}

// Fetches `url` into `out` through curl and returns curl's exit code.
int get(const std::string& url, const fs::path& out) {
    return run_program({"curl", "--fail", "--silent", "--max-time", "5", "--output", out.string(), url});
}

// Connects `fd` to the report server at `url`, an http://address:port/ link.
void connect_to(int fd, const std::string& url) {
    const auto rest = url.substr(7);
    const auto colon = rest.find(':');
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(std::stoi(rest.substr(colon + 1))));
    ::inet_pton(AF_INET, rest.substr(0, colon).c_str(), &address.sin_addr);
    ::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof address);
}

// The file's SHA-256 in lowercase hex, from sha256sum.
std::string sha256_of(const fs::path& file) {
    char hash[65] = {};
    if (FILE* pipe = ::popen(("sha256sum '" + file.string() + "'").c_str(), "r")) {
        if (std::fread(hash, 1, 64, pipe) != 64) hash[0] = 0;
        ::pclose(pipe);
    }
    return hash;
}

// The seconds `body` takes to run.
double timed(const std::function<void()>& body) {
    const auto start = std::chrono::steady_clock::now();
    body();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// Version order, including prerelease suffixes. Each pair is compared both ways.
void version_tests() {
    const std::vector<std::string> ordered{"0.2.0-alpha", "0.2.0-beta", "0.2.0-rc", "0.2.0-rc1", "0.2.0-rc2",
        "0.2.0-rc2b", "0.2.0-rc9.1", "0.2.0-rc9.2", "0.2.0-rc10", "0.2.0", "0.2.0.1", "0.9.9", "0.10.0",
        "1.0.0"};
    std::string wrong;
    for (std::size_t i = 0; i < ordered.size(); ++i)
        for (std::size_t j = i + 1; j < ordered.size(); ++j)
            if (compare_versions(ordered[i], ordered[j]) >= 0
                || compare_versions(ordered[j], ordered[i]) <= 0)
                wrong += " (" + ordered[i] + ", " + ordered[j] + ")";
    check(wrong.empty(), "versions sort by number, prereleases first" + wrong);
    check(compare_versions("0.2.0-rc2", "0.2.0-rc2") == 0, "0.2.0-rc2 equals itself");
    check(compare_versions("1.0", "1.0.0") == 0, "1.0 equals 1.0.0");
    check(compare_versions("0.2.0-rc02", "0.2.0-rc2") == 0, "0.2.0-rc02 equals 0.2.0-rc2");
}

// The FrameDrop manifest: its fields, and the URLs and hashes it rejects.
void manifest_tests() {
    const std::string hash(64, 'a');
    const auto url =
        "https://github.com/VioletTides/KnockThru/releases/download/v0.2.0/knockthru-0.2.0-linux-arm64.zip";
    const auto release = parse_manifest(manifest(url, hash));
    check(release.version == "0.2.0" && release.url == url && release.sha256 == hash,
        "manifest gives version, URL, and hash");
    check(expect_throw(
              [&] { parse_manifest(manifest("http://example.com/knockthru-0.2.0-linux-arm64.zip", hash)); }),
        "manifest rejects a plain HTTP URL");
    check(expect_throw([&] { parse_manifest(manifest(url, "ABC")); }), "manifest rejects a malformed hash");
    const auto local_zip = "file:///tmp/knockthru-0.2.0-linux-arm64.zip";
    check(expect_throw([&] { parse_manifest(manifest(local_zip, hash)); }),
        "manifest rejects a file:// ZIP by default");
    check(parse_manifest(manifest(local_zip, hash), true).version == "0.2.0",
        "manifest accepts a file:// ZIP for tests");
    check(expect_throw([] { parse_manifest("not json"); }), "manifest rejects invalid JSON");
}

// The issue link and the report text it carries.
void issue_link_tests() {
    check(issue_url({"0.1.0", "2.18.2", "on", ""})
            == "https://github.com/VioletTides/KnockThru/issues/"
               "new?template=bug.yml&version=0.1.0&steamvr=2.18.2&passthrough=on",
        "issue_url fills the bug form");
    check(issue_url({"0.1.0", "2.18.2", "on", "Style not changed"}).find("&last-error=Style%20not%20changed")
            != std::string::npos,
        "issue_url adds the last error");
    const auto page = report_page("text", "https://x.test/\"</script><b>", "/d", "");
    check(page.find("const link = \"https://x.test/\\\"<\\/script><b>\";") != std::string::npos,
        "report_page escapes the issue link inside its script");
    check(page.find("</script><b>") == std::string::npos, "the issue link cannot end the script");
    std::string big = "KnockThru: 0.1.0\n";
    for (int i = 0; i < 2000; ++i)
        big += "2026-10-15 21:50:36  log line " + std::to_string(i) + " with some padding text\n";
    const auto fitted = fit_report(big);
    check(fit_report("short\n") == "short\n", "fit_report keeps a short report");
    check(fitted.size() <= 60000, "fit_report stays under the limit: " + std::to_string(fitted.size()));
    check(fitted.rfind("KnockThru: 0.1.0\n", 0) == 0 && fitted.find("log line 1999 with") != std::string::npos
            && fitted.find("characters of older log lines cut") != std::string::npos,
        "fit_report keeps the start and the newest lines, and marks the cut");
    const auto long_url = issue_url({"0.1.0", "2.18.2", std::string(300, 'x'), ""});
    check(long_url.find(std::string(100, 'x')) != std::string::npos
            && long_url.find(std::string(101, 'x')) == std::string::npos,
        "issue_url cuts long fields to 100 characters");
}

// The report server answers its page and file, and nothing else. curl fetches them.
void report_server_tests(const fs::path& root) {
    ReportServer server("line one\n<b>log</b>\n", issue_url({"0.1.0", "2.18.2", "on", ""}));
    const auto page = root / "page.html", file = root / "report.txt", other = root / "other";
    fs::create_directories(root);
    check(server.url().rfind("http://", 0) == 0, "report server has an http link: " + server.url());
    check(get(server.url(), page) == 0 && read(page).find("&lt;b&gt;log&lt;/b&gt;") != std::string::npos,
        "report server serves the page with the report escaped");
    check(read(page).find("const link = "
                          "\"https://github.com/VioletTides/KnockThru/issues/new?template=bug.yml&version=")
            != std::string::npos,
        "report page opens the prefilled GitHub form");
    check(get(server.url() + "/report/knockthru-report.txt", file) == 0
            && read(file) == "line one\n<b>log</b>\n",
        "report server serves the report file");
    const auto base = server.url().substr(0, server.url().rfind('/'));
    check(get(base + "/0000000000000000", other) == 22, "report server refuses a wrong token");
    check(read(page).find("knockthru-report.zip") == std::string::npos,
        "report page has no report file link without a recording");
    check(get(server.url() + "/report/knockthru-report.zip", other) == 22,
        "report server has no report file yet");
    server.set_report("newer report\n");
    const auto recording = root / "knocks.csv.gz";
    write(recording, "gz bytes");
    server.set_recording(recording);
    check(get(server.url(), page) == 0 && read(page).find("Download the report file") != std::string::npos
            && read(page).find("newer report") != std::string::npos
            && read(page).find("id=\"go\"") == std::string::npos,
        "report page leads with the report file when there is a recording");
    const auto zip = root / "knockthru-report.zip", unpacked = root / "unpacked";
    {
        // Downloads keep the whole report, while the page's copy fits a GitHub issue.
        std::string big;
        for (int i = 0; i < 4000; ++i)
            big += "log line " + std::to_string(i) + " with padding to make it longer\n";
        server.set_report(big);
        const auto whole = root / "whole.txt";
        check(get(server.url() + "/report/knockthru-report.txt", whole) == 0 && read(whole) == big
                && get(server.url(), page) == 0 && read(page).size() < big.size(),
            "downloads keep the whole report, and the page's copy is shortened");
        server.set_report("newer report\n");
    }
    check(get(server.url() + "/report/knockthru-report.zip", zip) == 0
            && run_program({"unzip", "-q", "-o", zip.string(), "-d", unpacked.string()}) == 0
            && read(unpacked / "knockthru-report.txt") == "newer report\n"
            && read(unpacked / "knockthru-knocks.csv.gz") == "gz bytes",
        "the report file is a ZIP that unzip opens, with the report and the recording");
}

// A connection that sends nothing, like a browser's spare one, holds the server at most 300 ms.
void idle_connection_tests(const fs::path& root) {
    auto server = std::make_unique<ReportServer>("report\n", "https://example.com");
    const int idle = ::socket(AF_INET, SOCK_STREAM, 0);
    connect_to(idle, server->url());
    usleep(50000);
    int got = 0;
    const double waited = timed([&] { got = get(server->url(), root / "idle-page.html"); });
    check(got == 0 && waited < 1,
        "an idle connection delays the page under 1 s: " + std::to_string(waited) + " s");
    ::close(idle);
    // Closing the report card stops the server without waiting out its accept poll.
    const double stopping = timed([&] { server.reset(); });
    check(stopping < 0.05, "the report server stops at once: " + std::to_string(stopping) + " s");
}

// A phone that stops reading mid-download must not hold up Done, which destroys the server.
void stalled_download_test() {
    auto server = std::make_unique<ReportServer>(std::string(20 * 1024 * 1024, 'x'), "https://example.com");
    const auto path = server->url().substr(server->url().find('/', 7)) + "/report/knockthru-report.txt";
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    int small = 4096;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    connect_to(fd, server->url());
    const auto request = "GET " + path + " HTTP/1.1\r\n\r\n";
    ::send(fd, request.data(), request.size(), 0);
    usleep(500000); // the server is now waiting on a full socket
    const double seconds = timed([&] { server.reset(); });
    ::close(fd);
    check(seconds < 2,
        "the report server stops within 2 s while a phone stalls: " + std::to_string(seconds) + " s");
}

// Closing a socket with unread input resets it, which drops whatever the phone has not read yet.
void long_headers_test() {
    const std::string report(300 * 1024, 'x');
    ReportServer server(report, "https://example.com");
    const auto path = server.url().substr(server.url().find('/', 7)) + "/report/knockthru-report.txt";
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    connect_to(fd, server.url());
    const auto request = "GET " + path + " HTTP/1.1\r\nCookie: " + std::string(3000, 'c') + "\r\n\r\n";
    ::send(fd, request.data(), request.size(), 0);
    usleep(300000); // a slow phone, so the server is done before the first read
    std::string got;
    char buffer[4096];
    for (ssize_t n; (n = ::recv(fd, buffer, sizeof buffer, 0)) > 0;)
        got.append(buffer, static_cast<std::size_t>(n));
    ::close(fd);
    const auto body = got.find("\r\n\r\n");
    check(body != std::string::npos && got.size() - body - 4 == report.size(),
        "a request with long headers gets the whole report: " + std::to_string(got.size()) + " bytes");
}

// A phone that scans the code too late is refused at once, instead of waiting on a page that never loads.
void expired_server_test(const fs::path& root) {
    ReportServer server("report\n", "https://example.com", std::chrono::milliseconds(1));
    usleep(400000); // the server checks its deadline every 200 ms
    const int got = get(server.url(), root / "expired.html");
    check(got == 7, "an expired report server refuses connections: curl exit code " + std::to_string(got));
}

// Fetching a release: a missing ZIP's message, and the ready version's notes.
void fetch_tests(const fs::path& root) {
    // A missing file:// ZIP fails with a readable message, whatever curl's exit code.
    Release missing{"0.9.0", "file://" + (root / "no-such.zip").string(), std::string(64, '0')};
    try {
        install_release(missing, root / "install-missing", root / "work-missing");
        check(false, "install_release fails for a missing ZIP");
    } catch (const std::exception& error) {
        check(std::string(error.what()).find("curl exit code") != std::string::npos
                || std::string(error.what()).find("missing") != std::string::npos,
            std::string("install_release fails for a missing ZIP: ") + error.what());
    }

    // The ready version's notes come from its tag on GitHub, or from beside a test manifest.
    check(whats_new_url("1.4.0")
            == "https://raw.githubusercontent.com/VioletTides/KnockThru/v1.4.0/assets/whats-new.md",
        "a release's notes come from its tag");
    check(whats_new_url("1.4.0", "file:///tmp/trial/knockthru.framedrop.json")
            == "file:///tmp/trial/whats-new.md",
        "a test release's notes sit beside its manifest");

    const auto trial = root / "trial";
    const auto zip_url = "file://" + (trial / "knockthru-0.9.0-linux-arm64.zip").string();
    write(trial / "knockthru.framedrop.json", manifest(zip_url, std::string(64, '0')));
    setenv(
        "KNOCKTHRU_UPDATE_MANIFEST", ("file://" + (trial / "knockthru.framedrop.json").string()).c_str(), 1);
    const auto bare = fetch_latest_release(root / "work-notes");
    check(bare.version == "0.9.0" && bare.whats_new.empty(), "a release without notes still updates");
    write(trial / "whats-new.md", "# What's new\n\n## 0.9.0\n- Knock thrice\n\n## 0.8.0\n- Knock twice\n");
    const auto noted = fetch_latest_release(root / "work-notes");
    unsetenv("KNOCKTHRU_UPDATE_MANIFEST");
    check(noted.whats_new.size() == 2 && noted.whats_new[0].version == "0.9.0"
            && noted.whats_new[0].notes == std::vector<std::string>{"Knock thrice"},
        "the check reads the release's notes");
}

// What a failed check says, for each way curl can fail. A stand-in curl gives the headers and exit code.
void download_error_tests(const fs::path& root) {
    const auto bin = root / "bin";
    write(bin / "curl",
        "#!/bin/sh\nwhile [ \"$1\" != --dump-header ]; do shift; done\n"
        "printf \"$FAKE_HEADERS\" > \"$2\"\nexit $FAKE_CODE\n");
    fs::permissions(bin / "curl", fs::perms(0755));
    const std::string path = std::getenv("PATH");
    setenv("KNOCKTHRU_UPDATE_MANIFEST", "https://example.invalid/knockthru.framedrop.json", 1);
    const auto fails_with = [&](const char* headers, const char* code, const std::string& message) {
        setenv("FAKE_HEADERS", headers, 1);
        setenv("FAKE_CODE", code, 1);
        check(expect_throw([&] { fetch_latest_release(root / "work-errors"); }, message),
            "curl exit code " + std::string(code) + " says: " + message);
    };
    setenv("PATH", (bin.string() + ":" + path).c_str(), 1);
    const auto not_published = "No KnockThru release is published on GitHub yet";
    fails_with("HTTP/2 404\r\n\r\n", "22", not_published);
    fails_with("HTTP/2 302\r\n\r\nHTTP/2 404\r\n\r\n", "0", not_published);
    fails_with("HTTP/2 400\r\n\r\n", "56", "GitHub answered with HTTP 400");
    fails_with("HTTP/2 503\r\n\r\n", "0", "GitHub answered with HTTP 503");
    fails_with("", "6", "Cannot reach GitHub: check the Wi-Fi");
    fails_with("", "7", "Cannot reach GitHub: check the Wi-Fi");
    fails_with("HTTP/2 200\r\n\r\n", "28", "GitHub took too long to answer");
    fails_with("", "35", "Download failed, curl exit code 35");
    fails_with("", "127", "curl is missing on this system");
    fs::remove(bin / "curl");
    setenv("PATH", bin.c_str(), 1);
    check(expect_throw([&] { fetch_latest_release(root / "work-errors"); }, "curl is missing"),
        "a system without curl says so");
    setenv("PATH", path.c_str(), 1);
    unsetenv("KNOCKTHRU_UPDATE_MANIFEST");
}

// Canceling stops a running program, a download that hangs, and an install, quickly.
void cancel_tests(const fs::path& root) {
    std::atomic<bool> cancel{false};
    std::thread canceler([&] {
        usleep(200000);
        cancel = true;
    });
    int code = 0;
    const double slept = timed([&] { code = run_program({"sleep", "30"}, &cancel); });
    canceler.join();
    check(code == -2 && slept < 1, "cancel stops a running program: " + std::to_string(slept) + " s");

    // This socket takes connections and never answers, so curl would wait out its 20 s timeout.
    const int silent = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    socklen_t size = sizeof address;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    check(::bind(silent, reinterpret_cast<sockaddr*>(&address), size) == 0 && ::listen(silent, 1) == 0
            && ::getsockname(silent, reinterpret_cast<sockaddr*>(&address), &size) == 0,
        "a silent local socket opens");
    const auto url =
        "https://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/knockthru.framedrop.json";
    setenv("KNOCKTHRU_UPDATE_MANIFEST", url.c_str(), 1);
    cancel = false;
    std::thread canceler2([&] {
        usleep(300000);
        cancel = true;
    });
    bool canceled = false;
    const double fetched = timed([&] {
        try {
            fetch_latest_release(root / "work-cancel", &cancel);
        } catch (const Canceled&) {
            canceled = true;
        } catch (const std::exception&) {}
    });
    canceler2.join();
    ::close(silent);
    unsetenv("KNOCKTHRU_UPDATE_MANIFEST");
    check(canceled && fetched < 2 && !fs::exists(root / "work-cancel"),
        "cancel stops a hanging download and cleans up: " + std::to_string(fetched) + " s");

    write(root / "install-cancel" / "knockthru", "old");
    cancel = true;
    bool install_canceled = false;
    try {
        install_release(
            {"0.9.0", "http://10.255.255.1/knockthru-0.9.0-linux-arm64.zip", std::string(64, '0')},
            root / "install-cancel", root / "work-cancel", &cancel);
    } catch (const Canceled&) {
        install_canceled = true;
    }
    check(install_canceled && read(root / "install-cancel" / "knockthru") == "old",
        "a canceled install changes nothing");
}

// run_program exit codes, and start_detached closing inherited descriptors.
void program_tests(const fs::path& root) {
    check(run_program({"true"}) == 0 && run_program({"false"}) == 1, "run_program returns exit codes");
    check(run_program({"knockthru-no-such-program"}) == -1, "run_program returns -1 for a missing program");
    // start_detached runs the program in a new session without the caller's descriptors.
    fs::create_directories(root);
    const auto out = root / "detached.txt";
    // Fd 50, because ls itself opens a low descriptor to read /proc/self/fd. Not close-on-exec.
    const int opened = ::open((root / "held").c_str(), O_CREAT | O_WRONLY, 0644);
    const int held = ::dup2(opened, 50);
    ::close(opened);
    start_detached({"/bin/sh", "-c",
        "ls /proc/self/fd > '" + out.string() + "'; ps -o sid= -p $$ >> '" + out.string() + "'"});
    for (int i = 0; i < 50 && read(out).find('\n') == std::string::npos; ++i) usleep(20000);
    usleep(100000);
    // Whole lines only: the session ID on the last line can end in the same digits.
    std::istringstream lines(read(out));
    bool inherited = false;
    for (std::string line; std::getline(lines, line);) inherited = inherited || line == std::to_string(held);
    check(!inherited, "start_detached closes inherited descriptors");
    ::close(held);
}

// The file swap, a full install from a local ZIP, and the rollback. Each step starts from the last one.
void install_tests(const fs::path& root) {
    // The file swap: new files land, extra files stay, modes carry over.
    const auto staging = root / "staging", install = root / "install";
    write(staging / "knockthru", "new binary");
    write(staging / "knockthru-ctl", "new binary");
    write(staging / "fonts" / "a.ttf", "new font");
    fs::permissions(staging / "knockthru", fs::perms(0755));
    write(install / "knockthru", "old binary");
    write(install / "calibration-notes.txt", "keep me");
    replace_files(staging, install);
    check(read(install / "knockthru") == "new binary" && read(install / "knockthru-ctl") == "new binary",
        "replace_files puts in both programs");
    check(read(install / "fonts" / "a.ttf") == "new font", "replace_files makes missing folders");
    check(read(install / "calibration-notes.txt") == "keep me", "replace_files keeps other files");
    check((fs::status(install / "knockthru").permissions() & fs::perms::owner_exec) != fs::perms::none,
        "replace_files keeps the executable bit");
    check(!fs::exists(install / ".knockthru.new"), "replace_files leaves no temporary files");
    const auto previous = previous_directory(install);
    check(read(previous / "knockthru") == "old binary", "replace_files keeps the program it replaced");
    check(!fs::exists(previous / "knockthru-ctl") && !fs::exists(previous / "calibration-notes.txt"),
        "replace_files keeps only files it replaced");

    write(staging / "knockthru-ctl", "different");
    check(expect_throw([&] { replace_files(staging, install); }),
        "replace_files rejects a knockthru-ctl that differs");
    check(read(install / "knockthru") == "new binary", "a rejected release changes nothing");

    // A full install from a local ZIP. python3 builds the ZIP, the way a release has it.
    write(staging / "knockthru", "newer binary");
    write(staging / "knockthru-ctl", "newer binary");
    const auto zip = root / "knockthru-0.3.0-linux-arm64.zip";
    if (run_program({"python3", "-c",
            "import sys, zipfile, pathlib\n"
            "root = pathlib.Path(sys.argv[2])\n"
            "with zipfile.ZipFile(sys.argv[1], 'w') as z:\n"
            "    for p in sorted(root.rglob('*')):\n"
            "        if p.is_file(): z.write(p, p.relative_to(root).as_posix())\n",
            zip.string(), staging.string()})
        != 0) {
        check(false, "python3 builds a test ZIP");
    } else {
        Release local{"0.3.0", "file://" + zip.string(), sha256_of(zip)};
        Release bad = local;
        bad.sha256 = std::string(64, '0');
        check(expect_throw([&] { install_release(bad, install, root / "work"); }),
            "install_release rejects a SHA-256 mismatch");
        check(read(install / "knockthru") == "new binary", "a mismatched ZIP changes nothing");
        check(!fs::exists(root / "work"), "install_release deletes its download after a failure");
        std::atomic<bool> never{false};
        std::atomic<float> progress{-1};
        install_release(local, install, root / "work", &never, &progress);
        check(read(install / "knockthru") == "newer binary", "install_release installs a matching ZIP");
        check(progress == 1, "install_release reports progress up to 1");
        check(!fs::exists(root / "work"), "install_release deletes its download");

        // Rollback: the files the last install replaced go back, and files it added stay.
        check(restore_previous(install), "restore_previous restores after an install");
        check(read(install / "knockthru") == "new binary" && read(install / "knockthru-ctl") == "new binary",
            "restore_previous puts back both programs");
        check(read(install / "fonts" / "a.ttf") == "new font", "restore_previous puts back other files");
        check(!fs::exists(previous), "restore_previous deletes the kept files");
        check(!restore_previous(install), "restore_previous does nothing with no kept files");
    }
}

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / ("knockthru-update-test-" + std::to_string(getpid()));
    fs::remove_all(root);

    version_tests();
    manifest_tests();
    issue_link_tests();
    report_server_tests(root);
    idle_connection_tests(root);
    stalled_download_test();
    long_headers_test();
    expired_server_test(root);
    fetch_tests(root);
    download_error_tests(root);
    cancel_tests(root);
    program_tests(root);
    install_tests(root);

    fs::remove_all(root);
    return finish();
}
