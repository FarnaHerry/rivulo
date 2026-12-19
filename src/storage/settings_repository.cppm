export module rivulo.settings_repository;
import std;
import nlohmann.json;
import rivulo.download_engine;

namespace rivulo {
namespace fs = std::filesystem;
using Json = nlohmann::json;

export enum class Appearance { system, light, dark };

export enum class Language { system, chinese, english };

export struct Preferences {
    Appearance appearance = Appearance::system;
    std::string folder; // UTF-8, empty follows the user's Downloads directory.
    int connections = defaultConnections;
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

namespace {
constexpr std::array themes{"system", "light", "dark"};
constexpr std::array languages{"system", "zh-CN", "en"};

int number(const Json& group, const char* key, int fallback, int low, int high) {
    if (!group.contains(key)) return fallback;
    const auto& value = group.at(key);
    if (!value.is_number_integer() || value < low || value > high)
        throw std::invalid_argument(std::string("Invalid setting: ") + key);
    return value.get<int>();
}

int choice(const Json& group, const char* key, const auto& names) {
    auto value = group.value(key, std::string(names.front()));
    auto it = std::ranges::find(names, value);
    if (it == names.end()) throw std::invalid_argument(std::string("Invalid setting: ") + key);
    return static_cast<int>(it - names.begin());
}

Preferences parse(const Json& doc) {
    Preferences p;
    auto get = [&](const char* key) {
        auto group = doc.value(key, Json::object());
        if (!group.is_object()) throw std::invalid_argument("Expected settings section");
        return group;
    };
    auto appearance = get("appearance"), behavior = get("behavior"), download = get("download");
    auto network = get("network"), bt = get("bittorrent");
    p.appearance = static_cast<Appearance>(choice(appearance, "theme", themes));
    p.language = static_cast<Language>(choice(appearance, "language", languages));
    p.minimizeToTray = behavior.value("minimizeToTray", p.minimizeToTray);
    p.notifications = behavior.value("notifications", p.notifications);
    p.lightweight = behavior.value("lightweightMode", p.lightweight);
    p.folder = download.value("directory", p.folder);
    if (p.folder.contains('\0')) throw std::invalid_argument("Invalid download directory");
    p.connections = number(download, "connectionsPerDownload", p.connections, 1, 64);
    p.concurrent = number(download, "maxConcurrentDownloads", p.concurrent, 1, 32);
    p.bandwidth = number(download, "speedLimitMiB", p.bandwidth, 0, 1024);
    p.tries = number(network, "maxTries", p.tries, 1, 20);
    p.retryWait = number(network, "retryInterval", p.retryWait, 0, 60);
    p.timeout = number(network, "timeout", p.timeout, 5, 600);
    p.splitMiB = number(network, "minSplitSizeMiB", p.splitMiB, 1, 64);
    p.peers = number(bt, "maxPeers", p.peers, 1, 500);
    return p;
}
}

export class SettingsRepository {
    fs::path path_;
    Json document_ = Json::object();
    bool writable_ = false;

public:
    explicit SettingsRepository(const fs::path& root) : path_(root / "settings.json") {}

    Preferences load(const std::function<Preferences()>& migrate, bool& recovered) {
        if (!fs::exists(path_)) {
            auto initial = migrate();
            writable_ = true;
            save(initial);
            return initial;
        }
        std::ifstream input(path_, std::ios::binary);
        if (!input) throw std::runtime_error("Cannot read settings.json");
        std::string text(std::istreambuf_iterator<char>{input}, {});
        input.close();
        auto doc = Json::parse(text, nullptr, false);
        if (doc.is_object() && doc.contains("version") && doc.at("version") != 1)
            throw std::runtime_error("Unsupported settings.json version. File left unchanged.");
        try {
            auto p = parse(doc);
            document_ = std::move(doc);
            writable_ = true;
            return p;
        } catch (const Json::exception&) {
            // Malformed or incorrectly typed fields fall through to recovery.
        } catch (const std::invalid_argument&) {}
        auto backup = path_;
        backup += ".broken-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        fs::copy_file(path_, backup);
        writable_ = true;
        save({});
        recovered = true;
        return {};
    }

    void save(const Preferences& p) {
        if (!writable_) throw std::runtime_error("settings.json is read-only");
        auto& doc = document_;
        doc["version"] = 1;
        doc["appearance"]["theme"] = themes.at(static_cast<int>(p.appearance));
        doc["appearance"]["language"] = languages.at(static_cast<int>(p.language));
        doc["behavior"]["minimizeToTray"] = p.minimizeToTray;
        doc["behavior"]["notifications"] = p.notifications;
        doc["behavior"]["lightweightMode"] = p.lightweight;
        doc["download"]["directory"] = p.folder;
        doc["download"]["connectionsPerDownload"] = p.connections;
        doc["download"]["maxConcurrentDownloads"] = p.concurrent;
        doc["download"]["speedLimitMiB"] = p.bandwidth;
        doc["network"]["maxTries"] = p.tries;
        doc["network"]["retryInterval"] = p.retryWait;
        doc["network"]["timeout"] = p.timeout;
        doc["network"]["minSplitSizeMiB"] = p.splitMiB;
        doc["bittorrent"]["maxPeers"] = p.peers;

        auto temp = path_;
        temp += ".tmp-" + std::to_string(std::random_device{}());
        std::ofstream out(temp, std::ios::binary | std::ios::noreplace);
        if (!out) throw std::runtime_error("Cannot create temporary settings file");
        try {
            out << doc.dump(2) << '\n';
            out.close();
            if (!out) throw std::runtime_error("Cannot write settings.json");
            fs::rename(temp, path_);
        } catch (...) {
            out.close();
            std::error_code ignored;
            fs::remove(temp, ignored);
            throw;
        }
    }
};
}
