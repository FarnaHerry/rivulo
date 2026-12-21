#include "updater_internal.h"

namespace huxerui::desktopupdater::detail {
UpdateResult<void> ExtractArchiveSafely(const File&, const File&, std::uint64_t) {
    return Fail<void>(UpdateErrorCode::Unsupported, "Use the platform-native Rivulo update package");
}
}
