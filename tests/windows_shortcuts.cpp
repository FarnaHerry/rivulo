#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../packaging/windows/notification_shortcut.h"
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

struct Temp {
    fs::path path = fs::temp_directory_path() / ("rivulo-links-" + std::to_string(GetCurrentProcessId()));
    Temp() {
        if (!fs::create_directory(path)) throw std::runtime_error("Expected an empty test folder");
    }
    ~Temp() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

int main() {
    Temp temp;
    auto check = [](bool ok) { if (!ok) throw std::runtime_error("Unexpected shortcut migration"); };
    auto owns = [](const fs::path& p) { return std::ifstream(p).peek() == 'R'; };
    auto link = [&](const char* name) { return rivulo::notificationShortcut(temp.path / name, owns); };
    check(link("io.github.farnaherry.rivulo.portable.lnk").filename() == "Rivulo Portable.lnk");
    check(link("io.github.farnaherry.rivulo.development.lnk").filename() == "Rivulo Development.lnk");
    check(link("other.lnk").filename() == "other.lnk");
    const auto old = "io.github.farnaherry.rivulo.lnk";
    const auto legacy = temp.path / old;
    const auto target = temp.path / "Rivulo.lnk";
    check(link(old) == target);
    std::ofstream(legacy) << "Other";
    check(link(old) == target && fs::exists(legacy) && !fs::exists(target));
    std::ofstream(legacy) << "Rivulo";
    std::ofstream(target) << "Other";
    check(link(old) == legacy && !owns(target) && owns(legacy));
    fs::remove(target);
    check(link(old) == target && !fs::exists(legacy) && owns(target));
    check(link(old) == target);
}
#else
int main() {}
#endif
