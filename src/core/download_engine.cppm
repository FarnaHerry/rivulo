export module rivulo.download_engine;

import std;

export namespace rivulo {
inline constexpr int defaultConnections = 64;
enum class State { queued, downloading, paused, complete, failed, removed };
using Options = std::map<std::string, std::string>;

struct EngineLimits {
    int concurrent = 5, bandwidth = 0;
    int ed2kConnections = 100, ed2kUploads = 3;
    bool ed2kPortMapping = true;
    bool operator==(const EngineLimits&) const = default;
};

bool isTorrent(const std::string& url) {
    constexpr std::string_view suffix = ".torrent";
    return url.size() >= suffix.size() && !url.contains("://") && !url.starts_with("magnet:") &&
        std::ranges::equal(std::string_view(url).substr(url.size() - suffix.size()), suffix,
            [](unsigned char a, unsigned char b) { return std::tolower(a) == b; });
}

struct TaskStatus {
    State state;
    std::uint64_t completed;
    std::uint64_t total;
    std::uint64_t speed;
    std::string errorCode;
    float mediaProgress = 0;
    std::string phase;
    std::uint64_t connections = 0;
    bool operator==(const TaskStatus&) const = default;
};

// P1 uses the engine GID as a session-local handle. Calls are serialized by
// the owner, off the UI thread. Never retain a handle across engine restarts.
class DownloadEngine {
public:
    virtual ~DownloadEngine() = default;
    virtual std::string start(std::string url, const std::filesystem::path& output,
                              std::string previousGid = {}, const Options& options = {}) = 0;
    virtual TaskStatus status(const std::string& gid) = 0;
    virtual void pause(const std::string& gid) = 0;
    virtual void resume(const std::string& gid) = 0;
    virtual void cancel(const std::string& gid) = 0;
    virtual void removeResult(const std::string& gid) = 0;
    virtual void waitForChange(std::chrono::milliseconds timeout) = 0;
    virtual void shutdown() = 0;
};
}
