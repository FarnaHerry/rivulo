export module rivulo.download_service;

import std;
import rivulo.inbox;
export import rivulo.aria2.engine;
export import rivulo.cookie_repository;
export import rivulo.task_repository;

namespace rivulo {
namespace fs = std::filesystem;
using namespace std::chrono_literals;

export enum class Action { pause, resume, cancel, retry, forget, forgetFiles };
export enum class EngineCommand { status, start, stop, restart };

export struct EngineReport {
    EngineCommand command;
    std::optional<aria2::EngineStats> stats;
    bool running = false, blocked = false;
    std::string error;
    bool operator==(const EngineReport&) const = default;
};

export bool acceptsBatch(Action action, State state) {
    switch (action) {
        case Action::pause: return state == State::queued || state == State::downloading;
        case Action::resume: return state == State::paused;
        case Action::retry: return state == State::failed;
        default: return false;
    }
}

export struct Change {
    std::optional<Download> task;
    bool restored = false;
    std::uint64_t forgotten = 0;
    std::string error;
    std::string proposed;
    bool fromSystem = false;
    fs::path capture;
    bool canReturnToBrowser = false;
    fs::path suggestedName;
    std::uint64_t browserSize = 0;
    std::optional<Preferences> preferences;
    bool saveFailed = false;
    bool activate = false;
    bool removalFailed = false;
    bool captureExpired = false;
    std::optional<EngineReport> engine;
    std::optional<std::vector<CookieSite>> cookies;
};

// All engine calls and mutable task data belong to one worker. The sink is
// called without the queue lock, and receives only changed rows by value.
export class DownloadService {
    fs::path exe_, root_, downloads_;
    std::function<void(Change)> sink_;
    std::map<std::uint64_t, Download> tasks_;
    std::unique_ptr<TaskRepository> store_;
    std::set<std::uint64_t> dormant_;
    std::unique_ptr<aria2::Aria2Engine> engine_;
    std::mutex mutex_;
    std::condition_variable_any cv_;
    std::deque<std::function<void()>> pending_;
    const bool listen_;
    bool inboxFailed_ = false;
    Preferences prefs_;
    SettingsRepository settings_{root_};
    CookieRepository cookies_{root_};
    Preferences saved_;
    std::optional<std::chrono::steady_clock::time_point> saveAt_;
    std::optional<inbox::Link> proposal_, browser_;
    std::jthread worker_;

    bool inUse(const fs::path& path) const {
        return std::ranges::any_of(tasks_, [&](const auto& entry) {
            const auto& row = entry.second;
            return row.active() && row.path == path;
        });
    }

    // Never reuse a browser placeholder, a user's existing file or a resume sidecar.
    fs::path captureDestination(const fs::path& preferred) const {
        auto path = preferred;
        for (int i = 1; i <= 10000; ++i) {
            auto sidecar = path;
            sidecar += ".aria2";
            if (!inUse(path) && !fs::exists(fs::symlink_status(path)) &&
                !fs::exists(fs::symlink_status(sidecar))) return path;
            path = preferred.parent_path() / preferred.stem();
            path += " (" + std::to_string(i) + ")";
            path += preferred.extension();
        }
        throw std::runtime_error("No available output name");
    }

    fs::path suggestedName(const inbox::Link& link) const {
        auto name = link.suggestion.value_or("");
        if (name.empty()) {
            auto path = link.url.substr(0, link.url.find_first_of("?#"));
            name = path.substr(path.rfind('/') + 1);
            if (!inbox::safeName(name)) name = "download";
        }
        auto leaf = fs::path(std::u8string(name.begin(), name.end()));
        try {
            auto dir = prefs_.folder.empty() ? downloads_ :
                fs::path(std::u8string(prefs_.folder.begin(), prefs_.folder.end()));
            return captureDestination(dir / leaf).filename();
        } catch (const std::exception&) {
            return leaf; // Keep the picker usable when the configured directory is offline.
        }
    }

    void acknowledge(const std::string& url, const fs::path& capture, bool useBrowser) {
        auto& current = capture.empty() ? proposal_ : browser_;
        if (!current || current->url != url || (!capture.empty() && current->file != capture)) return;
        // Only the explicit browser button may release this specific request.
        if (useBrowser && current->capture())
            fs::rename(current->file, fs::path(capture).replace_extension(".browser"));
        else fs::remove(current->file);
        current.reset();
    }

    void post(std::function<void()> command) {
        {
            std::lock_guard lock(mutex_);
            pending_.push_back(std::move(command));
        }
        cv_.notify_one();
    }

    DownloadEngine& engine() {
        if (!engine_) {
            auto next = std::make_unique<aria2::Aria2Engine>(exe_, root_);
            if (prefs_.limits() != EngineLimits{}) next->limits(prefs_.limits());
            engine_ = std::move(next);
        }
        return *engine_;
    }

    void publish(const Download& task, bool persist = true) {
        if (persist) store_->save(task);
        sink_({task});
    }

    void launch(Download& task) {
        task.files.clear();
        try {
            auto options = task.options;
            if (!options.contains("load-cookies") &&
                (task.url.starts_with("http://") || task.url.starts_with("https://"))) {
                if (auto matched = cookies_.match(task.url)) {
                    auto bytes = matched->u8string();
                    options["load-cookies"] = std::string(bytes.begin(), bytes.end());
                }
            }
            task.gid = engine().start(task.url, task.path, task.gid, options);
            task.status = {};
        } catch (const std::exception& ex) {
            task.status.state = State::failed;
            task.status.speed = 0;
            task.status.connections = 0;
            task.status.errorCode = ex.what();
        }
        publish(task);
    }

    static std::int64_t modified(const fs::path& file) {
        return static_cast<std::int64_t>(fs::last_write_time(file).time_since_epoch().count());
    }

    // Snapshot only files the engine actually produced, never a directory listing.
    void rememberFiles(Download& task) {
        task.files.clear();
        if (task.gid.empty()) return;
        try {
            auto base = task.path.parent_path();
            std::vector<fs::path> names;
            if (!task.knownOutput()) {
                if (!engine_ || task.status.state != State::complete) return;
                names = engine_->torrentFiles(task.gid, base);
                if (names.empty()) return;
                task.path = base / *names.front().begin();
                task.torrentResolved = true;
            } else {
                names.push_back(task.path.filename());
            }
            for (const auto& name : names) {
                auto file = base / name;
                if (!fs::is_regular_file(fs::symlink_status(file))) continue;
                task.files.push_back({name, fs::file_size(file), modified(file)});
            }
        } catch (const std::exception&) {
            // Missing metadata must not turn a finished download into a failed one.
            task.files.clear();
        }
    }

    void deleteFiles(const Download& task) {
        auto refuse = [] { throw std::runtime_error("Cannot verify downloaded file"); };
        if (task.files.empty() || !task.knownOutput() || !task.path.is_absolute()) refuse();
        const auto base = task.path.parent_path();
        std::vector<fs::path> targets;
        for (const auto& entry : task.files) {
            const auto& name = entry.relative;
            if (name.empty() || name.has_root_path() || *name.begin() != task.path.filename() ||
                name.native().contains(fs::path::value_type{})) refuse();
            auto file = base;
            for (const auto& part : name) {
                if (part == ".." || part == "." || part.empty() || part.has_root_path()) refuse();
                file /= part;
                if (fs::is_symlink(fs::symlink_status(file))) refuse();
            }
            if (!fs::exists(file)) continue;
            if (!fs::is_regular_file(file) || fs::file_size(file) != entry.size ||
                (entry.modified && modified(file) != *entry.modified) ||
                fs::canonical(file) != fs::canonical(base) / name) refuse();
            for (const auto& [id, other] : tasks_) {
                if (id == task.id || !other.active()) continue;
                std::error_code ec;
                if (other.path == file || fs::equivalent(other.path, file, ec)) refuse();
            }
            targets.push_back(std::move(file));
        }
        // Validate the entire list before the first removal. Never recurse into a torrent folder.
        for (const auto& file : targets) fs::remove(file);
    }

    void control(Download& task, Action action) {
        if (dormant_.contains(task.id)) {
            if (action == Action::resume) {
                dormant_.erase(task.id);
                launch(task);
            } else if (action == Action::cancel) {
                dormant_.erase(task.id);
                task.status.state = State::removed;
                rememberFiles(task);
                publish(task);
            } else throw std::runtime_error("Task is paused");
            return;
        }
        switch (action) {
        case Action::pause: engine().pause(task.gid); break;
        case Action::resume: engine().resume(task.gid); break;
        case Action::cancel: engine().cancel(task.gid); break;
        case Action::retry:
            if (task.status.state != State::failed && task.status.state != State::removed)
                throw std::runtime_error("Retry requires a stopped task");
            if (engine_ && !task.gid.empty()) {
                try { engine_->removeResult(task.gid); } catch (...) { /* result may have expired */ }
            }
            launch(task);
            break;
        case Action::forgetFiles:
        case Action::forget: {
            if (task.active()) throw std::runtime_error("Cancel before removing a task");
            if (action == Action::forgetFiles) deleteFiles(task);
            auto id = task.id;
            store_->erase(id);
            tasks_.erase(id);
            sink_({.forgotten = id});
            break;
        }
        }
    }

    // A paused download can be resumed by GID in a fresh process, just as
    // after an app restart. Never send its old handle to the new RPC session.
    void checkProcess() {
        if (!engine_ || engine_->alive()) return;
        engine_.reset();
        for (auto& [id, task] : tasks_) {
            if (!task.active() || dormant_.contains(id)) continue;
            if (task.status.state == State::paused) {
                dormant_.insert(id);
                continue;
            }
            task.status.state = State::failed;
            task.status.speed = 0;
            task.status.connections = 0;
            task.status.errorCode = "Engine exited";
            publish(task);
        }
    }

    void refresh() {
        checkProcess();
        for (auto& [id, task] : tasks_) {
            if (!task.active() || dormant_.contains(id)) continue;
            auto previous = task.status.state;
            try {
                auto status = engine().status(task.gid);
                if (task.status == status) continue;
                task.status = std::move(status);
            } catch (const std::exception& ex) {
                if (engine_ && !engine_->alive()) {
                    checkProcess();
                    return;
                }
                sink_({.error = ex.what()});
                continue;
            }
            if (!task.active()) rememberFiles(task);
            publish(task, previous != task.status.state);
        }
    }

    void manageEngine(EngineCommand command) {
        EngineReport report{command};
        try {
            checkProcess();
            if (engine_ && (command == EngineCommand::stop || command == EngineCommand::restart)) {
                // Recheck on the worker: a browser or tray command may have
                // started a transfer since the user opened the monitor.
                std::vector<std::uint64_t> paused;
                for (const auto& [id, row] : tasks_) {
                    if (!row.active() || dormant_.contains(id)) continue;
                    if (row.status.state != State::paused || engine_->status(row.gid).state != State::paused) {
                        report.blocked = true;
                        break;
                    }
                    paused.push_back(id);
                }
                if (!report.blocked) {
                    for (auto id : paused) store_->save(tasks_.at(id));
                    dormant_.insert(paused.begin(), paused.end());
                    auto stopped = std::move(engine_);
                    stopped->shutdown();
                }
            }
            if (!report.blocked && (command == EngineCommand::start || command == EngineCommand::restart))
                engine();
            if (engine_) report.stats = engine_->stats();
        } catch (const std::exception& ex) {
            report.error = ex.what();
        }
        report.running = engine_ != nullptr;
        sink_({.engine = std::move(report)});
    }

    void flushSettings() {
        saveAt_.reset();
        try {
            settings_.save(prefs_);
            saved_ = prefs_;
        } catch (const std::exception& ex) {
            auto changed = prefs_.limits() != saved_.limits();
            prefs_ = saved_;
            sink_({.preferences = prefs_});
            sink_({.error = ex.what(), .saveFailed = true});
            if (changed && engine_) {
                try { engine_->limits(prefs_.limits()); }
                catch (const std::exception& e) { sink_({.error = e.what()}); }
            }
        }
    }

    void run(std::stop_token stop) try {
        store_ = std::make_unique<TaskRepository>(root_);
        if (listen_) {
            try {
                bool recovered = false;
                saved_ = prefs_ = settings_.load([this] { return store_->legacyPreferences(); }, recovered);
                sink_({.preferences = prefs_});
                if (recovered) sink_({.error = "Invalid settings.json backed up. Defaults restored."});
            } catch (const std::exception& ex) {
                sink_({.preferences = Preferences{}});
                sink_({.error = ex.what()});
            }
            sink_({.cookies = cookies_.list()});
        }
        tasks_ = store_->load();
        for (auto& [id, row] : tasks_) {
            if (row.status.state == State::paused) dormant_.insert(id);
            else if (row.active()) {
                launch(row);
                continue;
            }
            // Preserve failed history without replaying old failure notifications.
            sink_({.task = row, .restored = true});
        }
        for (;;) {
            if (listen_) {
                std::error_code ec;
                auto request = root_ / "activate-window";
                if (fs::is_directory(fs::symlink_status(request, ec)) && fs::remove(request, ec))
                    sink_({.activate = true});
            }
            if (browser_ && !browser_->live()) {
                sink_({.capture = browser_->file});
                browser_.reset();
            }
            if (listen_ && !inboxFailed_) {
                try {
                    if (!browser_ && (browser_ = inbox::next(root_, true)))
                        sink_({.proposed = browser_->url, .capture = browser_->file,
                               .canReturnToBrowser = browser_->capture(),
                               .suggestedName = suggestedName(*browser_), .browserSize = browser_->size});
                    if (!proposal_ && (proposal_ = inbox::next(root_, false)))
                        sink_({.proposed = proposal_->url, .fromSystem = proposal_->file.extension() == ".open"});
                } catch (const std::exception&) {
                    inboxFailed_ = true;
                    sink_({.error = "Unable to read link inbox"});
                }
            }
            bool busy = std::ranges::any_of(tasks_, [&](const auto& p) {
                return p.second.active() && !dormant_.contains(p.first);
            });
            std::deque<std::function<void()>> commands;
            {
                std::unique_lock lock(mutex_);
                auto wake = [&] { return !pending_.empty(); };
                if (saveAt_) cv_.wait_until(lock, stop, *saveAt_, wake);
                else if (busy) cv_.wait_for(lock, stop, 300ms, wake);
                else if (listen_) cv_.wait_for(lock, stop, 400ms, wake);
                else cv_.wait(lock, stop, wake);
                commands.swap(pending_);
            }
            if (!commands.empty()) checkProcess();
            for (auto& command : commands) {
                try { command(); }
                catch (const std::exception& ex) { sink_({.error = ex.what()}); }
            }
            if (saveAt_ && std::chrono::steady_clock::now() >= *saveAt_)
                flushSettings();
            refresh();
            if (stop.stop_requested()) {
                std::lock_guard lock(mutex_);
                if (pending_.empty()) break;
            }
        }
        if (saveAt_) flushSettings();
        for (const auto& [id, row] : tasks_) if (row.active()) store_->save(row);
        engine_.reset();
    } catch (const std::exception& ex) {
        engine_.reset();
        sink_({.error = ex.what()});
    }

public:
    DownloadService(fs::path exe, fs::path root, std::function<void(Change)> sink, bool listen = false,
                    fs::path downloads = {})
        : exe_(std::move(exe)), root_(std::move(root)), downloads_(std::move(downloads)), sink_(std::move(sink)),
          listen_(listen), worker_([this](std::stop_token stop) { run(stop); }) {}

    void savePreferences(Preferences prefs) {
        post([this, prefs = std::move(prefs)] {
            bool changed = prefs.limits() != prefs_.limits();
            try {
                if (changed && engine_) engine_->limits(prefs.limits());
                prefs_ = prefs;
                saveAt_ = std::chrono::steady_clock::now() + 300ms;
            } catch (const std::exception& ex) {
                if (changed && engine_) {
                    try { engine_->limits(prefs_.limits()); }
                    catch (const std::exception& failure) { sink_({.error = failure.what()}); }
                }
                sink_({.preferences = prefs_});
                sink_({.error = ex.what(), .saveFailed = true});
            }
        });
    }

    void engineCommand(EngineCommand command) {
        post([this, command] { manageEngine(command); });
    }

    void importCookies(std::string host, fs::path source) {
        post([this, host = std::move(host), source = std::move(source)] {
            cookies_.importFile(host, source);
            sink_({.cookies = cookies_.list()});
        });
    }

    void removeCookies(std::string host) {
        post([this, host = std::move(host)] {
            cookies_.remove(host);
            sink_({.cookies = cookies_.list()});
        });
    }

    void openFromSystem(std::string item) {
        post([this, item = std::move(item)] {
            try { inbox::submitOpen(root_, item); }
            catch (const std::exception& ex) { sink_({.error = ex.what()}); }
        });
    }

    void dismiss(std::string url, fs::path capture = {}, bool useBrowser = false) {
        post([this, url = std::move(url), capture, useBrowser] { acknowledge(url, capture, useBrowser); });
    }

    void add(std::string url, fs::path path, Options options = {}, std::string reviewed = {}, fs::path capture = {}) {
        post([this, url = std::move(url), path = std::move(path), options = std::move(options), reviewed, capture]() mutable {
            if (!capture.empty() && (!browser_ || browser_->file != capture ||
                                     browser_->url != reviewed || url != reviewed)) {
                sink_({.captureExpired = true});
                return;
            }
            auto retry = reviewed.empty() ? std::nullopt : std::exchange(capture.empty() ? proposal_ : browser_, std::nullopt);
            if (!capture.empty() && !retry->claim()) {
                sink_({.captureExpired = true});
                return;
            }
            try {
                auto dest = fs::absolute(path).lexically_normal();
                options.try_emplace("split", std::to_string(prefs_.connections));
                if (!capture.empty()) dest = captureDestination(dest);
                else if (inUse(dest)) throw std::runtime_error("Destination is already in use");
                if (listen_) {
                    options.try_emplace("max-tries", std::to_string(prefs_.tries));
                    options.try_emplace("retry-wait", std::to_string(prefs_.retryWait));
                    options.try_emplace("timeout", std::to_string(prefs_.timeout));
                    options.try_emplace("min-split-size", std::to_string(prefs_.splitMiB) + "M");
                    if (isTorrent(url) || url.starts_with("magnet:?") ||
                        url.substr(0, url.find_first_of("?#")).ends_with(".torrent")) {
                        options.try_emplace("bt-max-peers", std::to_string(prefs_.peers));
                        options.try_emplace("bt-max-uploads-per-torrent", std::to_string(prefs_.btUploads));
                        options.try_emplace("bt-first-last-piece-first", prefs_.btPreview ? "true" : "false");
                        options.try_emplace("enable-dht", prefs_.dht ? "true" : "false");
                        options.try_emplace("enable-peer-exchange", prefs_.peerExchange ? "true" : "false");
                        options.try_emplace("bt-enable-lpd", prefs_.localDiscovery ? "true" : "false");
                        if (prefs_.seedMinutes >= 0)
                            options.try_emplace("seed-time", std::to_string(prefs_.seedMinutes));
                    } else if (url.starts_with("ed2k://|file|")) {
                        options.try_emplace("ed2k-preview-priority", prefs_.ed2kPreview ? "true" : "false");
                    }
                }
                Download row{0, url, dest};
                row.options = options;
                row.id = store_->insert(row);
                if (retry && !retry->capture() && retry->url == reviewed) {
                    std::error_code ec;
                    fs::remove(retry->file, ec);
                    if (ec) sink_({.error = "Could not dismiss inbox entry"});
                }
                auto& task = tasks_.emplace(row.id, std::move(row)).first->second;
                launch(task);
                if (!capture.empty()) retry->finish(task.status.state != State::failed);
            } catch (...) {
                if (!capture.empty()) retry->finish(false);
                throw;
            }
        });
    }

    // Match on the worker, even when the tray was opened before a state change.
    void batch(Action action) {
        post([this, action] {
            for (auto& [id, task] : tasks_) {
                if (acceptsBatch(action, task.status.state)) {
                    try { control(task, action); }
                    catch (const std::exception& ex) { sink_({.error = ex.what()}); }
                }
            }
        });
    }

    void command(std::uint64_t id, Action action) {
        post([this, id, action] {
            auto it = tasks_.find(id);
            if (it == tasks_.end()) throw std::runtime_error("Task no longer exists");
            try { control(it->second, action); }
            catch (const std::exception& ex) {
                sink_({.error = ex.what(), .removalFailed = action == Action::forgetFiles});
            }
        });
    }
};
}
