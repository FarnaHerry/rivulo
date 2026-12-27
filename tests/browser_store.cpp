import std;
import rivulo.desktop;

int main() {
  using namespace rivulo::desktop;
  constexpr auto url = "https://chromewebstore.google.com/detail/ekiigopgflgldpmhahaekgaikohpkmop";
  if (storePage(Browser::chrome) != url || storePage(Browser::chromium) != url)
    throw std::runtime_error("Unexpected Chrome Web Store URL");
  if (storePage(Browser::firefox) != "https://addons.mozilla.org/firefox/addon/rivulo/")
    throw std::runtime_error("Unexpected Firefox Add-ons URL");
  if (!storePage(Browser::edge).empty())
    throw std::runtime_error("Unexpected store link for an unpublished extension");
  if (packagedMsix())
    throw std::runtime_error("Test binary must not report MSIX package identity");
}
