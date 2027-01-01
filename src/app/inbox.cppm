module;
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
export module rivulo.inbox;

import std;
import rivulo.instance;
import rivulo.desktop;
import rivulo.download_engine;
import nlohmann.json;

namespace rivulo::inbox {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using namespace std::chrono_literals;
#define RIVULO_STRING_IMPL(x) #x
#define RIVULO_STRING(x) RIVULO_STRING_IMPL(x)
constexpr auto version = RIVULO_STRING(RIVULO_VERSION);
#undef RIVULO_STRING
#undef RIVULO_STRING_IMPL
constexpr std::size_t maxUrl = 16384;

bool valid(const std::string& url) {
    return url.size() <= maxUrl && (url.starts_with("https://") || url.starts_with("http://")) &&
        std::ranges::none_of(url, [](unsigned char c) { return c < 33 || c == 127; });
}

// A suggested leaf name never selects a directory or supplies engine options.
export bool safeName(const std::string& name) {
    if (name.empty() || name.size() > 240 || name.back() == '.' || name.back() == ' ' ||
        name.find_first_of("/\\:\"<>|?*") != std::string::npos ||
        std::ranges::any_of(name, [](unsigned char ch) { return ch < 32 || ch == 127; })) return false;
    auto stem = name.substr(0, name.find('.'));
    while (stem.ends_with(' ')) stem.pop_back();
    for (char& c : stem) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    return stem != "CON" && stem != "PRN" && stem != "AUX" && stem != "NUL" &&
           !((stem.starts_with("COM") || stem.starts_with("LPT")) && stem.size() == 4 &&
             stem.back() >= '0' && stem.back() <= '9');
}

fs::path enqueue(const fs::path& root, const std::string& url, const char* suffix,
                 std::optional<std::string> suggestion = {}, std::uint64_t size = 0) {
    auto dir = root / "inbox";
    fs::create_directories(dir);
    std::random_device rng;
    auto key = std::format("{}-{:08x}{:08x}", std::chrono::system_clock::now().time_since_epoch().count(), rng(), rng());
    auto tmp = dir / (key + ".part");
    std::ofstream out(tmp, std::ios::binary);
    out << url;
    if (suggestion) out << '\n' << (safeName(*suggestion) ? *suggestion : "");
    if (suggestion && size) out << '\n' << size;
    out.close();
    if (!out) throw std::runtime_error("Failed to queue link");
    auto file = dir / (key + suffix);
    fs::rename(tmp, file);
    return file;
}

export enum class Source { proposal, manual, capture };

export fs::path submit(const fs::path& root, const std::string& url, Source source = Source::proposal,
                       std::optional<std::string> suggestion = {}, std::uint64_t size = 0) {
    if (!valid(url)) throw std::invalid_argument("Expected an HTTP(S) link");
    if (source == Source::capture) return enqueue(root, url, ".capture", suggestion, size);
    // Keep manual sends readable by older desktops, but route them to the browser editor.
    return enqueue(root, url, source == Source::manual ? ".manual.url" : ".url");
}

// OS activations stay separate from HTTP-only browser, MCP and command-line submissions.
bool associated(const std::string& value) {
    if (value.empty() || value.size() > maxUrl ||
        std::ranges::any_of(value, [](unsigned char c) { return c < 32 || c == 127; })) return false;
    if (value.starts_with("magnet:?")) return value.size() > 8;
    if (value.starts_with("ed2k:")) return value.starts_with("ed2k://|file|") && value.size() > 13;
    if (!isTorrent(value) || value.starts_with("//") || value.starts_with("\\\\")) return false;
    auto file = fs::path(std::u8string(value.begin(), value.end()));
    return file.is_absolute();
}

export void submitOpen(const fs::path& root, std::string value) {
    if (value.starts_with("file:///")) {
        std::string path;
        for (std::size_t i = 7; i < value.size(); ++i) {
            if (value[i] != '%') { path += value[i]; continue; }
            unsigned byte{};
            if (i + 2 >= value.size()) throw std::invalid_argument("Incomplete file URI");
            auto start = value.data() + i + 1;
            auto result = std::from_chars(start, start + 2, byte, 16);
            if (result.ec != std::errc{} || result.ptr != start + 2) throw std::invalid_argument("Invalid file URI");
            path += static_cast<char>(byte);
            i += 2;
        }
#ifdef _WIN32
        if (path.size() >= 3 && path[2] == ':') path.erase(0, 1);
#endif
        value = std::move(path);
    } else if (value.starts_with("ed2k://")) {
        for (std::size_t i = 7; i + 2 < value.size(); ++i)
            if (value.compare(i, 3, "%7C") == 0 || value.compare(i, 3, "%7c") == 0)
                value.replace(i, 3, "|");
    }
    if (!associated(value)) throw std::invalid_argument("Expected a local torrent, magnet or ED2K file link");
    if (isTorrent(value)) {
        auto path = fs::path(std::u8string(value.begin(), value.end()));
        if (!fs::is_regular_file(path)) throw std::invalid_argument("Torrent file not found");
        auto normalized = path.make_preferred().u8string();
        value.assign(normalized.begin(), normalized.end());
    }
    enqueue(root, value, ".open");
}

export struct Link {
    fs::path file;
    std::string url;
    std::optional<std::string> suggestion;

    std::uint64_t size = 0;
    bool capture() const { return file.extension() == ".capture"; }
    bool live() const {
        std::error_code ec;
        auto modified = fs::last_write_time(file, ec);
        return !ec && (!capture() || fs::file_time_type::clock::now() - modified < 6s);
    }

    // Claim atomically against the native host's timeout before creating a task.
    bool claim() const {
        // Manual sends have no waiting host. Keep the file until the task is saved.
        if (!capture()) return live();
        if (!live()) return false;
        auto taking = fs::path(file).replace_extension(".taking");
        // Recheck ownership after the user spent time in the dialog. The host
        // only grants the claim while this exact download is still paused.
        auto checking = fs::path(file).replace_extension(".checking");
        std::error_code ec;
        fs::rename(file, suggestion ? checking : taking, ec);
        if (ec == std::errc::no_such_file_or_directory) return false;
        if (ec) throw std::system_error(ec);
        if (!suggestion) return true; // Original 0.1.2 extension.
        auto limit = std::chrono::steady_clock::now() + 3s;
        while (fs::exists(checking) && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(25ms);
        return !fs::remove(checking) && fs::exists(taking);
    }
    void finish(bool accepted) const {
        if (!capture()) return;
        auto taking = fs::path(file).replace_extension(".taking");
        if (accepted) fs::rename(taking, fs::path(file).replace_extension(".accepted"));
        else fs::remove(taking);
    }
};

export std::optional<Link> next(const fs::path& root, bool browser) {
    const auto dir = root / "inbox";
    if (!fs::exists(dir)) return {};
    std::optional<Link> first;
    for (const auto& e : fs::directory_iterator(dir)) {
        auto ext = e.path().extension();
        if (ext != ".capture" && ext != ".url" && ext != ".open") continue;
        const bool manual = ext == ".url" && e.path().stem().extension() == ".manual";
        if (browser != (manual || ext == ".capture")) continue;
        if (!fs::is_regular_file(e.symlink_status())) continue;
        std::error_code ec;
        if (e.file_size(ec) > maxUrl + 262 || ec) continue;
        if (ext == ".capture" && !Link{e.path(), {}}.live()) {
            fs::remove(e.path(), ec);
            continue;
        }
        if (first && first->file < e.path()) continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::string url{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        std::optional<std::string> suggestion;
        std::uint64_t size = 0;
        auto split = url.find('\n');
        if (ext == ".capture" && split != std::string::npos) {
            suggestion = url.substr(split + 1);
            url.resize(split);
            if (auto line = suggestion->find('\n'); line != std::string::npos) {
                std::from_chars(suggestion->data() + line + 1, suggestion->data() + suggestion->size(), size);
                suggestion->resize(line);
            }
            if (!safeName(*suggestion)) suggestion->clear();
        }
        if (ext == ".open" ? associated(url) : valid(url))
            first = Link{e.path(), std::move(url), std::move(suggestion), size};
    }
    return first;
}

Json readFrame() {
    std::uint32_t length = 0;
    if (!std::cin.read(reinterpret_cast<char*>(&length), sizeof(length)) || length > 65536)
        throw std::runtime_error("Invalid native message");
    std::string input(length, '\0');
    if (!std::cin.read(input.data(), length)) throw std::runtime_error("Short native message");
    return Json::parse(input);
}

void writeFrame(const Json& message) {
    auto reply = message.dump();
    auto length = static_cast<std::uint32_t>(reply.size());
    std::cout.write(reinterpret_cast<char*>(&length), sizeof(length)) << reply << std::flush;
}

// Explicit browser handback and engine acceptance have separate receipts.
// A missing receipt after handoff (close, timeout, or failure) means cancel.
Json captureDownload(const fs::path& root, const Json& request) {
    if (!DesktopInstance::running(root)) return {{"status", "offline"}};
    DesktopInstance::allowActivation(root);
    std::optional<std::string> name;
    if (request.value("verify", false)) name = request.value("name", std::string{});
    auto offer = submit(root, request.at("link").get<std::string>(), Source::capture, name, request.value("size", std::uint64_t{}));
    auto checking = fs::path(offer).replace_extension(".checking");
    auto taking = fs::path(offer).replace_extension(".taking");
    auto accepted = fs::path(offer).replace_extension(".accepted");
    auto browser = fs::path(offer).replace_extension(".browser");
    const bool split = request.at("op") == "review";
    if (split) writeFrame({{"status", "pending"}});
    const auto cancelled = split ? "cancelled" : "returned";
    auto limit = std::chrono::steady_clock::now() + 120s;
    while (fs::exists(offer)) {
        if (std::chrono::steady_clock::now() >= limit || !DesktopInstance::running(root)) {
            if (fs::remove(offer)) return {{"status", cancelled}};
            break;
        }
        std::error_code ec;
        fs::last_write_time(offer, fs::file_time_type::clock::now(), ec);
        std::this_thread::sleep_for(150ms);
    }
    if (fs::remove(browser)) return {{"status", "returned"}};
    if (name && fs::exists(checking)) {
        bool holding = false;
        try {
            writeFrame({{"status", "verify"}});
            holding = readFrame().value("holding", false);
        } catch (const std::exception&) {}
        std::error_code ec;
        if (holding) fs::rename(checking, taking, ec);
        if (!holding || ec) {
            fs::remove(checking, ec);
            return {{"status", cancelled}};
        }
    }
    // Once claimed, give the engine time to reply even at the review deadline.
    auto launched = std::chrono::steady_clock::now() + 30s;
    while (fs::exists(taking) && std::chrono::steady_clock::now() < launched)
        std::this_thread::sleep_for(100ms);
    return {{"status", fs::remove(accepted) ? "accepted" : cancelled}};
}

Json browserRequest(const fs::path& root, const fs::path& program, const Json& request) {
    auto op = request.value("op", std::string("send"));
    if (op == "ping") return {{"protocol", 1}, {"running", DesktopInstance::running(root)}};
    const bool capture = op == "capture" || op == "review";
    if ((capture || op == "send") && request.value("launch", false) &&
        valid(request.at(capture ? "link" : "url").get<std::string>()) &&
        !DesktopInstance::running(root) && desktop::launchReview(program)) {
        auto deadline = std::chrono::steady_clock::now() + 8s;
        while (!DesktopInstance::running(root) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(80ms);
    }
    // Use a distinct field so a v0.1.1 host cannot queue an unconfirmed capture.
    if (capture) return captureDownload(root, request);
    if (op != "send") throw std::invalid_argument("Unknown operation");
    if (DesktopInstance::running(root)) DesktopInstance::allowActivation(root);
    submit(root, request.at("url").get<std::string>(), Source::manual);
    return {{"queued", true}};
}

export int nativeHost(const fs::path& root, const fs::path& program) {
#ifdef _WIN32
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
#endif
    try { writeFrame(browserRequest(root, program, readFrame())); }
    catch (const std::exception&) { writeFrame({{"queued", false}}); }
    return 0;
}

export int mcp(const fs::path& root) {
    for (std::string line; std::getline(std::cin, line);) {
        auto request = Json::parse(line, nullptr, false);
        auto reply = Json::object();
        reply["jsonrpc"] = "2.0";
        reply["id"] = nullptr;
        try {
            if (!request.is_object()) throw std::invalid_argument("Invalid request");
            if (!request.contains("id")) continue;
            reply["id"] = request.at("id");
            auto method = request.at("method").get<std::string>();
            if (method == "initialize") {
                reply["result"] = Json::parse(R"({
                  "protocolVersion":"2025-06-18","capabilities":{"tools":{}},
                  "serverInfo":{"name":"rivulo"}})");
                reply["result"]["serverInfo"]["version"] = version;
            } else if (method == "ping") reply["result"] = Json::object();
            else if (method == "tools/list") {
                reply["result"] = Json::parse(R"({"tools":[{"name":"propose_download",
                  "description":"Send an HTTP(S) link to Rivulo for user confirmation",
                  "inputSchema":{"type":"object","properties":{"url":{"type":"string"}},
                  "required":["url"],"additionalProperties":false}}]})");
            } else if (method == "tools/call" && request.at("params").at("name") == "propose_download") {
                submit(root, request.at("params").at("arguments").at("url").get<std::string>());
                reply["result"] = Json::parse(R"({"content":[{"type":"text","text":"Queued for review in Rivulo"}]})");
            } else {
                reply["error"] = Json::parse(R"({"code":-32601,"message":"Method not found"})");
            }
        } catch (const std::exception&) {
            reply["error"] = Json::parse(R"({"code":-32602,"message":"Invalid request or inbox unavailable"})");
        }
        std::cout << reply.dump() << std::endl;
    }
    return 0;
}
}
