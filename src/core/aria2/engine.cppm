export module rivulo.aria2.engine;

import std;
import nlohmann.json;
import rivulo.aria2.process;
import rivulo.aria2.rpc;
export import rivulo.download_engine;

namespace rivulo::aria2 {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using namespace std::chrono_literals;

std::string randomSecret() {
    std::random_device rng;
    std::string secret;
    for (int i = 0; i < 8; ++i) secret += std::format("{:08x}", rng());
    return secret;
}

State parseState(const std::string& value) {
    if (value == "active") return State::downloading;
    if (value == "waiting") return State::queued;
    if (value == "paused") return State::paused;
    if (value == "complete") return State::complete;
    if (value == "removed") return State::removed;
    if (value == "error") return State::failed;
    throw std::runtime_error("Unknown aria2 status");
}

std::string utf8(const fs::path& path) {
    const auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

export struct EngineStats {
    std::string version;
    std::uint32_t pid = 0;
    int port = 0;
    std::uint64_t uptime = 0, download = 0, upload = 0, active = 0;
    bool operator==(const EngineStats&) const = default;
};

export class Aria2Engine final : public DownloadEngine {
    Network network_;
    int port_ = freePort();
    std::string secret_ = randomSecret();
    Process process_;
    Rpc rpc_;
    const std::chrono::steady_clock::time_point started_ = std::chrono::steady_clock::now();
    std::string version_;
    bool stopped_ = false;
    bool btReady_ = false;

public:
    Aria2Engine(const fs::path& exe, const fs::path& state)
        : process_(fs::absolute(exe), fs::absolute(state) / "aria2-state", port_, secret_),
          rpc_(port_, secret_) {
        auto deadline = std::chrono::steady_clock::now() + 8s;
        while (!rpc_.ready()) {
            if (process_.exited()) throw std::runtime_error("aria2-next exited during startup");
            if (std::chrono::steady_clock::now() > deadline)
                throw std::runtime_error("aria2-next startup timed out");
        }
    }

    std::string version() {
        if (version_.empty()) version_ = rpc_.call("getVersion").at("version").get<std::string>();
        return version_;
    }
    EngineStats stats() {
        auto data = rpc_.call("getGlobalStat");
        auto number = [&](const char* key) { return std::stoull(data.at(key).get<std::string>()); };
        auto elapsed = std::chrono::steady_clock::now() - started_;
        return {version(), process_.id(), port_, static_cast<std::uint64_t>(elapsed / 1s),
                number("downloadSpeed"), number("uploadSpeed"), number("numActive")};
    }
    void limits(const EngineLimits& limits) {
        auto values = Json::object();
        values["max-concurrent-downloads"] = std::to_string(limits.concurrent);
        values["max-overall-download-limit"] = std::to_string(std::uint64_t(limits.bandwidth) * 1024 * 1024);
        values["ed2k-max-connections"] = std::to_string(limits.ed2kConnections);
        values["ed2k-upload-slots"] = std::to_string(limits.ed2kUploads);
        values["ed2k-port-mapping"] = limits.ed2kPortMapping ? "true" : "false";
        rpc_.call("changeGlobalOption", Json::array({values}));
    }
    bool alive() { return !process_.exited(); }

    std::string start(std::string url, const fs::path& output,
                      std::string previousGid = {}, const Options& settings = {}) override {
        const bool torrent = isTorrent(url);
        const bool magnet = url.starts_with("magnet:?");
        const bool ed2k = url.starts_with("ed2k://|file|");
        auto regular = [](std::string_view source) {
            return source.starts_with("http://") || source.starts_with("https://") ||
                   source.starts_with("sftp://");
        };
        if (!regular(url) && !magnet && !torrent && !ed2k)
            throw std::invalid_argument("Unsupported download source");
        if (output.empty()) throw std::invalid_argument("Specify an output file");
        auto path = fs::absolute(output);
        auto existing = fs::symlink_status(path);
        if (!path.has_filename() || (fs::exists(existing) &&
            (previousGid.empty() || !fs::is_regular_file(existing))))
            throw std::invalid_argument("Specify a new output file");
        fs::create_directories(path.parent_path());
        Json options = Json::object();
        options["dir"] = utf8(path.parent_path());
        if (!torrent && !magnet) options["out"] = utf8(path.filename());
        options["auto-file-renaming"] = "false";
        options["allow-overwrite"] = "false";
        options["continue"] = "false";
        // 3.1.x validates its own state-dir record. Never infer resume data
        // from an arbitrary existing file's length.
        if (!previousGid.empty()) options["gid"] = previousGid;
        options["media"] = "auto";
        options["max-tries"] = "2";
        options["split"] = std::to_string(defaultConnections);
        options["max-connection-per-server"] = std::to_string(defaultConnections);
        options["min-split-size"] = "1M";
        Json sources = Json::array({url});
        // Never forward arbitrary options such as execution hooks or output paths.
        static const std::set<std::string> allowed{
            "max-download-limit", "all-proxy", "referer", "user-agent", "checksum",
            "load-cookies",
            "select-file", "media", "media-format", "media-video", "media-audio",
            "media-subtitles", "media-record-time", "max-tries", "timeout", "retry-wait", "min-split-size",
            "seed-time", "bt-max-peers", "bt-max-uploads-per-torrent", "bt-first-last-piece-first",
            "enable-dht", "enable-peer-exchange", "bt-enable-lpd", "ed2k-preview-priority"};
        for (const auto& [key, value] : settings) {
            if (value.empty()) continue;
            if (key == "mirrors") {
                std::istringstream lines(value);
                for (std::string link; std::getline(lines, link);) {
                    if (link.empty()) continue;
                    if (!regular(url) || !regular(link)) throw std::invalid_argument("Invalid mirror");
                    sources.push_back(link);
                }
            } else if (key == "split") {
                int count = 0;
                auto end = value.data() + value.size();
                auto parsed = std::from_chars(value.data(), end, count);
                if (parsed.ptr != end || parsed.ec != std::errc{} || count < 1 || count > 64)
                    throw std::invalid_argument("Connections must be 1-64");
                options["split"] = value;
                options["max-connection-per-server"] = value;
            } else if (key == "load-cookies") {
                if (!url.starts_with("http://") && !url.starts_with("https://"))
                    throw std::invalid_argument("Cookies only apply to HTTP(S) downloads");
                if (value.find_first_of("\r\n") != std::string::npos)
                    throw std::invalid_argument("Invalid option value");
                fs::path cookiePath(std::u8string(value.begin(), value.end()));
                auto st = fs::symlink_status(cookiePath);
                if (!cookiePath.is_absolute() || !fs::is_regular_file(st) ||
                    fs::file_size(cookiePath) > 8 * 1024 * 1024)
                    throw std::invalid_argument("Invalid cookie file path");
                options[key] = utf8(cookiePath.lexically_normal());
            } else if (allowed.contains(key)) {
                if (value.find_first_of("\r\n") != std::string::npos)
                    throw std::invalid_argument("Invalid option value");
                options[key] = value;
            } else throw std::invalid_argument("Unsupported option");
        }
        auto params = torrent ? Json::array({torrentData(url), Json::array(), options})
                              : Json::array({sources, options});
        if ((torrent || magnet) && !btReady_) {
            // aria2-next creates libtorrent synchronously on its control thread.
            // Wait before submitting a GID so a cold start cannot stall tellStatus
            // or leave an untracked download if initialization times out.
            rpc_.call("getBtSessionStatus", Json::array(), 30s);
            btReady_ = true;
        }
        return rpc_.call(torrent ? "addTorrent" : "addUri", std::move(params)).get<std::string>();
    }

    TaskStatus status(const std::string& gid) override {
        auto data = rpc_.call("tellStatus", Json::array({gid, Json::array({
            "status", "completedLength", "totalLength", "downloadSpeed", "connections", "errorCode", "media"})}));
        auto number = [&](const char* key) { return std::stoull(data.value(key, "0")); };
        TaskStatus result{parseState(data.at("status").get<std::string>()), number("completedLength"),
                          number("totalLength"), number("downloadSpeed"), data.value("errorCode", "")};
        if (result.state == State::downloading) result.connections = number("connections");
        if (data.contains("media") && data["media"].is_object()) {
            const auto& media = data["media"];
            result.phase = media.value("protocol", "") + " " + media.value("state", "");
            if (media.contains("progress")) {
                const auto& v = media.at("progress");
                if (v.is_number()) result.mediaProgress = v.get<float>();
                else if (v.is_string()) result.mediaProgress = std::strtof(v.get<std::string>().c_str(), nullptr);
            }
        }
        return result;
    }

    // A single-file torrent names a file, a multi-file one a common top-level directory.
    std::vector<fs::path> torrentFiles(const std::string& gid, const fs::path& directory) {
        const auto files = rpc_.call("getFiles", Json::array({gid}));
        std::vector<fs::path> result;
        for (const auto& file : files) {
            if (file.value("selected", "true") != "true") continue;
            const auto raw = file.at("path").get<std::string>();
            fs::path path(std::u8string(raw.begin(), raw.end()));
            auto relative = path.lexically_normal().lexically_relative(directory);
            if (relative.empty() || *relative.begin() == ".." || *relative.begin() == ".") return {};
            if (!result.empty() && *result.front().begin() != *relative.begin()) return {};
            result.push_back(std::move(relative));
        }
        return result;
    }

    void pause(const std::string& gid) override { rpc_.call("pause", Json::array({gid})); }
    void resume(const std::string& gid) override { rpc_.call("unpause", Json::array({gid})); }
    void cancel(const std::string& gid) override { rpc_.call("remove", Json::array({gid})); }
    void removeResult(const std::string& gid) override {
        rpc_.call("removeDownloadResult", Json::array({gid}));
    }
    void waitForChange(std::chrono::milliseconds timeout) override { rpc_.waitForChange(timeout); }

    void shutdown() override {
        if (std::exchange(stopped_, true)) return;
        // The server may close its socket before delivering its last reply.
        try { rpc_.call("shutdown"); }
        catch (...) { if (!process_.wait(3s)) throw; }
        if (!process_.wait(5s)) throw std::runtime_error("aria2-next shutdown timed out");
    }

    ~Aria2Engine() override {
        try { shutdown(); } catch (...) {} // Process owns the final termination fallback.
    }
};
}
