module;
#include <sqlite3.h>

export module rivulo.task_repository;

import std;
import nlohmann.json;
export import rivulo.download_engine;

namespace rivulo {
namespace fs = std::filesystem;
using Json = nlohmann::json;

export enum class Appearance { system, light, dark };

export enum class Language { system, chinese, english };

export struct Preferences {
    Appearance appearance = Appearance::system;
    std::string folder; // UTF-8, empty follows the user's Downloads directory.
    int connections = 4;
    bool minimizeToTray = true;
    bool notifications = true;
    Language language = Language::system;
    bool lightweight = false;
    int concurrent = 5;
    int bandwidth = 0; // MiB/s, zero means unlimited.
    int tries = 2;
    int retryWait = 0;
    int timeout = 60;
    int splitMiB = 1;
    int peers = 100;
    bool operator==(const Preferences&) const = default;
};

export struct OutputFile {
    fs::path relative;
    std::uintmax_t size;
    std::optional<std::int64_t> modified;
};

export struct Download {
    std::uint64_t id;
    std::string url;
    fs::path path;
    std::string gid;
    TaskStatus status{};
    Options options;
    bool torrentResolved = false;
    std::vector<OutputFile> files;
    bool knownOutput() const {
        return torrentResolved || (!isTorrent(url) && !url.starts_with("magnet:?"));
    }
    bool active() const {
        return status.state == State::queued || status.state == State::downloading ||
               status.state == State::paused;
    }
};

Json settingsJson(const Preferences& p) {
    Json doc = Json::object();
    doc["lightweight"] = p.lightweight;
    doc["concurrent"] = p.concurrent;
    doc["bandwidth"] = p.bandwidth;
    doc["tries"] = p.tries;
    doc["retryWait"] = p.retryWait;
    doc["timeout"] = p.timeout;
    doc["splitMiB"] = p.splitMiB;
    doc["peers"] = p.peers;
    return doc;
}

void readSettings(Preferences& p, const Json& doc) {
    auto number = [&](const char* key, int& value, int low, int high) {
        value = doc.value(key, value);
        if (value < low || value > high) throw std::runtime_error("Invalid download setting");
    };
    p.lightweight = doc.value("lightweight", false);
    number("concurrent", p.concurrent, 1, 32);
    number("bandwidth", p.bandwidth, 0, 1024);
    number("tries", p.tries, 1, 20);
    number("retryWait", p.retryWait, 0, 60);
    number("timeout", p.timeout, 5, 600);
    number("splitMiB", p.splitMiB, 1, 64);
    number("peers", p.peers, 1, 500);
}

std::string encode(const Download& task) {
    Json doc = Json::object();
    doc["url"] = task.url;
    const auto path = task.path.u8string();
    doc["path"] = std::string(path.begin(), path.end());
    if (task.torrentResolved) doc["torrentResolved"] = true;
    doc["files"] = Json::array();
    for (const auto& file : task.files) {
        auto name = file.relative.generic_u8string();
        auto entry = Json::object();
        entry["name"] = std::string(name.begin(), name.end());
        entry["size"] = file.size;
        if (file.modified) entry["modified"] = *file.modified;
        doc["files"].push_back(std::move(entry));
    }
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
    Download row{id, doc.at("url").get<std::string>(), std::u8string(path.begin(), path.end()),
            doc.at("gid").get<std::string>(),
            {static_cast<State>(state), doc.at("completed").get<std::uint64_t>(),
             doc.at("total").get<std::uint64_t>(), 0, doc.at("error").get<std::string>()}, std::move(options),
            doc.value("torrentResolved", false)};
    if (doc.contains("files")) {
        for (const auto& entry : doc.at("files")) {
            auto name = entry.at("name").get<std::string>();
            OutputFile file{std::u8string(name.begin(), name.end()), entry.at("size").get<std::uintmax_t>()};
            if (entry.contains("modified")) file.modified = entry.at("modified").get<std::int64_t>();
            row.files.push_back(std::move(file));
        }
    } else if (row.status.state == State::complete && row.knownOutput()) {
        // Older records have no file timestamp or multi-file manifest.
        row.files.push_back({row.path.filename(), row.status.total});
    }
    return row;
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

    void ensureColumn(const char* name, const char* migration) {
        auto stmt = prepare("SELECT 1 FROM pragma_table_info('preferences') WHERE name=?");
        check(sqlite3_bind_text(stmt.get(), 1, name, -1, SQLITE_TRANSIENT));
        int result = sqlite3_step(stmt.get());
        if (result == SQLITE_ROW) return;
        if (result != SQLITE_DONE) check(result);
        stmt.reset();
        check(sqlite3_exec(db_.get(), migration, nullptr, nullptr, nullptr));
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
            " payload TEXT NOT NULL);"
            "CREATE TABLE IF NOT EXISTS preferences(id INTEGER PRIMARY KEY CHECK(id=1),"
            " appearance INTEGER NOT NULL, folder TEXT NOT NULL, connections INTEGER NOT NULL,"
            " tray INTEGER NOT NULL, notifications INTEGER NOT NULL,"
            " language INTEGER NOT NULL DEFAULT 0, extra TEXT NOT NULL DEFAULT '{}');", nullptr, nullptr, nullptr));
        ensureColumn("language", "ALTER TABLE preferences ADD COLUMN language INTEGER NOT NULL DEFAULT 0");
        ensureColumn("extra", "ALTER TABLE preferences ADD COLUMN extra TEXT NOT NULL DEFAULT '{}'");
        check(sqlite3_exec(raw, "COMMIT", nullptr, nullptr, nullptr));
    }

    Preferences preferences() {
        auto stmt = prepare("SELECT appearance, folder, connections, tray, notifications, language, extra FROM preferences WHERE id=1");
        auto row = stmt.get();
        auto result = sqlite3_step(row);
        if (result == SQLITE_DONE) return {};
        if (result != SQLITE_ROW) throw std::runtime_error(sqlite3_errmsg(db_.get()));
        const int mode = sqlite3_column_int(row, 0);
        const auto* folder = sqlite3_column_text(row, 1);
        const int count = sqlite3_column_int(row, 2);
        const int lang = sqlite3_column_int(row, 5);
        if (lang < 0 || lang > 2 || !folder || mode < 0 || mode > 2 || count < 1 || count > 64)
            throw std::runtime_error("Invalid desktop preferences");
        Preferences prefs{static_cast<Appearance>(mode), reinterpret_cast<const char*>(folder), count,
                sqlite3_column_int(row, 3) != 0, sqlite3_column_int(row, 4) != 0, static_cast<Language>(lang)};
        readSettings(prefs, Json::parse(reinterpret_cast<const char*>(sqlite3_column_text(row, 6))));
        return prefs;
    }

    void savePreferences(const Preferences& prefs) {
        auto stmt = prepare("INSERT OR REPLACE INTO preferences"
                            "(id, appearance, folder, connections, tray, notifications, language, extra) VALUES(1,?,?,?,?,?,?,?)");
        check(sqlite3_bind_int(stmt.get(), 1, static_cast<int>(prefs.appearance)));
        check(sqlite3_bind_text(stmt.get(), 2, prefs.folder.c_str(), -1, SQLITE_TRANSIENT));
        check(sqlite3_bind_int(stmt.get(), 3, prefs.connections));
        check(sqlite3_bind_int(stmt.get(), 4, prefs.minimizeToTray));
        check(sqlite3_bind_int(stmt.get(), 5, prefs.notifications));
        check(sqlite3_bind_int(stmt.get(), 6, static_cast<int>(prefs.language)));
        check(sqlite3_bind_text(stmt.get(), 7, settingsJson(prefs).dump().c_str(), -1, SQLITE_TRANSIENT));
        if (sqlite3_step(stmt.get()) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_.get()));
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
