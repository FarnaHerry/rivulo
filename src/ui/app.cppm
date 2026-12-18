export module rivulo.ui;

import std;
import huxerui;
import rivulo.download_service;

namespace rivulo::ui {
using namespace huxerui;
using Status = rivulo::State;
using Id = std::uint64_t;

constexpr std::array<const char*, 6> titles{
    "全部任务", "下载中", "等待中", "已暂停", "已完成", "未完成"};
int group(Status s) {
  switch (s) {
    case Status::downloading: return 1;
    case Status::queued: return 2;
    case Status::paused: return 3;
    case Status::complete: return 4;
    default: return 5;
  }
}

std::string bytes(std::uint64_t n) {
  double value = static_cast<double>(n);
  for (auto unit : {"B", "KB", "MB", "GB", "TB"}) {
    if (value < 1024) return std::format("{:.1f} {}", value, unit);
    value /= 1024;
  }
  return std::format("{:.1f} PB", value);
}

std::string filename(const Download& task) {
  auto name = task.path.filename().u8string();
  return {name.begin(), name.end()};
}

struct Model {
  std::map<Id, huxerui::State<Download>, std::greater<>> rows;
  huxerui::State<unsigned> revision{0};
  huxerui::State<int> filter{0};
  huxerui::State<TextEditingValue> query{TextEditingValue{}};
  huxerui::State<bool> newest{true};
  huxerui::State<std::uint64_t> rate{0};

  void update(Download row) {
    auto it = rows.find(row.id);
    if (it == rows.end()) {
      rows.emplace(row.id, huxerui::State<Download>(row));
      ++revision;
      rate += row.status.speed;
    } else {
      auto old = it->second->status;
      if (old.state != row.status.state) ++revision;
      rate = rate.Get() - old.speed + row.status.speed;
      it->second = std::move(row);
    }
  }
};
using ModelPtr = std::shared_ptr<Model>;

View Head(std::string title, float size, Color color) {
  return Text(title).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis)
      .Style({Font::System(size).WithWeight(FontWeight::SemiBold), color});
}

[[huxerui::composable]]
View TaskRow(ModelPtr model, Id id) {
  if (!model->rows.contains(id)) return View{};
  const auto& row = model->rows.at(id).Get();
  const auto& s = row.status;
  const auto& c = UseTheme().colors;
  auto ratio = s.total ? std::min(1.0F, float(s.completed) / float(s.total)) : 0.0F;
  auto desc = std::string(titles[group(s.state)]);
  if (s.state == Status::failed) desc = "失败 · " + s.errorCode;
  if (s.state == Status::removed) desc = "已取消";
  if (s.state == Status::downloading) desc += "   " + bytes(s.speed) + "/s";
  auto size = s.total ? bytes(s.completed) + "  /  " + bytes(s.total) : bytes(s.completed);
  auto suffix = row.path.extension().u8string();
  std::string ext(suffix.begin(), suffix.end());
  ext = ext.size() > 1 && ext.size() <= 5 && std::ranges::all_of(ext, [](unsigned char ch) {
    return ch < 128;
  }) ? ext.substr(1) : "FILE";
  for (char& ch : ext) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  return Row {
    Text(ext).Align(TextAlign::Center).VerticalAlign(TextVerticalAlign::Center)
        .With(Frame{52.0F, 52.0F}, Background(c.primary_container), Foreground(c.primary),
              FontSize(12.0F), CornerRadius(12.0F)),
    Column {
      Row {
        Head(filename(row), 15, c.on_surface).With(Grow()),
        Text(desc).LineLimit(1).Overflow(TextOverflow::Ellipsis)
            .With(Frame{.max_width = 220.0F}, Foreground(s.state == Status::failed ? c.error : c.primary), FontSize(13)),
      }.With(Spacing(12.0F), CrossAlign(CrossAxisAlignment::Center)),
      ProgressBar(ratio),
      Row {
        Text(size),
        Spacer(),
        Text(s.total ? std::format("{:.0f}%", ratio * 100) : "—"),
      }.With(Foreground(c.on_surface_variant), FontSize(12)),
    }.With(Spacing(8), Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Padding(18), Spacing(16), Background(c.surface), CornerRadius(14), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View StatusBar(ModelPtr model) {
  const auto& c = UseTheme().colors;
  return Row {
    Text("↓  " + bytes(model->rate.Get()) + "/s").With(Foreground(c.primary)),
    Spacer(),
    Text("Rivulo   /   0.1.0").With(Foreground(c.on_surface_variant)),
  }.With(FontSize(13), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View Desktop(ModelPtr model, huxerui::State<bool> dark) {
  const auto& c = UseTheme().colors;
  const int filter = model->filter;
  const bool wide = UseViewportClass() == ViewportClass::Expanded;
  (void)model->revision.Get();
  std::array<int, 6> counts{};
  std::vector<Id> visible;
  for (const auto& [id, item] : model->rows) {
    int index = group(item->status.state);
    ++counts[0];
    ++counts[index];
    if ((!filter || index == filter) && filename(item.Get()).contains(model->query->text)) visible.push_back(id);
  }
  if (!model->newest.Get()) std::ranges::reverse(visible);
  return Row {
    Column {
      Row {
        Text("↓").Align(TextAlign::Center).VerticalAlign(TextVerticalAlign::Center)
            .With(Frame{36, 36}, Background(c.primary), Foreground(c.on_primary), FontSize(25), CornerRadius(11)),
        Head("Rivulo", 22, c.on_surface),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
      Spacer().With(Grow(0), Frame{.height = 14}),
      Text("下载管理").With(FontSize(12), Foreground(c.on_surface_variant)),
      ForEach(std::array{0,1,2,3,4,5}, [=](int i) {
        auto fg = i == filter ? c.on_primary_container : c.on_surface;
        return Row {
          Text(titles[i]).With(Foreground(fg), FontSize(14)),
          Spacer(),
          Text(std::to_string(counts[i])).With(FontSize(13), Foreground(fg)),
        }.With(Padding(12), CornerRadius(10), Focusable(true),
               Background(i == filter ? c.primary_container : Color::Transparent()))
         .OnClick([model, i] { model->filter = i; }).Key(i);
      }),
      Spacer(),
      Switch("深色模式", dark).OnChanged([dark](bool value) { dark = value; }),
    }.With(Frame{.width = wide ? 214.0F : 164.0F}, Padding(wide ? 20 : 12), Spacing(8),
           Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch)),
    Column {
      Row {
        Head(titles[filter], 24, c.on_surface),
        Spacer(),
        TextField(model->query).Placeholder("搜索文件名")
            .OnChanged([model](const TextEditingValue& value) { model->query = value; })
            .With(Frame{.width = wide ? 238.0F : 166.0F}),
        Chip(model->newest.Get() ? "最新优先" : "最早优先")
            .OnChanged([model](bool) { model->newest = !model->newest.Get(); }),
      }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center)),
      visible.empty() ? View(Column {
        Spacer(),
        Text("没有符合条件的任务").Align(TextAlign::Center).With(Foreground(c.on_surface_variant)),
        Spacer(),
      }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch))) :
      VirtualList(visible, [model](Id id) { return TaskRow(model, id).Key(id); })
          .With(ScrollBar(), Grow(), Spacing(10)),
      StatusBar(model),
    }.With(Grow(), Padding(wide ? 26 : 14), Spacing(18), Background(c.background),
           CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(CrossAlign(CrossAxisAlignment::Stretch));
}

View App() {
  auto dark = UseState(UseSystemThemeBrightness() == ThemeBrightness::Dark);
  auto theme = dark.Get() ? MaterialDarkThemeSpec() : MaterialLightThemeSpec();
  auto& c = theme.colors;
  c.primary = dark.Get() ? Color::Rgb(135, 219, 217) : Color::Rgb(0, 108, 112);
  c.primary_container = dark.Get() ? Color::Rgb(26, 69, 72) : Color::Rgb(213, 244, 241);
  c.on_primary_container = c.primary;
  c.background = dark.Get() ? Color::Rgb(16, 23, 29) : Color::Rgb(241, 245, 248);
  c.surface = dark.Get() ? Color::Rgb(27, 37, 44) : Color::White();
  return MaterialTheme {theme, Desktop(UseService<Model>(), dark)};
}

const Application application{
    App, {
        .window = {.title = "Rivulo", .initial_size = {1080.0F, 700.0F}, .minimum_size = Size{720, 510}},
        .show_debug_overlay = false,
        .application_hooks = {[](ApplicationContext& context) {
          auto model = std::make_shared<Model>();
          for (Id i = 1; i <= 24; ++i) {
            Status state = i == 24 ? Status::downloading : i == 23 ? Status::paused : Status::complete;
            model->update({i, "", std::format("Rivulo Preview - {:02}.zip", i), "",
                           {state, i == 24 ? 62000000u : i == 23 ? 23000000u : 100000000u,
                            100000000u, i == 24 ? 4300000u : 0u, ""}});
          }
          context.Provide(model);
        }},
    },
};

export int run() { return RunApplication(); }
}
