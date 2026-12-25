export module rivulo.cookie_repository;

import std;

namespace rivulo {
namespace fs = std::filesystem;

export struct CookieSite {
    std::string host;
    std::size_t count = 0;
    bool operator==(const CookieSite&) const = default;
};

namespace cookie_detail {
constexpr std::uintmax_t maxCookieFileBytes = 8 * 1024 * 1024;
constexpr std::size_t maxHostLength = 253;

std::string lowerAscii(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input) out.push_back(static_cast<char>(std::tolower(ch)));
    return out;
}

std::string trim(std::string_view input) {
    auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    auto last = input.find_last_not_of(" \t\r\n");
    return std::string(input.substr(first, last - first + 1));
}

std::string utf8(const fs::path& path) {
    auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

void restrictPermissions(const fs::path& path, bool directory) {
#ifndef _WIN32
    std::error_code ec;
    fs::permissions(path,
        directory ? (fs::perms::owner_all) : (fs::perms::owner_read | fs::perms::owner_write),
        fs::perm_options::replace, ec);
#else
    (void)path;
    (void)directory;
#endif
}

std::int64_t nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

bool validBool(std::string_view value) {
    auto low = lowerAscii(value);
    return low == "true" || low == "false";
}

bool parseExpiry(std::string_view value, std::int64_t& out) {
    if (value.empty()) return false;
    auto end = value.data() + value.size();
    auto res = std::from_chars(value.data(), end, out);
    return res.ec == std::errc{} && res.ptr == end && out >= 0;
}

std::vector<std::string_view> splitTabs(std::string_view line) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        auto pos = line.find('\t', start);
        if (pos == std::string_view::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

std::size_t countEntries(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return 0;
    std::size_t count = 0;
    for (std::string line; std::getline(input, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.starts_with('#') && !line.starts_with("#HttpOnly_")) continue;
        ++count;
    }
    return count;
}
}

export std::string normalizeCookieHost(std::string_view raw) {
    auto s = cookie_detail::trim(raw);
    if (s.empty()) return {};
    if (auto scheme = s.find("://"); scheme != std::string::npos) {
        s = s.substr(scheme + 3);
        if (auto slash = s.find_first_of("/?#"); slash != std::string::npos) s.resize(slash);
        if (auto at = s.rfind('@'); at != std::string::npos) s.erase(0, at + 1);
    } else if (s.find_first_of("/?#@") != std::string::npos) {
        return {};
    }
    if (!s.empty() && s.front() == '[') return {}; // IPv6 hostnames are not used as site filenames.
    if (auto colon = s.find(':'); colon != std::string::npos) s.resize(colon);
    while (!s.empty() && s.front() == '.') s.erase(s.begin());
    while (!s.empty() && s.back() == '.') s.pop_back();
    s = cookie_detail::lowerAscii(s);
    if (s.empty() || s.size() > cookie_detail::maxHostLength) return {};
    if (s.front() == '-' || s.back() == '-' || s.contains("..")) return {};
    for (unsigned char ch : s) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-';
        if (!ok) return {};
    }
    return s;
}

export std::string extractHttpHost(std::string_view url) {
    if (!url.starts_with("http://") && !url.starts_with("https://")) return {};
    return normalizeCookieHost(url);
}

export bool cookieHostCovers(std::string_view siteHost, std::string_view targetHost) {
    if (siteHost.empty() || targetHost.empty()) return false;
    if (targetHost == siteHost) return true;
    return targetHost.size() > siteHost.size() + 1 &&
           targetHost.ends_with(siteHost) &&
           targetHost[targetHost.size() - siteHost.size() - 1] == '.';
}

export class CookieRepository {
    fs::path dir_;

    fs::path fileFor(const std::string& host) const {
        return dir_ / (host + ".txt");
    }

    void writeSiteFile(const std::string& host, const std::vector<std::string>& lines) const {
        fs::create_directories(dir_);
        cookie_detail::restrictPermissions(dir_, true);
        auto target = fileFor(host);
        auto temp = target;
        temp += ".tmp-" + std::to_string(std::random_device{}());
        std::ofstream out(temp, std::ios::binary | std::ios::noreplace);
        if (!out) throw std::runtime_error("Cannot create cookie file");
        try {
            out << "# Netscape HTTP Cookie File\n";
            for (const auto& line : lines) out << line << '\n';
            out.close();
            if (!out) throw std::runtime_error("Cannot write cookie file");
            cookie_detail::restrictPermissions(temp, false);
            fs::rename(temp, target);
        } catch (...) {
            out.close();
            std::error_code ignored;
            fs::remove(temp, ignored);
            throw;
        }
    }

public:
    explicit CookieRepository(const fs::path& root) : dir_(root / "cookies") {}

    std::vector<CookieSite> list() const {
        std::vector<CookieSite> sites;
        std::error_code ec;
        if (!fs::is_directory(dir_, ec)) return sites;
        for (const auto& entry : fs::directory_iterator(dir_, ec)) {
            if (!fs::is_regular_file(entry.symlink_status(ec))) continue;
            auto path = entry.path();
            if (path.extension() != ".txt") continue;
            auto host = normalizeCookieHost(cookie_detail::utf8(path.stem()));
            if (host.empty() || cookie_detail::utf8(path.stem()) != host) continue;
            auto count = cookie_detail::countEntries(path);
            if (count > 0) sites.push_back({std::move(host), count});
        }
        std::ranges::sort(sites, {}, &CookieSite::host);
        return sites;
    }

    std::optional<fs::path> match(std::string_view url) const {
        auto target = extractHttpHost(url);
        if (target.empty()) return std::nullopt;
        std::error_code ec;
        if (!fs::is_directory(dir_, ec)) return std::nullopt;
        std::string bestHost;
        fs::path bestPath;
        for (const auto& entry : fs::directory_iterator(dir_, ec)) {
            auto path = entry.path();
            if (path.extension() != ".txt" || !fs::is_regular_file(entry.symlink_status(ec))) continue;
            auto stem = cookie_detail::utf8(path.stem());
            auto host = normalizeCookieHost(stem);
            if (host.empty() || host != stem) continue;
            if (cookieHostCovers(host, target) && host.size() > bestHost.size()) {
                bestHost = std::move(host);
                bestPath = std::move(path);
            }
        }
        if (bestPath.empty()) return std::nullopt;
        return bestPath;
    }

    CookieSite importFile(std::string_view siteRaw, const fs::path& source) {
        std::string filter;
        if (!cookie_detail::trim(siteRaw).empty()) {
            filter = normalizeCookieHost(siteRaw);
            if (filter.empty()) throw std::invalid_argument("Invalid site domain");
        }
        auto status = fs::symlink_status(source);
        if (!source.is_absolute() || !fs::is_regular_file(status))
            throw std::invalid_argument("Select a local Netscape cookies.txt file");
        if (fs::file_size(source) > cookie_detail::maxCookieFileBytes)
            throw std::invalid_argument("Cookie file is too large (max 8 MiB)");

        std::ifstream input(source, std::ios::binary);
        if (!input) throw std::runtime_error("Cannot read cookie file");

        const auto now = cookie_detail::nowSeconds();
        std::vector<std::string> matched;
        std::set<std::string> domains;

        for (std::string rawLine; std::getline(input, rawLine);) {
            if (!rawLine.empty() && rawLine.back() == '\r') rawLine.pop_back();
            std::string_view line = rawLine;
            if (line.empty()) continue;
            bool httpOnly = false;
            if (line.starts_with("#HttpOnly_")) {
                httpOnly = true;
                line.remove_prefix(10);
            } else if (line.starts_with('#')) {
                continue;
            }
            auto cols = cookie_detail::splitTabs(line);
            if (cols.size() < 7) continue;
            const auto rawDomain = cols[0];
            auto domain = normalizeCookieHost(rawDomain);
            if (domain.empty()) continue;
            if (!cookie_detail::validBool(cols[1]) || !cookie_detail::validBool(cols[3])) continue;
            if (cols[2].empty() || cols[5].empty()) continue;
            std::int64_t expiry = 0;
            if (!cookie_detail::parseExpiry(cols[4], expiry)) continue;
            if (expiry > 0 && expiry < now) continue;
            if (cols[6].find_first_of("\r\n") != std::string_view::npos) continue;
            if (!filter.empty()) {
                if (!cookieHostCovers(domain, filter) && !cookieHostCovers(filter, domain)) continue;
            } else {
                domains.insert(domain);
            }
            // Keep value untouched, preserve leading dot and #HttpOnly_ prefix for curl/aria2-next.
            std::string out = httpOnly ? "#HttpOnly_" : "";
            out += std::string(rawDomain);
            for (std::size_t i = 1; i < 7; ++i) {
                out.push_back('\t');
                out += std::string(cols[i]);
            }
            matched.push_back(std::move(out));
        }

        if (matched.empty())
            throw std::invalid_argument(filter.empty()
                ? "No valid, unexpired Netscape cookies found"
                : "No valid cookies matched the specified domain");
        if (filter.empty()) {
            if (domains.size() > 1)
                throw std::invalid_argument("Cookie file contains multiple domains; specify a site domain first");
            filter = *domains.begin();
        }
        writeSiteFile(filter, matched);
        return {filter, matched.size()};
    }

    void remove(std::string_view siteRaw) {
        auto host = normalizeCookieHost(siteRaw);
        if (host.empty()) throw std::invalid_argument("Invalid site domain");
        std::error_code ec;
        auto target = fileFor(host);
        if (fs::exists(fs::symlink_status(target, ec))) fs::remove(target, ec);
        if (ec) throw std::runtime_error("Cannot remove cookie file");
    }
};
}
