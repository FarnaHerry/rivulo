export module rivulo.download_engine;

import std;

export namespace rivulo {
enum class State { queued, downloading, paused, complete, failed, removed };

struct TaskStatus {
    State state;
    std::uint64_t completed;
    std::uint64_t total;
    std::uint64_t speed;
    std::string errorCode;
    bool operator==(const TaskStatus&) const = default;
};

// P1 uses the engine GID as a session-local handle. Calls are serialized by
// the owner, off the UI thread. Never retain a handle across engine restarts.
class DownloadEngine {
public:
    virtual ~DownloadEngine() = default;
    virtual std::string start(std::string url, const std::filesystem::path& output,
                              std::string previousGid = {}) = 0;
    virtual TaskStatus status(const std::string& gid) = 0;
    virtual void pause(const std::string& gid) = 0;
    virtual void resume(const std::string& gid) = 0;
    virtual void cancel(const std::string& gid) = 0;
    virtual void removeResult(const std::string& gid) = 0;
    virtual void waitForChange(std::chrono::milliseconds timeout) = 0;
    virtual void shutdown() = 0;
};
}
