#include "updater_internal.h"

// The Store owns installation. Keep the release feed for version checks,
// without linking the standalone Windows installer or its relaunch helper.
namespace huxerui::desktopupdater::detail {
namespace {
constexpr auto managed = "Microsoft Store manages Rivulo updates";
}

UpdaterCapabilities PlatformProbeCapabilities() noexcept {
    static_assert(sizeof(void*) == 8);
    UpdaterCapabilities caps;
    caps.platform = PlatformKind::Windows;
    caps.architecture = Architecture::X64;
    caps.install_origin = InstallOrigin::ExternallyManaged;
    caps.supported_formats = {PackageFormat::WindowsSetupExe, PackageFormat::PortableZip};
    caps.can_check = true;
    caps.unsupported_reason = managed;
    return caps;
}

std::optional<std::uint64_t> PlatformAvailableDiskSpace(const File&) noexcept { return std::nullopt; }
void PlatformTightenDirectoryPermissions(const File&) noexcept {}
void PlatformCleanupBackup(const PersistedUpdateState&) noexcept {}

UpdateResult<PlatformVerificationResult> PlatformVerifyStagedPackage(
    const File&, const ReleaseInfo&, const VerificationPolicy&, const File&) {
    return Fail<PlatformVerificationResult>(UpdateErrorCode::Unsupported, managed);
}

UpdateResult<void> PlatformLaunchHandoff(const PlatformHandoffRequest&) {
    return Fail<void>(UpdateErrorCode::Unsupported, managed);
}
}
