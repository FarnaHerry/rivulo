#include <cstdio>
#ifdef _WIN32
#include <cstdlib>
#endif

import std;
import rivulo.aria2.engine;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using rivulo::State;

namespace {
const char* label(State state) {
    switch (state) {
        case State::queued: return "queued";
        case State::downloading: return "downloading";
        case State::paused: return "paused";
        case State::complete: return "complete";
        case State::failed: return "failed";
        case State::removed: return "removed";
    }
    std::unreachable();
}

// Console probe only. The engine has no dependency on this polling loop.
int download(rivulo::DownloadEngine& engine, std::string url, const fs::path& output,
             std::string_view probe) {
    auto gid = engine.start(std::move(url), output);
    bool sent = false;
    bool resumed = false;
    auto deadline = std::chrono::steady_clock::time_point::max();
    for (;;) {
        auto status = engine.status(gid);
        std::println("{} {}/{} {} B/s", label(status.state), status.completed,
                     status.total, status.speed);
        std::fflush(stdout);
        if (status.state == State::failed)
            throw std::runtime_error("Download failed, engine code " + status.errorCode);
        if (status.state == State::complete) {
            if (probe == "remove") engine.removeResult(gid);
            if ((probe == "pause" && !resumed) || probe == "cancel")
                throw std::runtime_error("File completed before the probe could run");
            return 0;
        }
        if (status.state == State::removed) return probe == "cancel" && sent ? 0 : 1;
        if (std::chrono::steady_clock::now() > deadline)
            throw std::runtime_error("Command was not confirmed");
        if (!sent && status.state == State::downloading && status.completed > 0 &&
            (probe == "pause" || probe == "cancel")) {
            if (probe == "pause") engine.pause(gid);
            else engine.cancel(gid);
            sent = true;
            deadline = std::chrono::steady_clock::now() + 10s;
        } else if (sent && probe == "pause" && !resumed && status.state == State::paused) {
            engine.resume(gid);
            resumed = true;
        } else if (resumed && status.state == State::downloading) {
            deadline = std::chrono::steady_clock::time_point::max();
        }
        engine.waitForChange(250ms);
    }
}

fs::path stateDirectory() {
#ifdef _WIN32
    auto envPath = [](const wchar_t* key) -> fs::path {
        wchar_t* path = nullptr;
        std::size_t length = 0;
        if (_wdupenv_s(&path, &length, key)) return {};
        std::unique_ptr<wchar_t, decltype(&std::free)> holder(path, &std::free);
        return length > 1 ? fs::path(path) : fs::path{};
    };
    if (auto path = envPath(L"RIVULO_STATE_DIR"); !path.empty()) return path;
    if (auto path = envPath(L"LOCALAPPDATA"); !path.empty()) return path / "Rivulo";
#else
    if (auto path = std::getenv("RIVULO_STATE_DIR"); path && *path) return path;
    if (auto path = std::getenv("XDG_STATE_HOME")) return fs::path(path) / "rivulo";
    if (auto path = std::getenv("HOME")) return fs::path(path) / ".local/state/rivulo";
#endif
    throw std::runtime_error("Set RIVULO_STATE_DIR");
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) try {
    const auto exe = fs::path("engines/aria2-next.exe");
#else
int main(int argc, char** argv) try {
    const auto exe = fs::path("engines/aria2-next");
#endif
    if (argc == 1) {
        std::println("Rivulo");
        return 0;
    }
    auto arg = [&](int index) {
        auto text = fs::path(argv[index]).u8string();
        return std::string(text.begin(), text.end());
    };
    const auto probe = argc == 5 ? arg(4) : "";
    if (!(argc == 2 && arg(1) == "engine") &&
        !(argc == 4 && arg(1) == "download") &&
        !(argc == 5 && arg(1) == "probe" &&
          (probe == "pause" || probe == "cancel" || probe == "remove"))) {
        std::println(stderr, "Usage: rivulo engine | download URL FILE | probe URL FILE pause|cancel|remove");
        return 2;
    }
    rivulo::aria2::Aria2Engine engine(exe, stateDirectory());
    std::println("aria2-next {}", engine.version());
    int result = argc == 2 ? 0 : download(engine, arg(2), argv[3], probe);
    engine.shutdown();
    return result;
} catch (const std::exception& error) {
    std::println(stderr, "Rivulo: {}", error.what());
    return 1;
}
