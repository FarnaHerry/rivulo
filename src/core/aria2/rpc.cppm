module;
#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>
#include <ixwebsocket/IXBase64.h>

export module rivulo.aria2.rpc;

import std;
import nlohmann.json;

namespace rivulo::aria2 {
using Json = nlohmann::json;
using namespace std::chrono_literals;

export std::string torrentData(const std::string& source) {
    std::filesystem::path path(std::u8string(source.begin(), source.end()));
    if (!path.is_absolute() || !std::filesystem::is_regular_file(path) ||
        std::filesystem::file_size(path) > 8 * 1024 * 1024)
        throw std::invalid_argument("Expected an absolute path to a torrent up to 8 MiB");
    std::ifstream file(path, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (bytes.empty() || bytes.front() != 'd' || file.bad())
        throw std::runtime_error("Cannot read torrent");
    return macaron::Base64::Encode(bytes);
}

export struct Network {
    Network() {
        if (!ix::initNetSystem()) throw std::runtime_error("Network initialization failed");
    }
    Network(const Network&) = delete;
    ~Network() { ix::uninitNetSystem(); }
};

// One caller, one outstanding request. The IX worker only delivers replies
// and invalidations. A notification never overwrites confirmed task state.
export class Rpc {
    std::mutex mutex_;
    std::condition_variable cv_;
    bool connected_ = false;
    bool changed_ = false;
    unsigned requestId_ = 0;
    std::optional<Json> reply_;
    std::string token_;
    ix::WebSocket socket_;

    void receive(const ix::WebSocketMessagePtr& message) {
        using Type = ix::WebSocketMessageType;
        std::lock_guard lock(mutex_);
        if (message->type == Type::Open) {
            connected_ = true;
        } else if (message->type == Type::Error || message->type == Type::Close) {
            connected_ = false;
        } else if (message->type == Type::Message) {
            auto data = Json::parse(message->str, nullptr, false);
            if (!data.is_object()) return;
            if (data.contains("method")) {
                changed_ = true;
            } else if (data.contains("id") && data["id"] == requestId_) {
                reply_ = std::move(data);
            }
        }
        cv_.notify_all();
    }

public:
    Rpc(int port, const std::string& secret) : token_("token:" + secret) {
        socket_.setUrl("ws://127.0.0.1:" + std::to_string(port) + "/jsonrpc");
        socket_.setMaxWaitBetweenReconnectionRetries(250);
        socket_.setOnMessageCallback([this](const auto& message) { receive(message); });
        socket_.start();
    }
    ~Rpc() { socket_.stop(); }

    bool ready() {
        std::unique_lock lock(mutex_);
        return cv_.wait_for(lock, 100ms, [this] { return connected_; });
    }

    Json call(const std::string& method, Json params = Json::array(),
              std::chrono::milliseconds timeout = 5s) {
        std::unique_lock lock(mutex_);
        if (!connected_) throw std::runtime_error("aria2-next disconnected");
        reply_.reset();
        params.insert(params.begin(), token_);
        Json request = Json::object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++requestId_;
        request["method"] = "aria2." + method;
        request["params"] = std::move(params);
        lock.unlock();
        if (!socket_.send(request.dump()).success)
            throw std::runtime_error("Cannot send " + method);
        lock.lock();
        if (!cv_.wait_for(lock, timeout, [this] { return reply_.has_value() || !connected_; }))
            throw std::runtime_error("No response to " + method);
        if (!reply_) throw std::runtime_error("aria2-next disconnected");
        if (reply_->contains("error")) {
            const auto& error = reply_->at("error");
            throw std::runtime_error(method + " failed, RPC code " + error.at("code").dump());
        }
        return std::move(reply_->at("result"));
    }

    void waitForChange(std::chrono::milliseconds timeout) {
        std::unique_lock lock(mutex_);
        cv_.wait_for(lock, timeout, [this] { return changed_ || !connected_; });
        changed_ = false;
    }
};
}
