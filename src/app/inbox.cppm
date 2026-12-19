module;
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
export module rivulo.inbox;

import std;
import rivulo.instance;
import rivulo.desktop;
import nlohmann.json;

namespace rivulo::inbox {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using namespace std::chrono_literals;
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

export fs::path submit(const fs::path& root, const std::string& url, bool capture = false,
                       std::optional<std::string> suggestion = {}, std::uint64_t size = 0) {
    if (!valid(url)) throw std::invalid_argument("Expected an HTTP(S) link");
    auto dir = root / "inbox";
    fs::create_directories(dir);
    std::random_device rng;
    auto key = std::format("{}-{:08x}{:08x}", std::chrono::system_clock::now().time_since_epoch().count(), rng(), rng());
    auto tmp = dir / (key + ".part");
    std::ofstream out(tmp, std::ios::binary);
    out << url;
    if (capture && suggestion) out << '\n' << (safeName(*suggestion) ? *suggestion : "");
    if (capture && suggestion && size) out << '\n' << size;
    out.close();
    if (!out) throw std::runtime_error("Failed to queue link");
    auto file = dir / (key + (capture ? ".capture" : ".url"));
    fs::rename(tmp, file);
    return file;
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
        return !ec && fs::file_time_type::clock::now() - modified < 6s;
    }

    // Claim atomically against the native host's timeout before creating a task.
    bool claim() const {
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
        auto taking = fs::path(file).replace_extension(".taking");
        if (accepted) fs::rename(taking, fs::path(file).replace_extension(".accepted"));
        else fs::remove(taking);
    }
};

export std::optional<Link> next(const fs::path& root, bool capture) {
    const auto dir = root / "inbox";
    if (!fs::exists(dir)) return {};
    std::optional<Link> first;
    for (const auto& e : fs::directory_iterator(dir)) {
        auto ext = e.path().extension();
        if (ext != (capture ? ".capture" : ".url") || !fs::is_regular_file(e.symlink_status())) continue;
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
        if (valid(url)) first = Link{e.path(), std::move(url), std::move(suggestion), size};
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
    auto offer = submit(root, request.at("link").get<std::string>(), true, name, request.value("size", std::uint64_t{}));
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
        !DesktopInstance::running(root) && desktop::launch(program, capture)) {
        auto deadline = std::chrono::steady_clock::now() + 8s;
        while (!DesktopInstance::running(root) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(80ms);
    }
    // Use a distinct field so a v0.1.1 host cannot queue an unconfirmed capture.
    if (capture) return captureDownload(root, request);
    if (op != "send") throw std::invalid_argument("Unknown operation");
    submit(root, request.at("url").get<std::string>());
    std::error_code ec;
    if (DesktopInstance::running(root)) {
        DesktopInstance::allowActivation(root);
        fs::create_directory(root / "activate-window", ec);
    }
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
                  "serverInfo":{"name":"rivulo","version":"0.1.2"}})");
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
