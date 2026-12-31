#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdlib>
#pragma comment(lib, "advapi32.lib")

import std;
import nlohmann.json;
import rivulo.desktop;

namespace fs = std::filesystem;
using namespace rivulo::desktop;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Sandbox {
    fs::path local = fs::temp_directory_path() / ("rivulo-hosts-" + std::to_string(GetCurrentProcessId()));
    HKEY hive{};

    Sandbox() {
        check(!packagedMsix() && fs::create_directory(local), "Expected isolated unpackaged test");
        check(RegLoadAppKeyW((local / "test.dat").c_str(), &hive, KEY_ALL_ACCESS, REG_PROCESS_APPKEY, 0)
              == ERROR_SUCCESS, "Cannot create private registry");
        check(RegOverridePredefKey(HKEY_CURRENT_USER, hive) == ERROR_SUCCESS, "Cannot isolate HKCU");
        check(_wputenv_s(L"LOCALAPPDATA", local.c_str()) == 0, "Cannot isolate LocalAppData");
    }
    ~Sandbox() {
        RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
        RegCloseKey(hive);
        std::error_code ec;
        fs::remove_all(local, ec);
    }
};

int main() {
    Sandbox sandbox;
    auto root = sandbox.local / "Rivulo";
    auto alias = sandbox.local / "Microsoft/WindowsApps/rivulo.exe";
    auto chrome = root / "NativeMessagingHosts/io.github.farnaherry.rivulo.json";
    auto firefox = root / "FirefoxNativeMessagingHosts/io.github.farnaherry.rivulo.json";
    auto key = [](std::size_t i) {
        constexpr std::array products{LR"(Google\Chrome)", LR"(Microsoft\Edge)", L"Chromium", L"Mozilla"};
        return std::wstring(L"Software\\") + products.at(i) + LR"(\NativeMessagingHosts\io.github.farnaherry.rivulo)";
    };
    auto read = [&](std::size_t i, const wchar_t* name = nullptr) {
        wchar_t value[2048]{};
        DWORD bytes = sizeof(value);
        auto rc = RegGetValueW(sandbox.hive, key(i).c_str(), name, RRF_RT_REG_SZ, nullptr, value, &bytes);
        check(rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND, "Read registration");
        return fs::path(value);
    };
    auto write = [&](std::size_t i, const wchar_t* name, const fs::path& value) {
        check(RegSetKeyValueW(sandbox.hive, key(i).c_str(), name, REG_SZ, value.c_str(),
              static_cast<DWORD>((value.native().size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS, "Seed registry");
    };
    constexpr std::array binaries{"Google/Chrome/Application/chrome.exe", "Microsoft/Edge/Application/msedge.exe",
                                  "Chromium/Application/chrome.exe", "Mozilla Firefox/firefox.exe"};
    auto createKey = [&](const std::wstring& name) {
        HKEY handle{};
        check(RegCreateKeyExW(sandbox.hive, name.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &handle, nullptr)
              == ERROR_SUCCESS, "Create placeholder");
        RegCloseKey(handle);
    };
    auto exists = [&](const std::wstring& name) {
        HKEY handle{};
        auto rc = RegOpenKeyExW(sandbox.hive, name.c_str(), 0, KEY_READ, &handle);
        if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) return false;
        check(rc == ERROR_SUCCESS, "Read host key");
        RegCloseKey(handle);
        return true;
    };
    // First MSIX activation creates the exclusions even for unused browsers.
    for (std::size_t i = 0; i < binaries.size(); ++i) createKey(key(i));
    fs::create_directories(chrome.parent_path());
    fs::create_directories(firefox.parent_path());
    check(disconnectMsix(), "Disconnect before browser selection");
    for (std::size_t i = 0; i < binaries.size(); ++i) check(!exists(key(i)), "Unused host key remains");
    check(!fs::exists(chrome.parent_path()) && !fs::exists(firefox.parent_path()), "Unused directories remain");
    alias.make_preferred();
    for (std::size_t i = 0; i < binaries.size(); ++i) {
        auto binary = sandbox.local / binaries[i];
        fs::create_directories(binary.parent_path());
        std::ofstream(binary).close();
        auto result = install(static_cast<Browser>(i), alias, {}, root, true);
        check(result.result == Result::ready && result.binary == binary, "Host registration failed");
        check(result.selection.empty() && !fs::exists(root / "extension"), "Store install prepared offline files");
        auto file = i == 3 ? firefox : chrome;
        check(read(i) == file, "Wrong registry mapping");
        auto example = nlohmann::json::parse(std::ifstream(i == 3 ? "packaging/msix/firefox.json" :
                                                                  "packaging/msix/chromium.json"));
        auto path = alias.u8string();
        example["path"] = std::string(path.begin(), path.end());
        check(nlohmann::json::parse(std::ifstream(file)) == example, "Reviewer example differs from generated JSON");
    }
    auto offline = install(Browser::edge, alias, "vendor/rivulo-extension/extension", root, false);
    check(offline.result == Result::ready && offline.selection == root / "extension" && read(1) == chrome,
          "Edge offline install failed");
    check(disconnectMsix() && disconnectMsix(), "Cleanup must be repeatable");
    for (std::size_t i = 0; i < binaries.size(); ++i) check(!exists(key(i)), "Empty host key left behind");
    check(!fs::exists(chrome.parent_path()) && !fs::exists(firefox.parent_path()), "Host directories remain");
    check(fs::exists(root / "extension/manifest.json"), "Offline extension removed");

    auto state = sandbox.local / "Packages" / "farna.Rivulo_kghzxjve4eqxj" / "LocalState";
    auto packagedChrome = state / "NativeMessagingHosts/io.github.farnaherry.rivulo.json";
    auto packagedFirefox = state / "FirefoxNativeMessagingHosts/io.github.farnaherry.rivulo.json";
    for (std::size_t i = 0; i < binaries.size(); ++i) {
        auto result = install(static_cast<Browser>(i), alias, "vendor/rivulo-extension/extension", state, i != 1);
        check(result.result == Result::ready, "Prepare LocalState manifest");
    }
    check(pruneMissingMsixHosts() && read(0) == packagedChrome && read(3) == packagedFirefox,
          "Startup removed live registrations");
    check(disconnectBrowsers(alias, state, true) && exists(key(0)) && read(0).empty() &&
          exists(key(3)) && read(3).empty() && !fs::exists(packagedChrome) && !fs::exists(packagedFirefox),
          "Keep empty excluded leaves for same-session reconnect");
    write(0, nullptr, packagedChrome.make_preferred());
    check(pruneMissingMsixHosts(true) && exists(key(0)) && read(0).empty(), "Startup removed a required leaf");
    for (std::size_t i = 0; i < binaries.size(); ++i)
        check(install(static_cast<Browser>(i), alias, "vendor/rivulo-extension/extension", state, i != 1).result ==
              Result::ready, "Reconnect");
    fs::remove(packagedChrome);
    check(pruneMissingMsixHosts() && !exists(key(0)) && !exists(key(1)) && !exists(key(2)) &&
          read(3) == packagedFirefox && fs::exists(packagedFirefox), "Recovery crossed browser families");
    fs::remove(packagedFirefox);
    check(disconnectMsix() && !exists(key(3)), "Portable cleanup missed stale LocalState registration");
    write(0, nullptr, packagedChrome.make_preferred());
    write(1, nullptr, chrome.make_preferred());
    write(2, L"other", chrome);
    createKey(key(3) + L"\\other");
    check(pruneMissingMsixHosts() && !exists(key(0)) && read(1) == chrome && read(2, L"other") == chrome &&
          exists(key(3) + L"\\other"), "Startup changed unrelated state");
    check(RegDeleteKeyW(HKEY_CURRENT_USER, (key(3) + L"\\other").c_str()) == ERROR_SUCCESS, "Reset child key");
    check(RegDeleteKeyValueW(HKEY_CURRENT_USER, key(2).c_str(), L"other") == ERROR_SUCCESS, "Reset named value");
    check(disconnectMsix(), "Reset test hive");

    auto portable = sandbox.local / "portable.exe";
    check(install(Browser::chrome, portable, {}, root, true).result == Result::ready, "Re-register portable");
    check(!disconnectMsix() && read(0) == chrome && fs::exists(chrome), "Removed another install");
    auto keep = chrome.parent_path() / "keep.json";
    std::ofstream(keep) << "{}";
    write(1, nullptr, keep);
    write(0, L"keep", keep);
    createKey(key(2) + L"\\keep");
    check(disconnectBrowsers(portable, root), "Portable disconnect failed");
    check(read(0).empty() && read(0, L"keep") == keep && read(1) == keep && fs::exists(keep),
          "Unrelated files or registry values changed");
    write(3, nullptr, firefox.make_preferred());
    fs::create_directories(firefox.parent_path());
    std::ofstream(firefox) << "{";
    check(!disconnectMsix() && read(3) == firefox && fs::exists(firefox), "Removed unverified manifest");
    fs::remove(firefox);
    check(disconnectMsix() && read(3).empty(), "Stale registration remains after missing JSON");
    check(exists(key(2) + L"\\keep") && read(0, L"keep") == keep, "Removed a nonempty placeholder");
}
#else
int main() {}
#endif
