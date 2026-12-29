#include <cstdio>
#ifdef _WIN32
#include <cstdlib>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
extern "C" void g_set_prgname(const char*);
#endif

import std;
import rivulo.download_service;
import nlohmann.json;
import rivulo.ui;
import rivulo.instance;
import rivulo.inbox;
import rivulo.desktop;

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

// Local JSON Lines control channel. No listener, shell or external commands.
int queue(const fs::path& exe, const fs::path& root) {
    using Json = nlohmann::json;
    using rivulo::Action;
    std::mutex out;
    auto write = [&](const Json& event) {
        std::lock_guard lock(out);
        std::cout << event.dump() << std::endl;
    };
    rivulo::DownloadService service(exe, root, [&](rivulo::Change change) {
        Json event = Json::object();
        if (change.task) {
            const auto& row = *change.task;
            event["id"] = row.id;
            event["status"] = label(row.status.state);
            event["completed"] = row.status.completed;
            event["total"] = row.status.total;
            event["speed"] = row.status.speed;
            event["connections"] = row.status.connections;
            event["error"] = row.status.errorCode;
        } else if (change.engine) {
            const auto& report = *change.engine;
            event["engine"] = report.running ? "running" : "stopped";
            event["blocked"] = report.blocked;
            if (!report.error.empty()) event["error"] = report.error;
            if (report.stats) {
                const auto& info = *report.stats;
                event["version"] = info.version;
                event["pid"] = info.pid;
                event["port"] = info.port;
                event["uptime"] = info.uptime;
                event["downloadSpeed"] = info.download;
                event["uploadSpeed"] = info.upload;
                event["active"] = info.active;
            }
        } else if (change.forgotten) event["forgotten"] = change.forgotten;
        else event["error"] = change.error;
        write(event);
    });
    const std::map<std::string, Action> actions{
        {"pause", Action::pause}, {"resume", Action::resume}, {"cancel", Action::cancel},
        {"retry", Action::retry}, {"forget", Action::forget}};
    for (std::string line; std::getline(std::cin, line);) {
        try {
            auto request = Json::parse(line);
            auto op = request.at("op").get<std::string>();
            if (op == "quit") break;
            if (op == "add") {
                auto file = request.at("path").get<std::string>();
                rivulo::Options options;
                if (request.contains("options")) {
                    for (const auto& item : request.at("options").items())
                        options.emplace(item.key(), item.value().get<std::string>());
                }
                service.add(request.at("url").get<std::string>(), std::u8string(file.begin(), file.end()),
                            std::move(options));
            } else if (op == "engine_status") service.engineCommand(rivulo::EngineCommand::status);
            else if (op == "engine_start") service.engineCommand(rivulo::EngineCommand::start);
            else if (op == "engine_stop") service.engineCommand(rivulo::EngineCommand::stop);
            else if (op == "engine_restart") service.engineCommand(rivulo::EngineCommand::restart);
            else if (op == "pause_all") service.batch(rivulo::Action::pause);
            else if (op == "resume_all") service.batch(rivulo::Action::resume);
            else if (op == "retry_failed") service.batch(rivulo::Action::retry);
            else if (op == "forget" && request.value("deleteFiles", false))
                service.command(request.at("id").get<std::uint64_t>(), Action::forgetFiles);
            else service.command(request.at("id").get<std::uint64_t>(), actions.at(op));
        } catch (const std::exception&) {
            Json error = Json::object();
            error["error"] = "Invalid command";
            write(error);
        }
    }
    return 0;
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

fs::path programPath() {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    DWORD count = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!count || count >= buffer.size()) throw std::runtime_error("Unknown executable path");
    buffer.resize(count);
    return fs::path(buffer);
#else
#ifdef __APPLE__
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size)) throw std::runtime_error("Unknown executable path");
    return fs::canonical(buffer.data());
#else
    return fs::canonical("/proc/self/exe");
#endif
#endif
}

fs::path enginePath(fs::path bin) {
#ifdef _WIN32
    const auto name = "aria2-next.exe";
#else
    const auto name = "aria2-next";
#endif
    auto bundled = bin / "engines" / name;
    if (fs::is_regular_file(bundled)) return bundled;
    // Only search the source tree for mcpp development builds, never the caller's cwd.
    for (auto dir = bin; dir.has_relative_path(); dir = dir.parent_path()) {
        if (dir.filename() == "target" && fs::is_regular_file(dir.parent_path() / "mcpp.toml"))
            return dir.parent_path() / "engines" / name;
    }
    return bundled;
}

#ifdef _WIN32
fs::path envPath(const wchar_t* key) {
        wchar_t* path = nullptr;
        std::size_t length = 0;
        if (_wdupenv_s(&path, &length, key)) return {};
        std::unique_ptr<wchar_t, decltype(&std::free)> holder(path, &std::free);
        return length > 1 ? fs::path(path) : fs::path{};
}
#endif

fs::path downloads() {
#ifdef _WIN32
    return envPath(L"USERPROFILE") / "Downloads";
#else
    if (auto home = std::getenv("HOME")) return fs::path(home) / "Downloads";
    return {};
#endif
}

fs::path stateDirectory() {
#ifdef _WIN32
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
#pragma comment(linker, "/subsystem:windows")
#pragma comment(linker, "/entry:wmainCRTStartup")
int wmain(int argc, wchar_t** argv) try {
#else
int main(int argc, char** argv) try {
#endif
#ifdef __linux__
    // HUI creates plain GtkWindows. Set the Wayland app_id / X11 WM_CLASS before GTK starts.
    g_set_prgname("rivulo");
#endif
    const auto program = programPath();
    const auto exe = enginePath(program.parent_path());
    if (argc == 1
#ifdef _WIN32
        || (argc == 2 && std::wstring_view(argv[1]) == L"--huxerui-notification-activate")
#endif
    ) {
        rivulo::DesktopInstance instance(stateDirectory());
        if (instance.root.empty()) return 0;
        return rivulo::ui::run(exe, instance.root, downloads(), program);
    }
    auto arg = [&](int index) {
        auto text = fs::path(argv[index]).u8string();
        return std::string(text.begin(), text.end());
    };
    if ((argc == 3 && arg(1) == "--open") ||
        (argc == 2 && (rivulo::isTorrent(arg(1)) || arg(1).starts_with("magnet:") ||
                       arg(1).starts_with("ed2k:") || arg(1).starts_with("file:///")))) {
        const auto root = stateDirectory();
        auto value = arg(argc - 1);
        if (rivulo::isTorrent(value) && fs::path(argv[argc - 1]).is_relative()) {
            auto absolute = fs::absolute(argv[argc - 1]).u8string();
            value.assign(absolute.begin(), absolute.end());
        }
        rivulo::inbox::submitOpen(root, std::move(value));
        rivulo::DesktopInstance instance(root, true);
        if (instance.root.empty()) {
            rivulo::DesktopInstance::allowActivation(root);
            fs::create_directory(root / "activate-window");
            return 0;
        }
        return rivulo::ui::run(exe, instance.root, downloads(), program);
    }
    if (argc == 2 && (arg(1) == "--browser-capture" || arg(1) == "rivulo://capture" || arg(1) == "--browser-open")) {
        rivulo::DesktopInstance instance(stateDirectory(), true);
        if (instance.root.empty()) return 0;
        return rivulo::ui::run(exe, instance.root, downloads(), program, arg(1) != "--browser-open");
    }
    if (argc == 2 && arg(1) == "mcp") return rivulo::inbox::mcp(stateDirectory());
#ifdef _WIN32
    // Also usable from a portable copy after the Store package has been removed.
    if (argc == 2 && arg(1) == "disconnect-msix")
        return rivulo::desktop::disconnectMsix() ? 0 : 1;
#endif
    if (arg(1).starts_with("chrome-extension://")) {
        if (!rivulo::desktop::allowedOrigin(arg(1), stateDirectory(), program)) return 2;
        return rivulo::inbox::nativeHost(stateDirectory(), program);
    }
    if (argc >= 3 && rivulo::desktop::allowedFirefox(fs::path(argv[1]), arg(2)))
        return rivulo::inbox::nativeHost(stateDirectory(), program);
    if (argc == 3 && arg(1) == "add") {
        rivulo::inbox::submit(stateDirectory(), arg(2));
        return 0;
    }
    const auto probe = argc == 5 ? arg(4) : "";
    if (argc == 2 && arg(1) == "queue") return queue(exe, stateDirectory());
    if (!(argc == 2 && arg(1) == "engine") &&
        !(argc == 4 && arg(1) == "download") &&
        !(argc == 5 && arg(1) == "probe" &&
          (probe == "pause" || probe == "cancel" || probe == "remove"))) {
        std::println(stderr, "Usage: rivulo add URL | mcp | engine | queue | download URL FILE | probe URL FILE pause|cancel|remove");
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
