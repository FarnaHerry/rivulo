import std;
import rivulo.inbox;
import rivulo.download_service;

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using namespace rivulo;

int main() {
  const auto root = fs::temp_directory_path() / ("rivulo-review-" + std::to_string(std::random_device{}()));
  if (!fs::create_directory(root)) throw std::runtime_error("Temporary directory already exists");
  struct Cleanup {
    fs::path path;
    ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
  } cleanup{root};

  const std::string url = "https://example.invalid/file.zip?download=1";
  const auto manual = inbox::submit(root, url, inbox::Source::manual);
  fs::last_write_time(manual, fs::file_time_type::clock::now() - 5min);
  if (inbox::next(root, false)) throw std::runtime_error("Manual send reached the toolbar");
  const auto proposal = inbox::submit(root, url);
  const auto expired = inbox::submit(root, url, inbox::Source::capture);
  fs::last_write_time(expired, fs::file_time_type::clock::now() - 1min);
  std::mutex mutex;
  std::condition_variable ready;
  std::deque<Change> events;
  DownloadService service({}, root, [&](Change change) {
    if (change.preferences || change.cookies) return;
    std::lock_guard lock(mutex);
    events.push_back(std::move(change));
    ready.notify_one();
  }, true, root);
  auto next = [&] {
    std::unique_lock lock(mutex);
    if (!ready.wait_for(lock, 5s, [&] { return !events.empty(); }))
      throw std::runtime_error("No browser review event");
    auto change = std::move(events.front());
    events.pop_front();
    if (!change.error.empty()) throw std::runtime_error(change.error);
    if (change.task || change.proposed != url) throw std::runtime_error("Unexpected download or proposal");
    return change;
  };
  auto first = next();
  auto other = next();
  if (first.capture.empty()) std::swap(first, other);
  if (first.capture != manual || first.canReturnToBrowser || first.suggestedName != "file.zip" ||
      !other.capture.empty() || fs::exists(expired))
    throw std::runtime_error("Manual and CLI confirmation routes were mixed");
  const auto second = inbox::submit(root, url, inbox::Source::manual);
  service.dismiss(url, manual);
  if (next().capture != second || fs::exists(manual)) throw std::runtime_error("Manual send did not advance");
  const auto automatic = inbox::submit(root, url, inbox::Source::capture, "suggested.zip");
  service.dismiss(url, second, true);
  auto capture = next();
  if (capture.capture != automatic || !capture.canReturnToBrowser || capture.suggestedName != "suggested.zip" ||
      fs::exists(second) || fs::exists(fs::path(second).replace_extension(".browser")) || !fs::exists(proposal))
    throw std::runtime_error("Only paused browser downloads can be returned");
}
