import std;
import rivulo.task_list;
import rivulo.download_service;

using namespace rivulo::ui;

int main() {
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

  using rivulo::Action;
  TaskCounts counts;
  for (const auto& row : rows) counts.transition({}, row->status);
  auto checkCounts = [&](int total, int active, bool pause, bool resume, bool retry) {
    if (counts.total() != total || counts.active() != active || counts.can(Action::pause) != pause ||
        counts.can(Action::resume) != resume || counts.can(Action::retry) != retry)
      throw std::runtime_error("Incorrect task counts or batch controls");
  };
  checkCounts(5, 3, true, true, true);
  counts.transition(Status::downloading, Status::complete);
  counts.transition(Status::queued, Status::paused);
  checkCounts(5, 2, false, true, true);
  counts.transition(Status::failed, {});
  counts.transition(Status::paused, Status::removed);
  counts.transition(Status::paused, Status::complete);
  checkCounts(4, 0, false, false, false);
  if (counts[Status::complete] != 3) throw std::runtime_error("Incorrect completed task count");
}
