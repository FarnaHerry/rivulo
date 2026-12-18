module;
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
export module rivulo.inbox;

import std;
import nlohmann.json;

namespace rivulo::inbox {
namespace fs = std::filesystem;
using Json = nlohmann::json;
constexpr std::size_t maxUrl = 16384;

bool valid(const std::string& url) {
    return url.size() <= maxUrl && (url.starts_with("https://") || url.starts_with("http://")) &&
        std::ranges::none_of(url, [](unsigned char c) { return c < 33 || c == 127; });
}

// External clients can only propose HTTP(S) links, never select a path or
// pass engine options. The desktop user reviews each request before download.
export void submit(const fs::path& root, const std::string& url) {
    if (!valid(url)) throw std::invalid_argument("Expected an HTTP(S) link");
    auto dir = root / "inbox";
    fs::create_directories(dir);
    std::random_device rng;
    auto key = std::format("{}-{:08x}{:08x}", std::chrono::system_clock::now().time_since_epoch().count(), rng(), rng());
    auto tmp = dir / (key + ".part");
    std::ofstream out(tmp, std::ios::binary);
    out << url;
    out.close();
    if (!out) throw std::runtime_error("Failed to queue link");
    fs::rename(tmp, dir / (key + ".url"));
}

export struct Link {
    fs::path file;
    std::string url;
};

export std::optional<Link> next(const fs::path& root) {
    const auto dir = root / "inbox";
    if (!fs::exists(dir)) return {};
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() != ".url" || !fs::is_regular_file(e.symlink_status()) ||
            e.file_size() > maxUrl) continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::string url{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (valid(url)) return Link{e.path(), std::move(url)};
    }
    return {};
}

export int nativeHost(const fs::path& root) {
#ifdef _WIN32
    _setmode(0, _O_BINARY);
    _setmode(1, _O_BINARY);
#endif
    std::uint32_t length = 0;
    if (!std::cin.read(reinterpret_cast<char*>(&length), sizeof(length)) || length > 65536) return 1;
    std::string input(length, '\0');
    if (!std::cin.read(input.data(), length)) return 1;
    std::string reply;
    try {
        submit(root, Json::parse(input).at("url").get<std::string>());
        reply = R"({"queued":true})";
    } catch (const std::exception&) { reply = R"({"queued":false})"; }
    length = static_cast<std::uint32_t>(reply.size());
    std::cout.write(reinterpret_cast<char*>(&length), sizeof(length)) << reply << std::flush;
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
                  "serverInfo":{"name":"rivulo","version":"0.1.1"}})");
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
