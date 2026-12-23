#include "report_server.hpp"

#include "report.hpp"

#include <json.hpp>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace knockthru {
namespace {

// The interface that carries the default route, from /proc/net/route.
std::string default_interface() {
    std::ifstream routes("/proc/net/route");
    std::string line;
    std::getline(routes, line); // the header
    while (std::getline(routes, line)) {
        std::istringstream fields(line);
        std::string name, destination;
        if (fields >> name >> destination && destination == "00000000") return name;
    }
    return "";
}

// The headset's IPv4 address on the network its default route uses, such as 192.168.2.222. Empty without a
// network, even if a link to a PC (wlanap or usb0) has an address, because no phone can reach those.
std::string local_address() {
    const auto network = default_interface();
    ifaddrs* list = nullptr;
    if (network.empty() || ::getifaddrs(&list) != 0) return "";
    std::string found;
    for (auto* item = list; item; item = item->ifa_next) {
        if (item->ifa_name != network || !item->ifa_addr || item->ifa_addr->sa_family != AF_INET) continue;
        char text[INET_ADDRSTRLEN];
        const auto* address = reinterpret_cast<const sockaddr_in*>(item->ifa_addr);
        if (::inet_ntop(AF_INET, &address->sin_addr, text, sizeof text)) found = text;
    }
    ::freeifaddrs(list);
    return found;
}

// A complete HTTP/1.1 response that closes the connection. `extra` is more header lines, each ending in CRLF.
std::string response(const std::string& status, const std::string& type, const std::string& body,
    const std::string& extra = "") {
    return "HTTP/1.1 " + status + "\r\nContent-Type: " + type
        + "\r\nContent-Length: " + std::to_string(body.size())
        + "\r\nCache-Control: no-store\r\nConnection: close\r\n" + extra + "\r\n" + body;
}

// Sends in waits of at most 200 ms, so a client that stops reading never holds the server past `stop`, or
// past 30 s in all.
void send_all(int fd, const std::atomic<bool>& stop, const std::string& data) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    for (std::size_t sent = 0; sent < data.size();) {
        if (stop || std::chrono::steady_clock::now() > deadline) return;
        pollfd ready{fd, POLLOUT, 0};
        if (::poll(&ready, 1, 200) <= 0) continue;
        const auto n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n <= 0) return;
        sent += static_cast<std::size_t>(n);
    }
}

struct Request {
    std::string method, path;
};

// Reads the request from `client` and checks `stop` every 200 ms. Returns nothing when the client leaves,
// stalls, or sends oversized headers. It reads all the headers, because closing a socket with unread input
// resets it, and the client then loses the end of the response.
std::optional<Request> read_request(int client, const std::atomic<bool>& stop) {
    constexpr std::size_t kMaxHeaders = 8192;
    timeval timeout{0, 200000};
    ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    std::string request;
    char buffer[1024];
    // One deadline for the whole request, so a client that sends a byte at a time cannot hold the server. A
    // browser may open a spare connection and send nothing, so the first byte has to come within 300 ms.
    const auto start = std::chrono::steady_clock::now();
    while (request.find("\r\n\r\n") == std::string::npos) {
        if (request.size() > kMaxHeaders) return std::nullopt;
        const auto waited = std::chrono::steady_clock::now() - start;
        if (stop || waited > std::chrono::seconds(3)
            || (request.empty() && waited > std::chrono::milliseconds(300)))
            return std::nullopt;
        const auto n = ::recv(client, buffer, sizeof buffer, 0);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n <= 0) return std::nullopt;
        request.append(buffer, static_cast<std::size_t>(n));
    }
    Request parsed;
    std::istringstream line(request.substr(0, request.find("\r\n")));
    line >> parsed.method >> parsed.path;
    return parsed;
}

std::string html_escape(const std::string& text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

// `text` as a JavaScript string literal. JSON escapes quotes and backslashes, and "</" is escaped too, so
// the text can never end the <script> element.
std::string script_string(const std::string& text) {
    // Invalid UTF-8 becomes U+FFFD instead of throwing.
    std::string out = nlohmann::json(text).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    for (std::size_t at = 0; (at = out.find("</", at)) != std::string::npos; at += 3)
        out.replace(at, 2, "<\\/");
    return out;
}

} // namespace

std::string make_zip(const std::vector<std::pair<std::string, std::string>>& files) {
    // Stored entries, without compression: the recording is already gzipped, and the report is small.
    const auto crc32 = [](const std::string& data) {
        std::uint32_t crc = 0xFFFFFFFF;
        for (const unsigned char byte : data) {
            crc ^= byte;
            for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
        }
        return crc ^ 0xFFFFFFFF;
    };
    const auto put16 = [](std::string& out, std::uint32_t value) {
        out += static_cast<char>(value & 0xFF);
        out += static_cast<char>((value >> 8) & 0xFF);
    };
    const auto put32 = [&](std::string& out, std::uint32_t value) {
        put16(out, value & 0xFFFF);
        put16(out, value >> 16);
    };
    std::string zip, directory;
    for (const auto& [name, data] : files) {
        const auto crc = crc32(data);
        const auto offset = static_cast<std::uint32_t>(zip.size());
        const auto size = static_cast<std::uint32_t>(data.size());
        const auto name_size = static_cast<std::uint32_t>(name.size());
        // The 26 bytes that the local header and the central directory entry share.
        const auto put_shared = [&](std::string& out) {
            put16(out, 20); // version needed
            put16(out, 0); // flags
            put16(out, 0); // stored
            put16(out, 0);
            put16(out, 33); // 1980-01-01 00:00
            put32(out, crc);
            put32(out, size);
            put32(out, size);
            put16(out, name_size);
            put16(out, 0); // extra field length
        };
        put32(zip, 0x04034b50);
        put_shared(zip);
        zip += name;
        zip += data;
        put32(directory, 0x02014b50);
        put16(directory, 0x0314); // made by Unix, version 2.0
        put_shared(directory);
        put16(directory, 0); // comment length
        put16(directory, 0); // disk
        put16(directory, 0); // internal attributes
        put32(directory, 0100644u << 16); // a regular file, rw-r--r--
        put32(directory, offset);
        directory += name;
    }
    const auto directory_offset = static_cast<std::uint32_t>(zip.size());
    zip += directory;
    put32(zip, 0x06054b50);
    put16(zip, 0);
    put16(zip, 0);
    put16(zip, static_cast<std::uint32_t>(files.size()));
    put16(zip, static_cast<std::uint32_t>(files.size()));
    put32(zip, static_cast<std::uint32_t>(directory.size()));
    put32(zip, directory_offset);
    put16(zip, 0);
    return zip;
}

std::string report_page(const std::string& report, const std::string& issue_link, const std::string& download,
    const std::string& bundle) {
    // With a knock recording, the page leads with one file that holds the report and the
    // recording, because a second download link is easy to miss. Without one, it copies the report.
    const std::string steps = bundle.empty()
        ? R"HTML(<button id="go">Copy report and open GitHub</button>
<p id="status" role="status"></p>
<ol>
<li>Sign in to GitHub if it asks.</li>
<li>Paste into the <b>Report</b> box.</li>
<li>Say what went wrong, then press <b>Create</b>.</li>
</ol>
<p>Copy didn't work? <a href=")HTML"
            + html_escape(download)
            + R"HTML(" download>Download the report</a> and attach it instead.</p>)HTML"
        : R"HTML(<p>Your report includes a knock recording, so it comes as one file to attach.</p>
<ol class="actions">
<li><a class="button" href=")HTML"
            + html_escape(bundle) + R"HTML(" download>Download the report file</a></li>
<li><a class="button" href=")HTML"
            + html_escape(issue_link) + R"HTML(">Open GitHub</a></li>
<li>Sign in if it asks. Attach <b class="file">knockthru-report.zip</b> from your downloads, say what went wrong, then press <b>Create</b>.</li>
</ol>)HTML";
    return R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>KnockThru bug report</title>
<style>
/* The panel's colors. The button blue is darker than the panel accent, so its text reaches 4.7:1 (WCAG AA). */
:root{color-scheme:dark light;--bg:#121418;--surface:#1c1f25;--line:#2e323a;--text:#eceef1;--dim:#969ca8;--accent:#2670bc;--link:#50a0f0}
@media (prefers-color-scheme: light){
 :root{--bg:#f4f5f7;--surface:#ffffff;--line:#d5d9e0;--text:#16181c;--dim:#545b68;--link:#1f66b0}
}
body{margin:0;padding:24px 16px;background:var(--bg);color:var(--text);font:18px/1.5 system-ui,sans-serif}
main{max-width:560px;margin:0 auto}
h1{font-size:26px;margin:0 0 8px}
p{margin:0 0 16px;color:var(--dim)}
button,a.button{display:block;width:100%;box-sizing:border-box;padding:18px;border:0;border-radius:16px;
 background:var(--accent);color:#f5f7fa;font:600 20px system-ui,sans-serif;text-align:center;text-decoration:none;cursor:pointer}
button:hover,a.button:hover{filter:brightness(1.15)}
button:active,a.button:active{transform:scale(0.98)}
button:focus-visible,a:focus-visible,summary:focus-visible,textarea:focus-visible{outline:3px solid var(--link);outline-offset:3px}
ol{padding-left:24px;margin:20px 0}
li{margin:0 0 8px}
label{display:block;margin-top:8px;color:var(--dim)}
ol.actions li{margin:0 0 16px}
.file{white-space:nowrap}
a{color:var(--link)}
textarea{width:100%;box-sizing:border-box;height:220px;margin-top:8px;background:var(--surface);color:var(--text);
 border:1px solid var(--dim);border-radius:16px;padding:12px;font:16px/1.4 ui-monospace,monospace}
details{margin-top:24px;color:var(--dim)}
summary{cursor:pointer;display:flex;align-items:center;min-height:44px}
@media (prefers-reduced-motion: reduce){button:active,a.button:active{transform:none}}
</style></head><body><main>
<h1>KnockThru bug report</h1>
<p>Sent from your Frame. GitHub gets nothing until you press Create.</p>
)HTML" + steps
        + R"HTML(
<details><summary>See the report</summary><label for="report">Report text</label><textarea id="report" readonly>)HTML"
        + html_escape(report) + R"HTML(</textarea></details>
<script>
const link = )HTML"
        + script_string(issue_link) + R"HTML(;
const go = document.getElementById("go");
if (go) go.addEventListener("click", async () => {
  const box = document.getElementById("report");
  let copied = false;
  try {
    if (navigator.clipboard && window.isSecureContext) {
      await navigator.clipboard.writeText(box.value);
      copied = true;
    }
  } catch (e) {}
  if (!copied) {
    // Phones block the clipboard API on plain HTTP, so copy through a selection.
    box.closest("details").open = true;
    box.focus();
    box.select();
    box.setSelectionRange(0, box.value.length);
    try { copied = document.execCommand("copy"); } catch (e) {}
    box.blur();
  }
  document.getElementById("status").textContent = copied
    ? "Copied. Opening GitHub..." : "Could not copy. Download the report below instead.";
  if (copied) setTimeout(() => { window.location.href = link; }, 600);
});
</script>
</main></body></html>
)HTML";
}

ReportServer::ReportServer(std::string report, std::string issue_link, std::chrono::milliseconds lifetime)
    : report_(std::move(report)), issue_link_(std::move(issue_link)), lifetime_(lifetime) {
    const auto address = local_address();
    if (address.empty()) throw std::runtime_error("The Frame is not on a network");
    // 16 random hex digits, the secret in the server's paths.
    std::random_device random;
    static const char* digits = "0123456789abcdef";
    for (int i = 0; i < 16; ++i) token_ += digits[random() % 16];

    listener_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listener_ < 0) throw std::runtime_error("Cannot create a socket");
    sockaddr_in bind_address{};
    bind_address.sin_family = AF_INET;
    // Only the address in the link, so no other network the Frame is on reaches the server.
    ::inet_pton(AF_INET, address.c_str(), &bind_address.sin_addr);
    bind_address.sin_port = 0;
    socklen_t size = sizeof bind_address;
    if (::bind(listener_, reinterpret_cast<sockaddr*>(&bind_address), sizeof bind_address) < 0
        || ::listen(listener_, 8) < 0
        || ::getsockname(listener_, reinterpret_cast<sockaddr*>(&bind_address), &size) < 0) {
        ::close(listener_);
        throw std::runtime_error("Cannot listen for phones");
    }
    url_ = "http://" + address + ":" + std::to_string(ntohs(bind_address.sin_port)) + "/" + token_;
    thread_ = std::thread([this] { loop(); });
}

void ReportServer::set_report(std::string report) {
    std::lock_guard<std::mutex> lock(mutex_);
    report_ = std::move(report);
}

void ReportServer::set_recording(std::filesystem::path recording) {
    std::lock_guard<std::mutex> lock(mutex_);
    recording_ = std::move(recording);
}

ReportServer::~ReportServer() {
    stop_ = true;
    // Wakes the accept wait at once, so closing the report card never stalls the app loop.
    ::shutdown(listener_, SHUT_RDWR);
    thread_.join();
    ::close(listener_);
}

void ReportServer::loop() {
    const auto deadline = std::chrono::steady_clock::now() + lifetime_;
    while (!stop_ && std::chrono::steady_clock::now() < deadline) {
        pollfd waiting{listener_, POLLIN, 0};
        if (::poll(&waiting, 1, 200) <= 0) continue;
        const int client = ::accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC);
        if (client < 0) continue;
        answer(client);
        ::close(client);
    }
    // Refuses later phones. An open listener would accept them with nothing left to answer.
    ::shutdown(listener_, SHUT_RDWR);
}

void ReportServer::answer(int client) {
    const auto request = read_request(client, stop_);
    if (!request) return;
    const auto& method = request->method;
    const auto& path = request->path;
    std::string report;
    std::filesystem::path recording;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        report = report_;
        recording = recording_;
    }
    const auto base = "/" + token_ + "/report/";
    std::error_code error;
    const bool has_recording = !recording.empty() && std::filesystem::is_regular_file(recording, error);
    if (method == "GET" && path == "/" + token_) {
        // The page's copy goes into a GitHub issue body, so it fits GitHub's limit. The downloads stay whole.
        const auto page = report_page(fit_report(report), issue_link_, base + "knockthru-report.txt",
            has_recording ? base + "knockthru-report.zip" : "");
        send_all(client, stop_, response("200 OK", "text/html; charset=utf-8", page));
    } else if (method == "GET" && path == base + "knockthru-report.txt") {
        send_all(client, stop_,
            response("200 OK", "text/plain; charset=utf-8", report,
                "Content-Disposition: attachment; filename=\"knockthru-report.txt\"\r\n"));
    } else if (method == "GET" && path == base + "knockthru-report.zip" && has_recording) {
        std::ifstream file(recording, std::ios::binary);
        const std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        const auto zip = make_zip({{"knockthru-report.txt", report}, {"knockthru-knocks.csv.gz", data}});
        send_all(client, stop_,
            response("200 OK", "application/zip", zip,
                "Content-Disposition: attachment; filename=\"knockthru-report.zip\"\r\n"));
    } else {
        send_all(client, stop_, response("404 Not Found", "text/plain", "Not found\n"));
    }
}

} // namespace knockthru
