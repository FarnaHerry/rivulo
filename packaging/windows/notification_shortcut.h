#pragma once

#include <windows.h>
#include <filesystem>

namespace rivulo {

// HuxerUI normally names the Start menu link after the notification ID.
// Keep that ID and its activation settings, but use a friendly filename.
inline std::filesystem::path notificationShortcut(const std::filesystem::path& legacy, auto owns) {
    const auto name = legacy.filename();
    const wchar_t* label;
    if (name == L"io.github.farnaherry.rivulo.lnk") label = L"Rivulo.lnk";
    else if (name == L"io.github.farnaherry.rivulo.portable.lnk") label = L"Rivulo Portable.lnk";
    else if (name == L"io.github.farnaherry.rivulo.development.lnk") label = L"Rivulo Development.lnk";
    else return legacy;

    const auto target = legacy.parent_path() / label;
    if (std::filesystem::exists(target) && !owns(target)) return legacy;
    // MoveFileW never overwrites a destination created by another process.
    if (std::filesystem::exists(legacy) && owns(legacy) && !MoveFileW(legacy.c_str(), target.c_str()))
        return legacy;
    return target;
}

} // namespace rivulo
