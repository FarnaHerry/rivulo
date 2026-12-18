module;
#include <sqlite3.h>

export module rivulo.task_repository;

import std;
import nlohmann.json;
export import rivulo.download_engine;

namespace rivulo {
namespace fs = std::filesystem;
using Json = nlohmann::json;

export struct Download {
    std::uint64_t id;
    std::string url;
    fs::path path;
    std::string gid;
    TaskStatus status{};
    Options options;
    bool active() const {
        return status.state == State::queued || status.state == State::downloading ||
               status.state == State::paused;
    }
};

std::string encode(const Download& task) {
    Json doc = Json::object();
    doc["url"] = task.url;
    const auto path = task.path.u8string();
    doc["path"] = std::string(path.begin(), path.end());
    doc["gid"] = task.gid;
    doc["state"] = static_cast<int>(task.status.state);
    doc["completed"] = task.status.completed;
    doc["total"] = task.status.total;
    doc["error"] = task.status.errorCode;
    doc["options"] = Json::object();
    for (const auto& [key, value] : task.options) doc["options"][key] = value;
    return doc.dump();
}

Download decode(std::uint64_t id, const char* payload) {
    auto doc = Json::parse(payload);
    auto path = doc.at("path").get<std::string>();
    auto state = doc.at("state").get<int>();
    if (state < 0 || state > static_cast<int>(State::removed))
        throw std::runtime_error("Invalid task state");
    Options options;
    if (doc.contains("options")) {
        for (const auto& item : doc.at("options").items())
            options.emplace(item.key(), item.value().get<std::string>());
    }
    return {id, doc.at("url").get<std::string>(), std::u8string(path.begin(), path.end()),
            doc.at("gid").get<std::string>(),
            {static_cast<State>(state), doc.at("completed").get<std::uint64_t>(),
             doc.at("total").get<std::uint64_t>(), 0, doc.at("error").get<std::string>()}, std::move(options)};
}

export class TaskRepository {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db_{nullptr, sqlite3_close};

    void check(int rc) const {
        if (rc != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db_.get()));
    }

    auto prepare(const char* sql) {
        sqlite3_stmt* raw = nullptr;
        check(sqlite3_prepare_v2(db_.get(), sql, -1, &raw, nullptr));
        return std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>(raw, sqlite3_finalize);
    }

    void execute(const char* sql, std::uint64_t id, const std::string& data = {}) {
        auto stmt = prepare(sql);
        if (id) check(sqlite3_bind_int64(stmt.get(), 1, id));
        if (!data.empty())
            check(sqlite3_bind_text(stmt.get(), id ? 2 : 1, data.c_str(), -1, SQLITE_TRANSIENT));
        auto rc = sqlite3_step(stmt.get());
        if (rc != SQLITE_DONE) check(rc);
    }

public:
    explicit TaskRepository(const fs::path& root) {
        fs::create_directories(root);
        sqlite3* raw = nullptr;
        const auto file = (root / "rivulo.db").u8string();
        int rc = sqlite3_open(reinterpret_cast<const char*>(file.c_str()), &raw);
        db_.reset(raw);
        check(rc);
        // A second writer must not start another engine against this state directory.
        check(sqlite3_exec(raw, "PRAGMA locking_mode=EXCLUSIVE; BEGIN EXCLUSIVE;"
            "CREATE TABLE IF NOT EXISTS tasks(id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " payload TEXT NOT NULL); COMMIT;", nullptr, nullptr, nullptr));
    }

    std::map<std::uint64_t, Download> load() {
        std::map<std::uint64_t, Download> rows;
        auto stmt = prepare("SELECT id, payload FROM tasks ORDER BY id");
        int rc;
        while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
            auto id = sqlite3_column_int64(stmt.get(), 0);
            auto text = sqlite3_column_text(stmt.get(), 1);
            if (!text || id <= 0) throw std::runtime_error("Invalid task record");
            rows.emplace(id, decode(id, reinterpret_cast<const char*>(text)));
        }
        if (rc != SQLITE_DONE) check(rc);
        return rows;
    }

    std::uint64_t insert(const Download& row) {
        execute("INSERT INTO tasks(payload) VALUES(?)", 0, encode(row));
        return sqlite3_last_insert_rowid(db_.get());
    }
    void save(const Download& row) {
        execute("UPDATE tasks SET payload=?2 WHERE id=?1", row.id, encode(row));
    }
    void erase(std::uint64_t id) { execute("DELETE FROM tasks WHERE id=?", id); }
};
}
