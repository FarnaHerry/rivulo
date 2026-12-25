import std;
import rivulo.cookie_repository;

namespace fs = std::filesystem;

void check(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

int main() {
  using namespace rivulo;

  check(normalizeCookieHost("GitHub.com") == "github.com", "host lowercase");
  check(normalizeCookieHost(".github.com") == "github.com", "strip leading dot");
  check(normalizeCookieHost("https://user:pass@github.com:443/org/repo?a=1") == "github.com", "extract host from url");
  check(normalizeCookieHost("../evil").empty(), "reject traversal");
  check(normalizeCookieHost("a/b").empty(), "reject slash");
  check(normalizeCookieHost("[::1]").empty(), "reject bracketed ipv6 filename");
  check(extractHttpHost("ftp://github.com/file").empty(), "ignore non-http scheme");
  check(extractHttpHost("https://api.github.com/repos") == "api.github.com", "extract https host");

  check(cookieHostCovers("github.com", "github.com"), "exact match");
  check(cookieHostCovers("github.com", "api.github.com"), "subdomain match");
  check(!cookieHostCovers("github.com", "notgithub.com"), "reject suffix spoof");
  check(!cookieHostCovers("api.github.com", "github.com"), "reject parent match");

  const auto root = fs::temp_directory_path() / ("rivulo-cookie-test-" + std::to_string(std::random_device{}()));
  fs::create_directories(root);
  struct Cleanup {
    fs::path path;
    ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
  } cleanup{root};

  const auto raw = root / "export.txt";
  {
    std::ofstream out(raw, std::ios::binary);
    out << "# Netscape HTTP Cookie File\n"
        << "#HttpOnly_.github.com\tTRUE\t/\tTRUE\t0\tuser_session\tsecret-token\n"
        << "github.com\tFALSE\t/\tTRUE\t4102444800\tlogged_in\tyes\n"
        << "github.com\tFALSE\t/\tTRUE\t1000\texpired\told\n"
        << "notgithub.com\tFALSE\t/\tTRUE\t0\tsession\tignore-me\n"
        << "example.com\tFALSE\t/\tTRUE\t0\tother\tignore-me\n";
  }

  CookieRepository repo(root);

  bool multiRejected = false;
  try {
    (void)repo.importFile("", raw);
  } catch (const std::invalid_argument&) {
    multiRejected = true;
  }
  check(multiRejected, "reject multi-domain file without explicit site domain");

  const auto imported = repo.importFile("https://github.com/owner/repo", raw);
  check(imported.host == "github.com", "normalized imported host");
  check(imported.count == 2, "only valid unexpired github cookies kept");

  const auto saved = root / "cookies" / "github.com.txt";
  check(fs::is_regular_file(saved), "site file created");
  {
    std::ifstream in(saved, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>{in}, {}};
    check(text.contains("#HttpOnly_.github.com\tTRUE\t/\tTRUE\t0\tuser_session\tsecret-token"), "preserve HttpOnly");
    check(text.contains("github.com\tFALSE\t/\tTRUE\t4102444800\tlogged_in\tyes"), "preserve future cookie");
    check(!text.contains("expired"), "drop expired cookie");
    check(!text.contains("notgithub.com"), "drop suffix-spoof domain");
    check(!text.contains("example.com"), "drop unrelated domain");
  }

  check(repo.match("https://github.com/o/r/releases/download/v1/a") == saved, "match github.com");
  check(repo.match("https://api.github.com/repos/o/r") == saved, "match subdomain");
  check(!repo.match("https://release-assets.githubusercontent.com/file"), "do not match cdn");
  check(!repo.match("https://notgithub.com/file"), "do not match spoof domain");
  check(!repo.match("sftp://github.com/file"), "do not match non-http");

  const auto single = root / "single.txt";
  {
    std::ofstream out(single, std::ios::binary);
    out << "# Netscape HTTP Cookie File\n"
        << "api.github.com\tFALSE\t/\tTRUE\t0\ttok\tabc\n";
  }
  const auto api = repo.importFile("", single);
  check(api.host == "api.github.com" && api.count == 1, "allow single-domain auto-detect");
  check(repo.match("https://api.github.com/repos") == root / "cookies" / "api.github.com.txt",
        "prefer more specific host");

  const auto list = repo.list();
  check(list.size() == 2 && list[0].host == "api.github.com" && list[1].host == "github.com", "sorted site list");

  repo.remove("api.github.com");
  check(repo.match("https://api.github.com/repos") == saved, "fallback to parent after removing specific host");
  repo.remove("github.com");
  check(repo.list().empty(), "empty after removal");
}
