import std;
import rivulo.settings_repository;

namespace fs = std::filesystem;
using namespace rivulo;

std::string readSettings(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  in.exceptions(std::ios::badbit);
  if (!in) throw std::runtime_error("Missing settings file");
  return {std::istreambuf_iterator<char>(in), {}};
}

int main() {
  const auto root = fs::temp_directory_path() / ("rivulo-settings-" + std::to_string(std::random_device{}()));
  if (!fs::create_directory(root)) throw std::runtime_error("Temporary directory already exists");
  struct Cleanup {
    fs::path path;
    ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
  } cleanup{root};

  const auto file = root / "settings.json";
  bool recovered = false;
  SettingsRepository(root).load([] { return Preferences{}; }, recovered);
  const auto defaults = readSettings(file);
  for (auto invalid : {"{", R"({"download":{"connectionsPerDownload":65}})", R"({"behavior":{"homePage":"other"}})",
                       R"({"behavior":{"pageSize":15}})", R"({"bittorrent":{"seedMinutes":-2}})",
                       R"({"ed2k":{"uploadSlots":0}})"}) {
    std::ofstream(file, std::ios::binary) << invalid;
    recovered = false;
    const auto prefs = SettingsRepository(root).load({}, recovered);
    if (!recovered || prefs != Preferences{} || readSettings(file) != defaults)
      throw std::runtime_error("Invalid settings were not restored to defaults");
    if (!std::ranges::any_of(fs::directory_iterator(root), [&](const auto& entry) {
          return entry.path().filename().string().starts_with("settings.json.broken-") &&
                 readSettings(entry.path()) == invalid;
        }))
      throw std::runtime_error("Missing original settings backup");
  }

  constexpr auto future = R"({"version":99})";
  std::ofstream(file, std::ios::binary) << future;
  SettingsRepository repository(root);
  auto mustReject = [](auto operation) {
    try { operation(); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Unsupported settings version accepted");
  };
  recovered = false;
  mustReject([&] { repository.load({}, recovered); });
  mustReject([&] { repository.save({}); });
  if (recovered || readSettings(file) != future) throw std::runtime_error("Future settings changed");
  for (const auto& entry : fs::directory_iterator(root))
    if (entry.path().filename().string().starts_with("settings.json.tmp-"))
      throw std::runtime_error("Leftover temporary settings file");
}
