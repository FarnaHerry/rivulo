export module rivulo.updates;

import std;
import huxerui;
import DesktopUpdater;

namespace rivulo::updates {
namespace du = huxerui::desktopupdater;
using huxerui::Task;

#define RIVULO_STRING_IMPL(x) #x
#define RIVULO_STRING(x) RIVULO_STRING_IMPL(x)
export constexpr auto version = RIVULO_STRING(RIVULO_VERSION);
constexpr auto publicKey = RIVULO_STRING(RIVULO_UPDATE_KEY);
#undef RIVULO_STRING
#undef RIVULO_STRING_IMPL

export void install(huxerui::ApplicationContext& context, const std::filesystem::path& root) {
    du::UpdaterConfig config{
        .current_version = du::SemVer::Parse(version).value(),
        .source = du::JsonManifestSource{.manifest_url = "https://farnaherry.github.io/rivulo/update-manifest.json"},
        .verification = {
            .allowed_hosts = {"farnaherry.github.io"},
            .require_sha256 = true,
            .require_ed25519_signature = true,
            .public_keys = {du::Ed25519PublicKey::FromBase64(publicKey, "rivulo-1").value()},
#ifdef _WIN32
            // Our WiX installer is not Authenticode signed. Ed25519 and SHA-256 remain mandatory.
            .verify_os_code_signature = false,
#endif
        },
        .staging_directory = huxerui::File((root / "updates").u8string()),
    };
    du::MakeInstallHook(std::move(config))(context);
}

export enum class Phase { idle, checking, current, available, downloading, ready, installing };

export enum class RestartBlock { none, dialog, transfers };

export template<class Window>
RestartBlock restartBlock(bool adding, const std::optional<Window>& review, bool transfers) {
    // A closed browser review leaves a valid handle in the application model.
    if (adding || (review && review->IsOpen())) return RestartBlock::dialog;
    return transfers ? RestartBlock::transfers : RestartBlock::none;
}

export struct Session {
    std::shared_ptr<du::DesktopUpdater> updater;
    huxerui::State<Phase> phase{Phase::idle};
    huxerui::State<int> percent{0};
    std::optional<du::ReleaseInfo> release;
    std::optional<du::StagedUpdate> staged;
    bool initialized = false;
    bool native = false;
    bool managed = false;

    void bind(bool packaged) {
        updater = huxerui::UseService<du::DesktopUpdater>();
        auto caps = updater->Capabilities();
        native = packaged && caps.can_install;
        managed = caps.install_origin == du::InstallOrigin::ExternallyManaged;
    }

    Task<std::optional<std::string>> confirmStartup() {
        if (!native) co_return std::nullopt;
        auto report = co_await huxerui::RunWorker([client = updater] { return client->LastUpdateReport(); });
        if (report.status == du::PostUpdateStatus::Succeeded && report.to_version &&
            report.to_version->ToString() == version) {
            co_await updater->ConfirmUpdateHealthAsync();
            co_return std::nullopt;
        }
        if (report.status == du::PostUpdateStatus::Failed || report.status == du::PostUpdateStatus::RolledBack)
            co_return report.diagnostic;
        co_return std::nullopt;
    }

    Task<bool> check() {
        phase = Phase::checking;
        auto result = co_await updater->CheckForUpdateAsync();
        if (!result.Succeeded()) {
            phase = Phase::idle;
            co_return false;
        }
        release = result.Value().release;
#ifdef __APPLE__
        if (release) release->asset.expected_bundle_id = "io.github.farnaherry.rivulo";
#endif
        phase = release ? Phase::available : Phase::current;
        co_return true;
    }

    Task<bool> download() {
        if (!native || !release || phase.Get() != Phase::available) co_return false;
        percent = 0;
        phase = Phase::downloading;
        auto result = co_await updater->DownloadAndVerifyAsync(*release, [progress = percent](du::DownloadProgress p) {
            if (p.total_bytes && *p.total_bytes)
                progress = static_cast<int>(std::min<std::uint64_t>(100, 100 * p.downloaded_bytes / *p.total_bytes));
        });
        if (result.Succeeded()) staged = result.Value();
        phase = staged ? Phase::ready : Phase::available;
        co_return staged.has_value();
    }

    Task<bool> apply(std::function<bool()> canQuit) {
        if (!native || !staged || phase.Get() != Phase::ready) co_return false;
        phase = Phase::installing;
        bool canceled = false;
        du::InstallOptions options{
            .windows_ui_mode = du::WindowsInstallerUiMode::Passive,
            .before_quit = [&]() -> Task<bool> {
                canceled = !canQuit();
                co_return !canceled;
            },
        };
        auto result = co_await updater->InstallAndRestartAsync(*staged, std::move(options));
        if (canceled) {
            phase = Phase::ready;
            co_return false;
        }
        if (!result.Succeeded()) {
            staged.reset();
            phase = Phase::available;
        }
        co_return result.Succeeded();
    }
};

// Called once before running the UI. Portable, source and distribution builds
// still get version checks but never overwrite an externally managed install.
export bool packaged([[maybe_unused]] const std::filesystem::path& program) {
#ifdef _WIN32
    std::error_code ec;
    return std::filesystem::is_regular_file(program.parent_path() / "rivulo.msi-install", ec);
#elif defined(__APPLE__)
    return program.parent_path().parent_path().parent_path().filename() == "Rivulo.app";
#else
    auto image = std::getenv("APPIMAGE");
    return image && *image;
#endif
}
}
