module;
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <appmodel.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <huxerui/system.h>
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")
#include <cstdlib>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#else
#include <cerrno>
#include <cstdio>
#include <spawn.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <objc/message.h>
#include <objc/runtime.h>
#elif defined(__linux__)
#include <cstddef>
#include <cstdlib>
// GTK is linked by HUI. Keep GTK headers and their macros out of the C++ module.
extern "C" {
    struct _GdkDisplay* gdk_display_get_default();
    const char* g_type_name_from_instance(struct _GTypeInstance*);
    char* g_filename_to_uri(const char*, const char*, struct _GError**);
    void g_free(void*);
    struct _GtkIconTheme* gtk_icon_theme_get_for_display(struct _GdkDisplay*);
    void gtk_icon_theme_add_search_path(struct _GtkIconTheme*, const char*);
    void gtk_window_set_default_icon_name(const char*);
    struct _GDBusConnection;
    struct _GVariant;
    struct _GError;
    struct _GCancellable;
    struct _GVariantType;
    _GDBusConnection* g_bus_get_sync(int, _GCancellable*, _GError**);
    _GVariant* g_variant_new(const char*, ...);
    _GVariant* g_dbus_connection_call_sync(_GDBusConnection*, const char*, const char*, const char*,
        const char*, _GVariant*, const _GVariantType*, int, int, _GCancellable*, _GError**);
    void g_variant_unref(_GVariant*);
    void g_object_unref(void*);
    int g_utf8_validate(const char*, std::ptrdiff_t, const char**);
}
#endif
#endif

export module rivulo.desktop;
import std;
import nlohmann.json;

namespace rivulo::desktop {
namespace fs = std::filesystem;

// Query GTK on the app thread. Wayland sessions can also export DISPLAY for
// XWayland, so an environment variable alone cannot authorize a native retry.
export bool allowOpenFallback() {
#ifdef __linux__
    auto* display = gdk_display_get_default();
    if (!display) return false;
    const auto* name = g_type_name_from_instance(reinterpret_cast<_GTypeInstance*>(display));
    const auto* session = std::getenv("XDG_SESSION_TYPE");
    const auto* portal = std::getenv("GTK_USE_PORTAL");
    return name && std::string_view(name) == "GdkX11Display" &&
           (!session || std::string_view(session) != "wayland") &&
           (!portal || std::string_view(portal) != "1") &&
           !std::getenv("FLATPAK_ID") && !std::getenv("SNAP");
#else
    return true;
#endif
}

#ifdef __linux__
// Run after GTK initialization and before HUI creates the first window. Portable
// bundles also carry the icon beside the executable, outside the system theme.
export void installWindowIcon(const fs::path& program) {
    if (auto display = gdk_display_get_default()) {
        auto theme = gtk_icon_theme_get_for_display(display);
        gtk_icon_theme_add_search_path(theme, (program.parent_path() / "icons").c_str());
    }
    gtk_window_set_default_icon_name("rivulo");
}

// HuxerUI has no Linux notification transport. Use the desktop session bus
// already linked by GTK, with plain text in the summary and no markup body.
export bool showNotification(const std::string& message) {
    if (!g_utf8_validate(message.c_str(), -1, nullptr)) return false;
    constexpr int sessionBus = 2;
    auto* bus = g_bus_get_sync(sessionBus, nullptr, nullptr);
    if (!bus) return false;
    auto* args = g_variant_new("(susssasa{sv}i)", "Rivulo", 0U, "rivulo", message.c_str(), "",
                               nullptr, nullptr, -1);
    auto* reply = g_dbus_connection_call_sync(bus, "org.freedesktop.Notifications",
        "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify", args,
        nullptr, 0, 3000, nullptr, nullptr);
    g_object_unref(bus);
    if (!reply) return false;
    g_variant_unref(reply);
    return true;
}
#endif

export void menuTheme(bool dark, [[maybe_unused]] bool follow) {
#ifdef _WIN32
    // The tray uses TrackPopupMenuEx. Limit the optional theme override to this process.
    using Version = LONG(WINAPI*)(OSVERSIONINFOW*);
    using AppMode = int(WINAPI*)(int);
    using Flush = void(WINAPI*)();
    static auto version = reinterpret_cast<Version>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW os{sizeof(os)};
    if (!version || version(&os) != 0 || os.dwBuildNumber < 18362) return;
    static auto theme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!theme) return;
    auto mode = reinterpret_cast<AppMode>(GetProcAddress(theme, MAKEINTRESOURCEA(135)));
    auto flush = reinterpret_cast<Flush>(GetProcAddress(theme, MAKEINTRESOURCEA(136)));
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (!mode || !SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)) return;
    mode((contrast.dwFlags & HCF_HIGHCONTRASTON) ? 0 : follow ? 1 : dark ? 2 : 3);
    if (flush) flush();
#elif defined(__APPLE__)
    // Ask AppKit to draw native menus with the same appearance as the window.
    auto get = reinterpret_cast<id(*)(Class, SEL)>(objc_msgSend);
    auto string = reinterpret_cast<id(*)(Class, SEL, const char*)>(objc_msgSend);
    auto lookup = reinterpret_cast<id(*)(Class, SEL, id)>(objc_msgSend);
    auto set = reinterpret_cast<void(*)(id, SEL, id)>(objc_msgSend);
    id app = get(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
    if (follow) {
        set(app, sel_registerName("setAppearance:"), nullptr);
        return;
    }
    id name = string(objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"),
                     dark ? "NSAppearanceNameDarkAqua" : "NSAppearanceNameAqua");
    id appearance = lookup(objc_getClass("NSAppearance"), sel_registerName("appearanceNamed:"), name);
    if (appearance) set(app, sel_registerName("setAppearance:"), appearance);
#else
    (void)dark; // The StatusNotifier host renders DBusMenu on Linux.
#endif
}

export enum class Browser { chrome, edge, chromium, firefox };
export enum class Result { idle, preparing, missing, error, ready };
export struct Installation {
    Result result = Result::idle;
    fs::path selection, binary;
    bool operator==(const Installation&) const = default;
};

export Browser preferredBrowser() {
#ifdef _WIN32
    wchar_t id[256]{};
    DWORD size = sizeof(id);
    if (RegGetValueW(HKEY_CURRENT_USER,
            LR"(Software\Microsoft\Windows\Shell\Associations\UrlAssociations\https\UserChoice)",
            L"ProgId", RRF_RT_REG_SZ, nullptr, id, &size) == ERROR_SUCCESS) {
        std::wstring_view value(id);
        if (value.starts_with(L"MSEdgeHTM")) return Browser::edge;
        if (value.starts_with(L"FirefoxURL")) return Browser::firefox;
        if (value.starts_with(L"Chromium")) return Browser::chromium;
    }
#endif
    return Browser::chrome;
}

constexpr auto host = "io.github.farnaherry.rivulo";
// Only add verified dashboard IDs. A draft ID can be authorized for review
// without advertising a public install link before approval.
constexpr std::string_view chromeId = "ekiigopgflgldpmhahaekgaikohpkmop";
constexpr std::string_view edgeId{"jodppeimahjgpgcchmcaapiocmjkhhje"}, firefoxSlug{"rivulo"};
constexpr bool storesLive[] = {true, false, true, true};  // Chrome, Edge, Chromium, Firefox
export std::string storePage(Browser browser) {
    if (!storesLive[static_cast<std::size_t>(browser)]) return {};
    if (browser == Browser::firefox && !firefoxSlug.empty())
        return "https://addons.mozilla.org/firefox/addon/" + std::string(firefoxSlug) + "/";
    if (browser == Browser::edge && !edgeId.empty())
        return "https://microsoftedge.microsoft.com/addons/detail/" + std::string(edgeId);
    if ((browser == Browser::chrome || browser == Browser::chromium) && !chromeId.empty())
        return "https://chromewebstore.google.com/detail/" + std::string(chromeId);
    return {};
}

constexpr auto origin = "chrome-extension://dllnolbmaaleimcjeamjhaepbbbbiemd/";
constexpr auto firefoxId = "rivulo@farnaherry.github.io";

// The browser enforces its native host manifest. Also check the exact caller
// here, including any extra IDs explicitly registered by register_host.py.
export bool packagedMsix() {
#ifdef _WIN32
    UINT32 length = 0;
    LONG status = GetCurrentPackageFullName(&length, nullptr);
    return status == ERROR_INSUFFICIENT_BUFFER || status == ERROR_SUCCESS;
#else
    return false;
#endif
}

#ifdef _WIN32
export void registerNotifications(bool installed) {
    // Smoke tests must not write the user's Start menu or COM registration.
    if (packagedMsix() || std::getenv("RIVULO_UI_SMOKE") || std::getenv("RIVULO_STATE_DIR")) return;
    try {
#ifdef NDEBUG
        if (installed)
            huxerui::windows::RegisterLocalNotifications(host, "Rivulo", "{B955B3B0-3D06-4153-83AA-D4B44ABE1D65}");
        else
            huxerui::windows::RegisterLocalNotifications("io.github.farnaherry.rivulo.portable", "Rivulo",
                                                         "{9E294925-7EDF-4D90-9315-9BEF229CF9BB}");
#else
        (void)installed;
        huxerui::windows::RegisterLocalNotifications("io.github.farnaherry.rivulo.development", "Rivulo",
                                                     "{A388244B-CBAC-4A34-8C99-73990A8467E6}");
#endif
    } catch (const std::exception&) {
        // An unavailable notification identity must not prevent downloads.
    }
}
#endif

export bool allowedOrigin(std::string_view caller, const fs::path& root, const fs::path& program) {
    constexpr std::string_view prefix = "chrome-extension://";
    if (!caller.starts_with(prefix) || caller.size() != prefix.size() + 33 || caller.back() != '/') return false;
    const auto id = caller.substr(prefix.size(), 32);
    if (id.find_first_not_of("abcdefghijklmnop") != std::string_view::npos) return false;
    if (caller == origin || id == chromeId || id == edgeId) return true;
    auto registered = [&](const fs::path& dir) {
        std::ifstream file(dir / "NativeMessagingHosts" / (std::string(host) + ".json"));
        if (!file) return false;
        auto doc = nlohmann::json::parse(file, nullptr, false);
        if (!doc.is_object() || doc["name"] != host || doc["type"] != "stdio" ||
            !doc["path"].is_string() || !doc["allowed_origins"].is_array()) return false;
        auto path = doc["path"].get<std::string>();
        std::error_code ec;
        if (!fs::equivalent(fs::path(std::u8string(path.begin(), path.end())), program, ec)) return false;
        for (const auto& entry : doc["allowed_origins"])
            if (entry == std::string(caller)) return true;
        return false;
    };
#ifdef _WIN32
    return registered(root);
#else
    (void)root;
    auto home = std::getenv("HOME");
    if (!home || !*home) return false;
#ifdef __APPLE__
    auto base = fs::path(home) / "Library/Application Support";
    return registered(base / "Google/Chrome") || registered(base / "Microsoft Edge") || registered(base / "Chromium");
#else
    auto config = std::getenv("XDG_CONFIG_HOME");
    auto base = config && *config ? fs::path(config) : fs::path(home) / ".config";
    return registered(base / "google-chrome") || registered(base / "microsoft-edge") || registered(base / "chromium");
#endif
#endif
}

export bool allowedFirefox(const fs::path& manifest, std::string_view id) {
    return id == firefoxId && manifest.is_absolute() && manifest.filename() == std::string(host) + ".json";
}

#ifdef _WIN32
fs::path browserPath(Browser browser) {
    auto suffix = browser == Browser::firefox ? LR"(Mozilla Firefox\firefox.exe)" :
                  browser == Browser::edge ? LR"(Microsoft\Edge\Application\msedge.exe)" :
                  browser == Browser::chrome ? LR"(Google\Chrome\Application\chrome.exe)" :
                                              LR"(Chromium\Application\chrome.exe)";
    for (auto var : {L"LOCALAPPDATA", L"ProgramFiles", L"ProgramFiles(x86)"}) {
        wchar_t* raw = nullptr;
        std::size_t length = 0;
        if (_wdupenv_s(&raw, &length, var)) continue;
        std::unique_ptr<wchar_t, decltype(&std::free)> dir(raw, std::free);
        if (length > 1 && fs::is_regular_file(fs::path(raw) / suffix)) return fs::path(raw) / suffix;
    }
    return {};
}

bool open(const fs::path& file, const wchar_t* args = nullptr) {
    return reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open", file.c_str(), args,
                                                        nullptr, SW_SHOWNORMAL)) > 32;
}
#else
bool start(std::vector<std::string> args, bool wait = false, [[maybe_unused]] bool cleanEnv = false) {
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid;
#ifdef __APPLE__
    auto env = *_NSGetEnviron();
#else
    std::vector<std::string> filtered;
    std::vector<char*> customEnv;
    auto env = environ;
    if (cleanEnv && environ) {
        static constexpr std::array blocked{
            "LD_LIBRARY_PATH=", "LD_PRELOAD=", "QT_PLUGIN_PATH=",
            "QT_QPA_PLATFORM_PLUGIN_PATH=", "QML2_IMPORT_PATH=", "GIO_MODULE_DIR=", "GTK_PATH="};
        for (char** entry = environ; *entry; ++entry) {
            std::string_view item(*entry);
            if (std::ranges::any_of(blocked, [&](const char* prefix) { return item.starts_with(prefix); }))
                continue;
            filtered.emplace_back(item);
        }
        for (auto& item : filtered) customEnv.push_back(item.data());
        customEnv.push_back(nullptr);
        env = customEnv.data();
    }
#endif
    if (posix_spawnp(&pid, argv[0], nullptr, nullptr, argv.data(), env)) return false;
    if (wait) {
        int status;
        while (waitpid(pid, &status, 0) == -1) if (errno != EINTR) return false;
        return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    std::thread([pid] {
        while (waitpid(pid, nullptr, 0) == -1 && errno == EINTR) {}
    }).detach();
    return true;
}
#endif

// Native messaging owns stdin/stdout and the browser can terminate its host
// process group after a reply. The desktop must outlive that connection.
export bool launch(const fs::path& program, bool capture) {
#ifdef _WIN32
    STARTUPINFOW si{sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION pi{};
    auto command = L"\"" + program.wstring() + (capture ? L"\" rivulo://capture" : L"\" --browser-open");
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_BREAKAWAY_FROM_JOB | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi))
        return false;
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    posix_spawn_file_actions_t io;
    posix_spawnattr_t attr;
    if (posix_spawn_file_actions_init(&io)) return false;
    if (posix_spawnattr_init(&attr)) {
        posix_spawn_file_actions_destroy(&io);
        return false;
    }
    auto file = program.string();
#ifdef __APPLE__
    std::string mode = capture ? "--browser-capture" : "--browser-open";
#else
    std::string mode = capture ? "rivulo://capture" : "--browser-open";
#endif
    char* args[]{file.data(), mode.data(), nullptr};
#ifdef __APPLE__
    auto env = *_NSGetEnviron();
#else
    auto env = environ;
#endif
    pid_t pid;
    bool ok = !posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP) &&
              !posix_spawnattr_setpgroup(&attr, 0) &&
              !posix_spawn_file_actions_addopen(&io, 0, "/dev/null", O_RDONLY, 0) &&
              !posix_spawn_file_actions_addopen(&io, 1, "/dev/null", O_WRONLY, 0) &&
              !posix_spawn_file_actions_adddup2(&io, 1, 2) &&
              !posix_spawn(&pid, file.c_str(), &io, &attr, args, env);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&io);
    return ok;
#endif
}

export struct OpenTarget {
    fs::path path;
    bool select = false;
};

// Inspect on a worker before passing a local path to the system file manager.
export std::optional<OpenTarget> inspectPath(const fs::path& path, bool reveal, bool known) {
    if (!path.is_absolute() || path.native().contains(fs::path::value_type{})) return {};
    std::error_code ec;
    const auto type = known ? fs::symlink_status(path, ec) : fs::file_status{};
    const bool exists = fs::is_regular_file(type) || fs::is_directory(type);
    if (!reveal) {
        if (!exists) return {};
        return OpenTarget{path};
    }
    const auto parent = path.parent_path();
    if (!fs::is_directory(parent, ec)) return {};
    return exists ? OpenTarget{path, true} : OpenTarget{parent};
}

export bool openFallback(const OpenTarget& request) {
    const auto& path = request.path;
    const auto target = request.select ? path.parent_path() : path;
#ifdef _WIN32
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool shown = false;
    if (request.select) {
        PIDLIST_ABSOLUTE item = nullptr;
        if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr))) {
            shown = SUCCEEDED(SHOpenFolderAndSelectItems(item, 0, nullptr, 0));
            CoTaskMemFree(item);
        }
    }
    if (!shown) shown = open(target);
    if (SUCCEEDED(com)) CoUninitialize();
    return shown;
#elif defined(__APPLE__)
    if (request.select) return start({"/usr/bin/open", "-R", path.string()});
    return start({"/usr/bin/open", target.string()});
#else
    std::unique_ptr<char, decltype(&g_free)> uri(g_filename_to_uri(target.c_str(), nullptr, nullptr), g_free);
    return uri && start({"xdg-open", uri.get()}, false, true);
#endif
}

#ifdef __APPLE__
struct MacHandlers {
    static id get(id obj, SEL sel) { return reinterpret_cast<id(*)(id, SEL)>(objc_msgSend)(obj, sel); }
    static id make(id obj, SEL sel, id arg) { return reinterpret_cast<id(*)(id, SEL, id)>(objc_msgSend)(obj, sel, arg); }
    static id string(const char* text) {
        return reinterpret_cast<id(*)(Class, SEL, const char*)>(objc_msgSend)(
            objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), text);
    }
    id pool = get(reinterpret_cast<id>(objc_getClass("NSAutoreleasePool")), sel_registerName("new"));
    id workspace = get(reinterpret_cast<id>(objc_getClass("NSWorkspace")), sel_registerName("sharedWorkspace"));
    id torrent = make(reinterpret_cast<id>(objc_getClass("UTType")),
                      sel_registerName("typeWithFilenameExtension:"), string("torrent"));
    ~MacHandlers() { reinterpret_cast<void(*)(id, SEL)>(objc_msgSend)(pool, sel_registerName("drain")); }
};
#endif

export enum class Association { checking, linked, unlinked, unknown };
export using Associations = std::array<Association, 3>;

// Query the effective handler, never infer a default from the presence of our registration.
export Associations associations([[maybe_unused]] const fs::path& program) {
    Associations result;
    result.fill(Association::unknown);
#ifdef _WIN32
    constexpr std::array names{L".torrent", L"magnet", L"ed2k"};
    std::wstring path(32768, L'\0');
    for (std::size_t i = 0; i < names.size(); ++i) {
        DWORD length = static_cast<DWORD>(path.size());
        auto hr = AssocQueryStringW(i == 0 ? ASSOCF_NONE : ASSOCF_IS_PROTOCOL, ASSOCSTR_EXECUTABLE,
                                    names[i], L"open", path.data(), &length);
        if (hr == S_OK && length > 1) {
            std::error_code ec;
            result[i] = fs::equivalent(program, path.c_str(), ec) ? Association::linked : Association::unlinked;
        } else if (hr == HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
                   hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            result[i] = Association::unlinked;
        }
    }
#elif defined(__APPLE__)
    MacHandlers mac;
    auto bundle = program.parent_path().parent_path().parent_path();
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto method = sel_registerName(i == 0 ? "URLForApplicationToOpenContentType:" : "URLForApplicationToOpenURL:");
        if (!class_respondsToSelector(object_getClass(mac.workspace), method)) continue;
        auto target = i == 0 ? mac.torrent :
            MacHandlers::make(reinterpret_cast<id>(objc_getClass("NSURL")), sel_registerName("URLWithString:"),
                 MacHandlers::string(i == 1 ? "magnet:?xt=urn:btih:" : "ed2k://file/"));
        if (!target) continue;
        auto url = MacHandlers::make(mac.workspace, method, target);
        auto path = reinterpret_cast<const char*(*)(id, SEL)>(objc_msgSend)(url, sel_registerName("fileSystemRepresentation"));
        std::error_code ec;
        result[i] = path && fs::equivalent(bundle, path, ec) ? Association::linked : Association::unlinked;
    }
#else
    constexpr std::array commands{"xdg-mime query default application/x-bittorrent",
        "xdg-mime query default x-scheme-handler/magnet", "xdg-mime query default x-scheme-handler/ed2k"};
    for (std::size_t i = 0; i < commands.size(); ++i) {
        auto pipe = popen(commands[i], "r");
        if (!pipe) continue;
        char line[1024]{};
        std::string id;
        while (std::fgets(line, sizeof(line), pipe)) if (id.empty()) id = line;
        bool failed = std::ferror(pipe);
        if (pclose(pipe) != 0 || failed) continue;
        id = id.substr(0, id.find_first_of("\r\n"));
        result[i] = (id == "rivulo.desktop" || id == "rivulo-portable.desktop")
            ? Association::linked : Association::unlinked;
    }
#endif
    return result;
}

// Register only when the user asks. Windows owns the actual default choice.
#ifdef _WIN32
export constexpr bool systemPicker = true;
export bool associate(const fs::path& program, std::size_t) {
    auto put = [](const std::wstring& key, const wchar_t* name, const std::wstring& data) {
        return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, data.c_str(),
            static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    const std::wstring caps = L"Software\\Rivulo\\Capabilities";
    const auto icon = L"\"" + program.wstring() + L"\",0";
    const auto command = L"\"" + program.wstring() + L"\" --open \"%1\"";
    auto handler = [&](const wchar_t* name, const wchar_t* progId, bool protocol) {
        const auto key = std::wstring(L"Software\\Classes\\") + progId;
        return put(key, nullptr, std::wstring(L"Rivulo ") + name) &&
            (!protocol || put(key, L"URL Protocol", L"")) &&
            put(key + L"\\DefaultIcon", nullptr, icon) &&
            put(key + L"\\shell\\open\\command", nullptr, command) &&
            put(caps + (protocol ? L"\\URLAssociations" : L"\\FileAssociations"), name, progId);
    };
    if (!put(caps, L"ApplicationName", L"Rivulo") ||
        !put(caps, L"ApplicationIcon", icon) ||
        !put(caps, L"ApplicationDescription", L"Rivulo · BitTorrent, magnet, ED2K") ||
        !handler(L".torrent", L"Rivulo.Torrent", false) ||
        !handler(L"magnet", L"Rivulo.Magnet", true) ||
        !handler(L"ed2k", L"Rivulo.ED2K", true) ||
        !put(L"Software\\Classes\\.torrent\\OpenWithProgids", L"Rivulo.Torrent", L"") ||
        !put(L"Software\\RegisteredApplications", L"Rivulo", caps)) return false;
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return open(L"ms-settings:defaultapps?registeredAppUser=Rivulo") || open(L"ms-settings:defaultapps");
}
#else
export constexpr bool systemPicker = false;
export bool associate(const fs::path& program, std::size_t index) try {
    if (index >= 3) return false;
#ifdef __APPLE__
    const auto bundle = program.parent_path().parent_path().parent_path();
    if (bundle.extension() != ".app") return false;
    MacHandlers mac;
    auto url = MacHandlers::make(reinterpret_cast<id>(objc_getClass("NSURL")), sel_registerName("fileURLWithPath:"), MacHandlers::string(bundle.c_str()));
    auto target = index == 0 ? mac.torrent : MacHandlers::string(index == 1 ? "magnet" : "ed2k");
    auto method = sel_registerName(index == 0 ? "setDefaultApplicationAtURL:toOpenContentType:completionHandler:"
                                             : "setDefaultApplicationAtURL:toOpenURLsWithScheme:completionHandler:");
    bool available = url && target && class_respondsToSelector(object_getClass(mac.workspace), method);
    if (available) reinterpret_cast<void(*)(id, SEL, id, id, id)>(objc_msgSend)(mac.workspace, method, url, target, nullptr);
    return available;
#else
    constexpr std::array types{"application/x-bittorrent", "x-scheme-handler/magnet", "x-scheme-handler/ed2k"};
    std::string entry = "rivulo.desktop";
    if (program != "/opt/rivulo/rivulo") {
        // Portable builds need a launcher pointing outside the temporary AppImage mount.
        const char* image = std::getenv("APPIMAGE");
        auto executable = image && *image ? fs::path(image) : program;
        const char* home = std::getenv("HOME");
        const char* data = std::getenv("XDG_DATA_HOME");
        if ((!data || !*data) && (!home || !*home)) return false;
        auto base = data && *data ? fs::path(data) : fs::path(home) / ".local/share";
        if (!base.is_absolute() || !executable.is_absolute() || !fs::is_regular_file(executable) ||
            executable.string().find_first_of("\r\n\"\\$") != std::string::npos ||
            executable.string().contains(char(96))) return false;
        auto dir = base / "applications";
        fs::create_directories(dir);
        const auto icon = program.parent_path() / "icons/hicolor/128x128/apps/rivulo.png";
        if (fs::is_regular_file(icon)) {
            auto local = base / "icons/hicolor/128x128/apps/rivulo-portable.png";
            fs::create_directories(local.parent_path());
            fs::copy_file(icon, local, fs::copy_options::overwrite_existing);
        }
        entry = "rivulo-portable.desktop";
        auto temp = dir / (entry + "." + std::to_string(getpid()));
        std::ofstream out(temp);
        out << "[Desktop Entry]\nType=Application\nName=Rivulo\nNoDisplay=true\nStartupWMClass=rivulo\n"
               "Icon=rivulo-portable\nExec=\"";
        for (char c : executable.string()) { if (c == '%') out << '%'; out << c; }
        out << "\" %u\nMimeType=";
        for (auto type : types) out << type << ';';
        out << '\n';
        out.close();
        if (!out) return false;
        fs::rename(temp, dir / entry);
    }
    return start({"xdg-mime", "default", entry, types[index]}, true);
#endif
} catch (const std::exception&) { return false; }
#endif

export constexpr std::array projects{"FarnaHerry/rivulo", "AnInsomniacy/aria2-next",
                                     "mcpp-community/mcpp", "HuxerUI/HuxerUI"};

export bool openProjectUrl(const std::string& url) {
#ifdef _WIN32
    return open(url);
#elif defined(__APPLE__)
    return start({"/usr/bin/open", url});
#else
    return start({"xdg-open", url}, false, true);
#endif
}

// Called only from an explicit browser selection. Keep unpacked files at a stable
// path across versioned installs and ephemeral AppImage mounts.
export Installation install(Browser browser, fs::path program, fs::path source, fs::path root, bool store) try {
    if (store && storePage(browser).empty()) return {Result::error};
    auto i = static_cast<std::size_t>(browser);
    bool firefox = browser == Browser::firefox;
    root = fs::absolute(root);
#ifdef _WIN32
    auto binary = browserPath(browser);
    if (binary.empty()) return {Result::missing};
    auto dest = root;
#else
    auto home = std::getenv("HOME");
    if (!home || !*home) return {Result::error};
#ifdef __APPLE__
    auto product = std::array{"Google/Chrome", "Microsoft Edge", "Chromium", "Mozilla"}.at(i);
    auto name = std::array{"Google Chrome.app", "Microsoft Edge.app", "Chromium.app", "Firefox.app"}.at(i);
    auto binary = fs::path("/Applications") / name;
    if (!fs::is_directory(binary)) binary = fs::path(home) / "Applications" / name;
    if (!fs::is_directory(binary)) return {Result::missing};
    auto dest = fs::path(home) / "Library/Application Support" / product;
    if (source.parent_path().filename() == "MacOS") source = source.parent_path().parent_path() / "Resources/extension";
#else
    auto product = std::array{"google-chrome", "microsoft-edge", "chromium", "firefox"}.at(i);
    auto config = std::getenv("XDG_CONFIG_HOME");
    auto dest = (config && *config ? fs::path(config) : fs::path(home) / ".config") / product;
    if (firefox) dest = fs::path(home) / ".mozilla";
    auto binary = fs::path("/usr/bin") / product;
    if (!fs::exists(binary)) binary = std::array{"/usr/bin/google-chrome-stable", "/usr/bin/microsoft-edge-stable",
                                                  "/usr/bin/chromium-browser", "/usr/local/bin/firefox"}.at(i);
    if (access(binary.c_str(), X_OK) != 0) return {Result::missing};
    if (auto image = std::getenv("APPIMAGE"); image && *image && fs::is_regular_file(image)) program = image;
#endif
#endif
    fs::path selection;
    if (!store) {
        auto folder = root / (firefox ? "extension-firefox" : "extension");
        for (auto file : {"manifest.json", "background.js", "download-url.js", "links.js", "popup.html", "popup.css", "popup.js",
                          "icon16.png", "icon32.png", "icon48.png", "icon128.png",
                          "_locales/en/messages.json", "_locales/zh_CN/messages.json"}) {
            fs::create_directories((folder / file).parent_path());
            auto from = firefox && std::string_view(file) == "manifest.json" ? "manifest.firefox.json" : file;
            fs::copy_file(source / from, folder / file, fs::copy_options::overwrite_existing);
        }
        selection = firefox ? folder / "manifest.json" : folder;
    }
#ifdef _WIN32
    if (packagedMsix()) {
        wchar_t* raw = nullptr;
        std::size_t length = 0;
        if (_wdupenv_s(&raw, &length, L"LOCALAPPDATA") || !raw || !length)
            return {Result::error};
        std::unique_ptr<wchar_t, decltype(&std::free)> local(raw, std::free);
        program = fs::path(raw) / "Microsoft" / "WindowsApps" / "rivulo.exe";
    }
#endif
    auto path = fs::absolute(program).u8string();
    nlohmann::json doc = nlohmann::json::object();
    doc["name"] = host;
    doc["description"] = "Rivulo link inbox";
    doc["type"] = "stdio";
    doc["path"] = std::string(path.begin(), path.end());
    if (firefox) doc["allowed_extensions"] = nlohmann::json::array({firefoxId});
    else {
        auto allowed = nlohmann::json::array({origin});
        for (auto id : {chromeId, edgeId}) {
            if (id.empty()) continue;
            if (id.size() != 32 || id.find_first_not_of("abcdefghijklmnop") != std::string::npos)
                return {Result::error};
            allowed.push_back("chrome-extension://" + std::string(id) + "/");
        }
        doc["allowed_origins"] = std::move(allowed);
    }
#ifdef _WIN32
    dest /= firefox ? "FirefoxNativeMessagingHosts" : "NativeMessagingHosts";
#elif defined(__APPLE__)
    dest /= "NativeMessagingHosts";
#else
    dest /= firefox ? "native-messaging-hosts" : "NativeMessagingHosts";
#endif
    fs::create_directories(dest);
    auto file = dest / (std::string(host) + ".json");
    std::ofstream out(file, std::ios::binary);
    out << doc.dump(2);
    out.close();
    if (!out) return {Result::error};
#ifdef _WIN32
    auto product = std::array{LR"(Google\Chrome)", LR"(Microsoft\Edge)", L"Chromium", L"Mozilla"}.at(i);
    auto key = std::wstring(L"Software\\") + product + L"\\NativeMessagingHosts\\" + fs::path(host).wstring();
    if (RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), nullptr, REG_SZ, file.c_str(),
                        static_cast<DWORD>((file.native().size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
        return {Result::error};
#endif
    return {Result::ready, std::move(selection), binary};
} catch (const std::exception&) {
    return {Result::error};
}

export bool openExtensions(Browser browser, const fs::path& binary, bool store) {
    std::string url = store ? storePage(browser) : browser == Browser::firefox ? "about:debugging#/runtime/this-firefox" :
               browser == Browser::edge ? "edge://extensions/" : "chrome://extensions/";
    if (url.empty()) return false;
#ifdef _WIN32
    return open(binary, fs::path(url).c_str());
#elif defined(__APPLE__)
    return start({"/usr/bin/open", "-a", binary.string(), url});
#else
    return start({binary.string(), url});
#endif
}
}
