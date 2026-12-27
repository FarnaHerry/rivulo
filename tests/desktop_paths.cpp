import std;
import rivulo.desktop;

int main() {
  namespace fs = std::filesystem;
  using rivulo::desktop::inspectPath;
  const auto missing = fs::temp_directory_path() / u8"rivulo-missing #100% 文件.zip";
  const auto parent = missing.parent_path();
  const auto unknown = inspectPath(missing, true, false);
  const auto selection = inspectPath(parent, true, true);
  const auto directory = inspectPath(parent, false, true);
  if (!unknown || unknown->path != parent || unknown->select ||
      !selection || selection->path != parent || !selection->select ||
      !directory || directory->path != parent || directory->select)
    throw std::runtime_error("Incorrect file manager target");

  auto invalid = parent.native();
  invalid.push_back(fs::path::value_type{});
  if (inspectPath("relative.zip", true, true) || inspectPath(invalid, true, true) ||
      inspectPath(missing, false, false) || inspectPath(missing / "child", true, false))
    throw std::runtime_error("Invalid path reached the file manager");
}
