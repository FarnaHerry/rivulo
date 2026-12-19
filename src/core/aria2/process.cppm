module;
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <spawn.h>
#include <signal.h>
#include <unistd.h>
#include <cerrno>
#ifdef __APPLE__
#include <crt_externs.h>
#else
extern char** environ;
#endif
#endif

export module rivulo.aria2.process;

import std;

namespace fs = std::filesystem;

export namespace rivulo::aria2 {
// Bind only on loopback and let the OS choose the ephemeral port.
int freePort() {
    struct Probe {
#ifdef _WIN32
        SOCKET fd = ::socket(AF_INET, SOCK_STREAM, 0);
        ~Probe() { if (fd != INVALID_SOCKET) ::closesocket(fd); }
#else
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        ~Probe() { if (fd >= 0) ::close(fd); }
#endif
    } probe;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
#ifdef _WIN32
    int size = sizeof(address);
#else
    socklen_t size = sizeof(address);
#endif
    auto* addr = reinterpret_cast<sockaddr*>(&address);
    if (::bind(probe.fd, addr, size) || ::getsockname(probe.fd, addr, &size))
        throw std::runtime_error("Cannot allocate a loopback port");
    return ntohs(address.sin_port);
}

// Adapted from TinyNext's Aria2Engine::Process. Only reap our own child.
class Process {
#ifdef _WIN32
    HANDLE handle_ = nullptr;
#else
    pid_t pid_ = -1;
#endif
public:
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    Process(const fs::path& exe, const fs::path& state, int port, const std::string& secret) {
        if (!fs::is_regular_file(exe))
            throw std::runtime_error("Missing aria2-next. Run python scripts/fetch_engine.py");
        fs::create_directories(state);
        const std::string options = "--no-conf --quiet --enable-rpc --rpc-listen-all=false "
            "--rpc-max-request-size=16M --rpc-listen-port=" + std::to_string(port) +
            " --rpc-secret=" + secret + " --stop-with-process=";
#ifdef _WIN32
        // exe and state are absolute paths, with no trailing path separator.
        std::wstring command = L"\"" + exe.wstring() + L"\" " +
            std::wstring(options.begin(), options.end()) + std::to_wstring(GetCurrentProcessId()) +
            L" \"--state-dir=" + state.wstring() + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
            throw std::system_error(GetLastError(), std::system_category(), "CreateProcessW");
        handle_ = pi.hProcess;
        CloseHandle(pi.hThread);
#else
        std::vector<std::string> args{exe.string()};
        std::istringstream flags(options + std::to_string(::getpid()));
        for (std::string arg; flags >> arg;) args.push_back(arg);
        args.push_back("--state-dir=" + state.string());
        std::vector<char*> argv;
        for (auto& arg : args) argv.push_back(arg.data());
        argv.push_back(nullptr);
#ifdef __APPLE__
        auto env = *_NSGetEnviron();
#else
        auto env = environ;
#endif
        int error = ::posix_spawn(&pid_, exe.c_str(), nullptr, nullptr, argv.data(), env);
        if (error) throw std::system_error(error, std::generic_category(), "posix_spawn");
#endif
    }

    std::uint32_t id() const noexcept {
#ifdef _WIN32
        return GetProcessId(handle_);
#else
        return static_cast<std::uint32_t>(pid_);
#endif
    }

    bool exited() noexcept {
#ifdef _WIN32
        return WaitForSingleObject(handle_, 0) == WAIT_OBJECT_0;
#else
        if (pid_ <= 0) return true;
        auto result = ::waitpid(pid_, nullptr, WNOHANG);
        if (result == pid_ || (result < 0 && errno == ECHILD)) pid_ = -1;
        return pid_ <= 0;
#endif
    }

    bool wait(std::chrono::milliseconds timeout) noexcept {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!exited() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return exited();
    }

    ~Process() {
#ifdef _WIN32
        if (!exited()) {
            TerminateProcess(handle_, 1);
            WaitForSingleObject(handle_, 2000);
        }
        CloseHandle(handle_);
#else
        if (!exited()) {
            ::kill(pid_, SIGTERM);
            if (!wait(std::chrono::seconds(1))) {
                ::kill(pid_, SIGKILL);
                while (::waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
            }
        }
#endif
    }
};
}
