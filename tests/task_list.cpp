import std;
import huxerui;
import rivulo.task_list;
import rivulo.download_service;
import rivulo.updates;

using namespace rivulo::ui;

int main() {
  auto checkKind = [](const rivulo::Download& task, FileKind expected) {
    const TaskInfo info(task);
    if (info.kind != expected || info.name != filename(task))
      throw std::runtime_error("Incorrect file icon or filename: " + info.name);
  };
  checkKind({.path = u8"假期.MkV"}, FileKind::video);
  checkKind({.path = "song.flac"}, FileKind::audio);
  checkKind({.path = "cover.webp"}, FileKind::image);
  checkKind({.path = "source.tar.gz"}, FileKind::archive);
  checkKind({.path = "report.docx"}, FileKind::document);
  checkKind({.path = "report.PDF"}, FileKind::pdf);
  checkKind({.path = "report.pdf.exe"}, FileKind::application);
  checkKind({.path = "Rivulo.AppImage"}, FileKind::application);
  checkKind({.path = "linux.torrent"}, FileKind::torrent);
  for (auto name : {"README", ".mp3", "notes.", "test.mp4x", "image.unknown"})
    checkKind({.path = name}, FileKind::generic);

  rivulo::Download bt{.url = "sample.torrent", .path = "sample.zip"};
  checkKind(bt, FileKind::torrent);
  bt.url = "magnet:?xt=urn:btih:example";
  checkKind(bt, FileKind::magnet);
  bt.torrentResolved = true;
  bt.files = {{bt.path, 128}};
  checkKind(bt, FileKind::archive);
  bt.files = {{bt.path / "video.mp4", 128}};
  checkKind(bt, FileKind::folder);
  bt.files.push_back({bt.path / "cover.jpg", 24});
  checkKind(bt, FileKind::folder);

  using Lifecycle = huxerui::ApplicationLifecycleState;
  auto notice = [](Lifecycle lifecycle, bool enabled = true, bool restored = false,
                   std::optional<Status> previous = Status::downloading) {
    return taskNotice(Status::complete, previous, restored, lifecycle, enabled);
  };
  if (notice(Lifecycle::Active) != TaskNotice::inApp ||
      notice(Lifecycle::Inactive) != TaskNotice::system ||
      notice(Lifecycle::Background) != TaskNotice::system ||
      notice(Lifecycle::Background, false) != TaskNotice::inApp ||
      notice(Lifecycle::Background, true, true) != TaskNotice::none ||
      notice(Lifecycle::Background, true, false, Status::complete) != TaskNotice::none ||
      notice(Lifecycle::Background, true, false, std::nullopt) != TaskNotice::none ||
      taskNotice(Status::failed, Status::failed, false, Lifecycle::Background, true) != TaskNotice::none ||
      taskNotice(Status::downloading, Status::queued, false, Lifecycle::Background, true) != TaskNotice::none)
    throw std::runtime_error("Incorrect download notification routing");

  std::vector<InfoPtr> rows;
  auto add = [&](Id id, const char* name, Status state, std::uint64_t size) {
    rivulo::Download task{.id = id, .path = name, .status = {.state = state, .total = size}};
    rows.push_back(std::make_shared<TaskInfo>(task));
  };
  add(5, "beta.zip", Status::downloading, 10);
  add(4, "Alpha.bin", Status::paused, 0);
  add(3, "alpha.bin", Status::complete, 10);
  add(2, "file.zip", Status::queued, 100);
  add(1, "unknown", Status::failed, 0);

  auto check = [&](int filter, std::string query, SortOrder order, std::vector<Id> expected) {
    const auto actual = TaskList::select(rows, filter, query, order);
    if (*actual != expected) throw std::runtime_error("Incorrect task order or filter");
  };
  check(0, "", {}, {5, 4, 3, 2, 1});
  check(1, "", {SortField::added, false}, {2, 4, 5});
  check(2, "", {}, {3});
  check(0, ".zip", {SortField::size, true}, {2, 5});
  check(0, "", {SortField::size, false}, {5, 3, 2, 4, 1});
  check(0, "", {SortField::size, true}, {2, 5, 3, 4, 1});
  check(0, "", {SortField::name, false}, {4, 3, 5, 2, 1});
  check(0, "", {SortField::name, true}, {1, 2, 5, 4, 3});
  check(1, "missing", {}, {});

  auto checkPage = [](std::size_t total, std::size_t size, std::size_t requested,
                      std::size_t pages, std::size_t number, std::size_t offset, std::size_t count) {
    TaskPage page(total, size, requested);
    if (page.pages != pages || page.number != number || page.offset != offset || page.count != count)
      throw std::runtime_error("Incorrect download page boundaries");
  };
  checkPage(0, 20, 1, 1, 1, 0, 0);
  checkPage(1, 20, 0, 1, 1, 0, 1);
  checkPage(1200, 20, 60, 60, 60, 1180, 20);
  checkPage(101, 50, 3, 3, 3, 100, 1);
  checkPage(100, 50, 3, 2, 2, 50, 50); // Last row on page three removed.
  const TaskPage page(101, 10, 4);
  if (page.parse("1") != 1 || page.parse("11") != 11) throw std::runtime_error("Valid page rejected");
  for (auto bad : {"", "0", "-1", "12", "2.5", "4x", "999999999999999999999999999"})
    if (page.parse(bad)) throw std::runtime_error("Invalid page accepted");
  const auto active = TaskList::select(rows, 1, "", {SortField::size, true});
  const TaskPage last(active->size(), 2, 2);
  if (last.count != 1 || active->at(last.offset) != 4) throw std::runtime_error("Page must follow filter and sort");

  using rivulo::Action;
  using rivulo::updates::RestartBlock;
  struct ReviewWindow {
    bool open;
    bool IsOpen() const { return open; }
  };
  std::optional<ReviewWindow> review;
  TaskCounts counts;
  auto checkRestart = [&](RestartBlock expected, bool adding = false) {
    if (rivulo::updates::restartBlock(adding, review, counts.can(Action::pause)) != expected)
      throw std::runtime_error("Incorrect update restart guard");
  };
  checkRestart(RestartBlock::none);
  checkRestart(RestartBlock::dialog, true);
  review = ReviewWindow{true};
  checkRestart(RestartBlock::dialog);
  review->open = false;
  checkRestart(RestartBlock::none);
  for (const auto& row : rows) counts.transition({}, row->status);
  checkRestart(RestartBlock::transfers);
  auto checkCounts = [&](int total, int active, bool pause, bool resume, bool retry) {
    if (counts.total() != total || counts.active() != active || counts.can(Action::pause) != pause ||
        counts.can(Action::resume) != resume || counts.can(Action::retry) != retry)
      throw std::runtime_error("Incorrect task counts or batch controls");
  };
  checkCounts(5, 3, true, true, true);
  counts.transition(Status::downloading, Status::complete);
  checkRestart(RestartBlock::transfers);
  counts.transition(Status::queued, Status::paused);
  checkRestart(RestartBlock::none);
  checkCounts(5, 2, false, true, true);
  counts.transition(Status::failed, {});
  counts.transition(Status::paused, Status::removed);
  counts.transition(Status::paused, Status::complete);
  checkCounts(4, 0, false, false, false);
  checkRestart(RestartBlock::none);
  if (counts[Status::complete] != 3) throw std::runtime_error("Incorrect completed task count");
}
