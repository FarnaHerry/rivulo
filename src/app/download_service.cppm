export module rivulo.download_service;

import std;
export import rivulo.aria2.engine;

namespace rivulo {
namespace fs = std::filesystem;
using namespace std::chrono_literals;

export struct Download {
    std::uint64_t id;
    std::string url;
    fs::path path;
    std::string gid;
    TaskStatus status{};
    bool active() const {
        return status.state == State::queued || status.state == State::downloading ||
               status.state == State::paused;
    }
};

export enum class Action { pause, resume, cancel, retry, forget };

export struct Change {
    std::optional<Download> task;
    std::uint64_t forgotten = 0;
    std::string error;
};

// All engine calls and mutable task data belong to one worker. The sink is
// called without the queue lock, and receives only changed rows by value.
export class DownloadService {
    fs::path exe_, root_;
    std::function<void(Change)> sink_;
    std::map<std::uint64_t, Download> tasks_;
    std::uint64_t nextId_ = 1;
    std::unique_ptr<aria2::Aria2Engine> engine_;
    std::mutex mutex_;
    std::condition_variable_any cv_;
    std::deque<std::function<void()>> pending_;
    std::jthread worker_;

    void post(std::function<void()> command) {
        {
            std::lock_guard lock(mutex_);
            pending_.push_back(std::move(command));
        }
        cv_.notify_one();
    }

    DownloadEngine& engine() {
        if (!engine_) engine_ = std::make_unique<aria2::Aria2Engine>(exe_, root_);
        return *engine_;
    }

    void publish(const Download& task) { sink_({task}); }

    void launch(Download& task) {
        try {
            task.gid = engine().start(task.url, task.path, task.gid);
            task.status = {};
        } catch (const std::exception& ex) {
            task.status.state = State::failed;
            task.status.speed = 0;
            task.status.errorCode = ex.what();
        }
        publish(task);
    }

    void control(Download& task, Action action) {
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
        case Action::forget: {
            if (task.active()) throw std::runtime_error("Cancel before removing a task");
            auto id = task.id;
            tasks_.erase(id);
            sink_({.forgotten = id});
            break;
        }
        }
    }

    void refresh() {
        for (auto& [id, task] : tasks_) {
            if (!task.active()) continue;
            try {
                auto status = engine().status(task.gid);
                if (task.status == status) continue;
                task.status = std::move(status);
            } catch (const std::exception& ex) {
                if (engine_ && !engine_->alive()) {
                    engine_.reset();
                    for (auto& [key, row] : tasks_) {
                        if (!row.active()) continue;
                        row.status.state = State::failed;
                        row.status.speed = 0;
                        row.status.errorCode = "Engine exited";
                        publish(row);
                    }
                    return;
                }
                sink_({.error = ex.what()});
                continue;
            }
            publish(task);
        }
    }

    void run(std::stop_token stop) {
        while (!stop.stop_requested()) {
            bool busy = std::ranges::any_of(tasks_, [](const auto& p) { return p.second.active(); });
            std::deque<std::function<void()>> commands;
            {
                std::unique_lock lock(mutex_);
                auto wake = [&] { return !pending_.empty(); };
                if (busy) cv_.wait_for(lock, stop, 300ms, wake);
                else cv_.wait(lock, stop, wake);
                commands.swap(pending_);
            }
            for (auto& command : commands) {
                try { command(); }
                catch (const std::exception& ex) { sink_({.error = ex.what()}); }
            }
            refresh();
        }
        engine_.reset();
    }

public:
    DownloadService(fs::path exe, fs::path root, std::function<void(Change)> sink)
        : exe_(std::move(exe)), root_(std::move(root)), sink_(std::move(sink)),
          worker_([this](std::stop_token stop) { run(stop); }) {}

    void add(std::string url, fs::path path) {
        post([this, url = std::move(url), path = std::move(path)] {
            auto dest = fs::absolute(path).lexically_normal();
            for (const auto& [id, row] : tasks_)
                if (row.active() && row.path == dest)
                    throw std::runtime_error("Destination is already in use");
            auto id = nextId_++;
            auto& row = tasks_.emplace(id, Download{id, url, dest}).first->second;
            launch(row);
        });
    }

    void command(std::uint64_t id, Action action) {
        post([this, id, action] {
            auto it = tasks_.find(id);
            if (it == tasks_.end()) throw std::runtime_error("Task no longer exists");
            control(it->second, action);
        });
    }
};
}
