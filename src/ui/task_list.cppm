export module rivulo.task_list;
import std;
import huxerui;
import rivulo.download_service;

export namespace rivulo::ui {
using Id = std::uint64_t;
using Status = rivulo::State;

// History, repeated snapshots and progress updates never announce a result.
enum class TaskNotice { none, inApp, system };

TaskNotice taskNotice(Status current, std::optional<Status> previous, bool restored,
                      huxerui::ApplicationLifecycleState lifecycle, bool enabled) {
  if (restored || current == previous || (current != Status::complete && current != Status::failed))
    return TaskNotice::none;
  if (current == Status::complete && !previous) return TaskNotice::none;
  return enabled && lifecycle != huxerui::ApplicationLifecycleState::Active
      ? TaskNotice::system : TaskNotice::inApp;
}

std::string filename(const Download& task) {
  auto name = task.path.filename().u8string();
  return {name.begin(), name.end()};
}

enum class FileKind { generic, video, audio, image, archive, document, pdf, application, torrent, magnet, folder };

// A selected subset of a torrent may contain only one file inside a top-level folder.
bool folderOutput(const Download& task) {
  return task.torrentResolved && (task.files.size() > 1 ||
      (!task.files.empty() && task.files.front().relative.has_parent_path()));
}

FileKind fileKind(const Download& task, std::string_view lowerName) {
  if (!task.knownOutput()) return isTorrent(task.url) ? FileKind::torrent : FileKind::magnet;
  if (folderOutput(task)) return FileKind::folder;
  const auto dot = lowerName.rfind('.');
  if (!dot || dot == lowerName.npos) return FileKind::generic;
  const auto ext = lowerName.substr(dot + 1);
  auto matches = [ext](std::initializer_list<std::string_view> types) {
    return std::ranges::contains(types, ext);
  };
  if (ext == "pdf") return FileKind::pdf;
  if (ext == "torrent") return FileKind::torrent;
  if (matches({"mp4", "mkv", "mov", "avi", "webm", "m4v", "flv", "wmv", "mpeg", "mpg", "m2ts", "3gp"}))
    return FileKind::video;
  if (matches({"mp3", "m4a", "aac", "flac", "wav", "ogg", "opus", "wma", "aiff", "alac", "ape"}))
    return FileKind::audio;
  if (matches({"jpg", "jpeg", "png", "gif", "webp", "bmp", "svg", "avif", "heic", "heif", "tif", "tiff", "ico", "jxl"}))
    return FileKind::image;
  if (matches({"zip", "7z", "rar", "tar", "gz", "tgz", "xz", "bz2", "zst", "txz", "lz4", "cab", "iso"}))
    return FileKind::archive;
  if (matches({"txt", "md", "rtf", "doc", "docx", "xls", "xlsx", "csv", "ppt", "pptx", "odt", "ods", "odp", "epub"}))
    return FileKind::document;
  if (matches({"exe", "msi", "msix", "msixbundle", "appx", "dmg", "pkg", "deb", "rpm", "appimage", "apk", "flatpak"}))
    return FileKind::application;
  return FileKind::generic;
}

enum class SortField { added, name, size };

struct SortOrder {
  SortField field = SortField::added;
  bool descending = true;
  bool operator==(const SortOrder&) const = default;
};

// One set of counters serves navigation, batch commands, engine status and restart checks.
struct TaskCounts {
  std::array<int, static_cast<std::size_t>(Status::removed) + 1> states{};

  void transition(std::optional<Status> before, std::optional<Status> after) {
    if (before) --states[static_cast<std::size_t>(*before)];
    if (after) ++states[static_cast<std::size_t>(*after)];
  }

  int operator[](Status status) const { return states[static_cast<std::size_t>(status)]; }
  int total() const { return std::accumulate(states.begin(), states.end(), 0); }
  int active() const { return (*this)[Status::queued] + (*this)[Status::downloading] + (*this)[Status::paused]; }
  bool can(Action action) const {
    for (std::size_t i = 0; i < states.size(); ++i)
      if (states[i] && acceptsBatch(action, static_cast<Status>(i))) return true;
    return false;
  }
  bool operator==(const TaskCounts&) const = default;
};

// Immutable, infrequently changing data. Never give a worker a UI State or a download URL.
struct TaskInfo {
  explicit TaskInfo(const Download& row)
      : id(row.id), status(row.status.state), size(row.status.total), path(row.path),
        name(filename(row)), sortName(name), active(row.active()), known(row.knownOutput()),
        torrent(isTorrent(row.url)), hasLink(!row.url.empty()) {
    for (char& ch : sortName) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    kind = fileKind(row, sortName);
  }

  Id id;
  Status status;
  std::uint64_t size;
  std::filesystem::path path;
  std::string name, sortName;
  FileKind kind;
  bool active, known, torrent, hasLink;

  bool matches(int filter) const {
    return !filter || (filter == 1 ? active : status == Status::complete);
  }
};

using InfoPtr = std::shared_ptr<const TaskInfo>;
using VisibleIds = std::shared_ptr<const std::vector<Id>>;

// Page numbers are one-based. Only the virtual list uses zero-based offsets.
struct TaskPage {
  std::size_t pages, number, offset, count;

  TaskPage(std::size_t total, std::size_t size, std::size_t requested)
      : pages(total ? 1 + (total - 1) / size : 1),
        number(std::clamp(requested, std::size_t{1}, pages)),
        offset((number - 1) * size), count(std::min(size, total - offset)) {}

  std::optional<std::size_t> parse(std::string_view input) const {
    std::size_t value{};
    auto end = input.data() + input.size();
    const auto result = std::from_chars(input.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || !value || value > pages) return {};
    return value;
  }
};

struct TaskItem {
  huxerui::State<InfoPtr> info;
  huxerui::State<Download> live;
};

struct TaskList {
  // Descending SQLite IDs give the default order and a stable tie-break for other sorts.
  std::map<Id, TaskItem, std::greater<>> rows;
  huxerui::State<TaskCounts> counts{TaskCounts{}};
  huxerui::State<std::uint64_t> rate{0};
  huxerui::State<int> filter{0};
  huxerui::State<huxerui::TextEditingValue> query{huxerui::TextEditingValue{}};
  huxerui::State<SortOrder> order{SortOrder{}};
  huxerui::State<unsigned> revision{0};
  huxerui::State<VisibleIds> visible{VisibleIds{}};
  huxerui::State<std::size_t> page{1};

  void search(huxerui::TextEditingValue value) {
    if (query->text != value.text) {
      page = 1;
      ++revision;
    }
    query = std::move(value);
  }

  void update(Download row) {
    const auto id = row.id;
    auto it = rows.find(id);
    if (it == rows.end()) {
      adjust({}, row.status.state);
      rate += row.status.speed;
      rows.emplace(id, TaskItem{huxerui::State<InfoPtr>(std::make_shared<TaskInfo>(row)),
                                huxerui::State<Download>(std::move(row))});
      ++revision;
      return;
    }
    auto& item = it->second;
    const auto& previous = item.live.Get();
    rate = rate.Get() - previous.status.speed + row.status.speed;
    if (previous.status.state != row.status.state || previous.status.total != row.status.total ||
        previous.path != row.path || previous.torrentResolved != row.torrentResolved || previous.url != row.url ||
        folderOutput(previous) != folderOutput(row)) {
      adjust(previous.status.state, row.status.state);
      const auto& old = *item.info.Get();
      auto next = std::make_shared<TaskInfo>(row);
      if (old.matches(filter) != next->matches(filter) ||
          (old.name != next->name && (!query->text.empty() || order->field == SortField::name)) ||
          (old.size != next->size && order->field == SortField::size)) ++revision;
      item.info = std::move(next);
    }
    item.live = std::move(row);
  }

  void forget(Id id) {
    auto it = rows.find(id);
    if (it == rows.end()) return;
    adjust(it->second.info.Get()->status, {});
    rate -= it->second.live->status.speed;
    rows.erase(it);
    ++revision;
  }

  // Capture once per committed change, including a burst of restored history.
  std::vector<InfoPtr> snapshot() const {
    std::vector<InfoPtr> result;
    result.reserve(rows.size());
    for (const auto& [id, item] : rows) result.push_back(item.info.Get());
    return result;
  }

  static VisibleIds select(std::vector<InfoPtr> items, int group, const std::string& text, SortOrder sort) {
    std::erase_if(items, [&](const InfoPtr& item) {
      return !item->matches(group) || !item->name.contains(text);
    });
    if (sort.field == SortField::added) {
      if (!sort.descending) std::ranges::reverse(items);
    } else {
      std::stable_sort(items.begin(), items.end(), [&](const InfoPtr& a, const InfoPtr& b) {
        if (sort.field == SortField::name)
          return sort.descending ? a->sortName > b->sortName : a->sortName < b->sortName;
        if (!a->size || !b->size) return a->size && !b->size;
        return sort.descending ? a->size > b->size : a->size < b->size;
      });
    }
    auto ids = std::make_shared<std::vector<Id>>();
    ids->reserve(items.size());
    for (const auto& item : items) ids->push_back(item->id);
    return ids;
  }

private:
  void adjust(std::optional<Status> before, std::optional<Status> after) {
    if (before == after) return;
    counts.Update([&](TaskCounts& value) { value.transition(before, after); });
  }
};
}
