module;
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

export module rivulo.instance;
import std;

namespace rivulo {
namespace fs = std::filesystem;

// The OS releases the lock after a crash. Never unlink a lock held by another process.
export class DesktopInstance {
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif

    bool acquire(const fs::path& root) {
        fs::create_directories(root);
        auto file = root / "desktop.lock";
#ifdef _WIN32
        handle_ = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ != INVALID_HANDLE_VALUE) return true;
        auto code = GetLastError();
        if (code != ERROR_SHARING_VIOLATION) throw std::system_error(code, std::system_category());
#else
        fd_ = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (fd_ < 0) throw std::system_error(errno, std::generic_category());
        if (flock(fd_, LOCK_EX | LOCK_NB) == 0) return true;
        int code = errno;
        close(std::exchange(fd_, -1));
        if (code != EWOULDBLOCK) throw std::system_error(code, std::generic_category());
#endif
        return false;
    }

public:
    fs::path root;
    // Native messaging must not start a second UI or redirect links to a debug slot.
    static bool running(const fs::path& primary) {
        auto file = primary / "desktop.lock";
#ifdef _WIN32
        HANDLE probe = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (probe == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION;
        CloseHandle(probe);
        return false;
#else
        int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        bool locked = flock(fd, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
        close(fd);
        return locked;
#endif
    }

    explicit DesktopInstance(const fs::path& primary) {
        if (acquire(primary)) {
            root = primary;
            return;
        }
#ifdef NDEBUG
        // An empty directory coalesces repeated launch requests without carrying user input.
        fs::create_directory(primary / "activate-window");
#else
        for (unsigned slot = 2; ; ++slot) {
            auto other = primary / ("debug-" + std::to_string(slot));
            if (acquire(other)) {
                root = std::move(other);
                return;
            }
        }
#endif
    }
    DesktopInstance(const DesktopInstance&) = delete;
    DesktopInstance& operator=(const DesktopInstance&) = delete;
    ~DesktopInstance() {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
#else
        if (fd_ >= 0) close(fd_);
#endif
    }
};
}
