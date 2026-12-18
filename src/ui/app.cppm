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

namespace fs = std::filesystem;

std::string displayPath(const fs::path& path) {
  auto bytes = path.u8string();
  return {bytes.begin(), bytes.end()};
}

fs::path asPath(const std::string& value) {
  return std::u8string(value.begin(), value.end());
}

struct Startup {
  fs::path exe, root, downloads;
  bool (*openReleases)();
};
Startup startup;
std::unique_ptr<DownloadService> service;

const ImageResource icon{"app", "images/rivulo"};

struct Model {
  std::optional<WindowHandle> window;
  huxerui::State<std::string> proposed{std::string{}};
  std::string reviewing;
  std::function<void(Id, std::string)> notify;
  struct Summary { int group; std::string name; };
  std::map<Id, Summary, std::greater<>> summaries;
  huxerui::State<bool> adding{false};
  huxerui::State<std::string> error{std::string{}};
  huxerui::State<TextEditingValue> folder{TextEditingValue::FromText(displayPath(startup.downloads))};
  std::vector<FileReference> grants;

  std::map<Id, huxerui::State<Download>, std::greater<>> rows;
  huxerui::State<unsigned> revision{0};
  huxerui::State<int> filter{0};
  huxerui::State<TextEditingValue> query{TextEditingValue{}};
  huxerui::State<bool> newest{true};
  huxerui::State<std::uint64_t> rate{0};

  void update(Download row) {
    summaries[row.id] = {group(row.status.state), filename(row)};
    auto it = rows.find(row.id);
    if (it == rows.end()) {
      rows.emplace(row.id, huxerui::State<Download>(row));
      ++revision;
      rate += row.status.speed;
    } else {
      auto old = it->second->status;
      if (old.state != row.status.state) {
        ++revision;
        if (notify && (row.status.state == Status::complete || row.status.state == Status::failed))
          notify(row.id, (row.status.state == Status::complete ? "下载完成 · " : "下载失败 · ") + filename(row));
      }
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


View ActionButton(Id id, Action action, std::string label, Color color) {
  return Text(label).With(Padding(8), Foreground(color), FontSize(14), Focusable(true),
                          Semantics{.role = SemanticRole::Button, .label = label})
      .OnClick([id, action] { service->command(id, action); });
}

using Fields = std::map<std::string, TextEditingValue>;

View OptionField(huxerui::State<Fields> fields, std::string key, std::string label) {
  auto initial = fields->contains(key) ? fields->at(key) : TextEditingValue{};
  return TextField(initial).Label(label).OnChanged([fields, key](const TextEditingValue& value) {
    fields.Update([&](Fields& options) { options[key] = value; });
  });
}

[[huxerui::composable]]
View NewTask(ModelPtr model) {
  auto url = UseState(TextEditingValue::FromText(model->reviewing));
  auto name = UseState(TextEditingValue{});
  auto advanced = UseState(false);
  auto fields = UseState(Fields{});
  auto mirrors = UseState(TextEditingValue{});
  auto mode = UseState(std::size_t{0});
  auto format = UseState(std::size_t{0});
  const std::vector<std::string> modes{"auto", "file", "hls", "dash"};
  const std::vector<std::string> formats{"mp4", "mkv"};
  auto picker = UseService<FilePicker>();
  auto scope = UseTaskScope();
  const auto& c = UseTheme().colors;
  return Column {
    Head(model->reviewing.empty() ? "新建下载" : "确认外部链接", 21, c.on_surface),
    Row {
      TextField(url).Label("下载地址").Placeholder("HTTP(S)、SFTP、Magnet 或 ED2K")
          .OnChanged([url](const TextEditingValue& text) { url = text; }).With(Grow()),
      Button("种子").With(Enabled(picker->CanOpenFiles())).OnClick([scope, picker, model, url] {
        scope.Launch([picker, model, url]() -> Task<void> {
          FilePickerFilter filter{.name = "Torrent", .extensions = {"torrent"}};
          auto file = co_await picker->OpenFileAsync(std::move(filter));
          if (file && file->AsFile()) {
            url = TextEditingValue::FromText(file->AsFile()->Path());
            model->grants.push_back(*file);
          }
        });
      }),
    }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center)),
    TextField(name).Label("文件名").Placeholder("留空时从地址提取")
        .OnChanged([name](const TextEditingValue& text) { name = text; }),
    Row {
      TextField(model->folder).Label("保存位置")
          .OnChanged([model](const TextEditingValue& text) { model->folder = text; }).With(Grow()),
      Button("浏览").With(Enabled(picker->CanOpenDirectories(true))).OnClick([scope, picker, model] {
        scope.Launch([picker, model]() -> Task<void> {
          auto selected = co_await picker->OpenDirectoryAsync(true);
          if (selected && selected->AsFile()) {
            model->folder = TextEditingValue::FromText(selected->AsFile()->Path());
            model->grants.push_back(*selected);
          }
        });
      }),
    }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center)),
    Switch("高级选项", advanced).OnChanged([advanced](bool value) { advanced = value; }),
    !advanced.Get() ? View{} : View(Column {
      Row {
        OptionField(fields, "split", "连接数 1–64").With(Grow()),
        OptionField(fields, "max-download-limit", "限速，如 2M").With(Grow()),
      }.With(Spacing(12)),
      TextField(mirrors).Label("同一文件的镜像地址，每行一个")
          .LineLimits(TextFieldLineLimits::MultiLine(2, 5))
          .OnChanged([mirrors](const TextEditingValue& text) { mirrors = text; }),
      OptionField(fields, "checksum", "文件校验，如 sha-256=…"),
      OptionField(fields, "all-proxy", "代理服务器"),
      OptionField(fields, "user-agent", "User-Agent"),
      OptionField(fields, "referer", "Referer"),
      OptionField(fields, "select-file", "BT 文件编号，如 1-3,5"),
      Row {
        Select(modes, mode, [](const std::string& s) { return Text(s).Key(s); })
            .Label("媒体类型").OnChanged([mode](std::size_t i) { mode = i; }).With(Grow()),
        Select(formats, format, [](const std::string& s) { return Text(s).Key(s); })
            .Label("媒体格式").OnChanged([format](std::size_t i) { format = i; }).With(Grow()),
      }.With(Spacing(12)),
      OptionField(fields, "media-video", "视频轨道 ID 或 best"),
      OptionField(fields, "media-audio", "音轨 ID 或语言"),
      OptionField(fields, "media-subtitles", "字幕 ID 或语言"),
      OptionField(fields, "media-record-time", "直播录制秒数"),
    }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Stretch))),
    Row {
      Spacer(),
      Chip(model->reviewing.empty() ? "取消" : "忽略链接").OnChanged([model](bool) {
        if (!model->reviewing.empty()) service->dismiss(std::exchange(model->reviewing, {}));
        model->adding = false;
        model->error = std::string{};
      }),
      Button("开始下载").OnClick([=] {
        auto link = url->text;
        const bool magnet = link.starts_with("magnet:?");
        const bool ed2k = link.starts_with("ed2k://|file|");
        if (!link.starts_with("http://") && !link.starts_with("https://") &&
            !link.starts_with("sftp://") && !magnet && !ed2k && !isTorrent(link)) {
          model->error = std::string("请输入支持的下载地址或选择种子文件");
          return;
        }
        Options options;
        if (advanced.Get()) {
          for (const auto& [key, field] : fields.Get()) options[key] = field.text;
          options["mirrors"] = mirrors->text;
          options["media"] = modes[mode.Get()];
          options["media-format"] = formats[format.Get()];
        }
        auto file = name->text;
        if (file.empty()) {
          auto base = link.substr(0, link.find_first_of("?#"));
          file = base.substr(base.rfind('/') + 1);
          if (magnet) file = std::format("Magnet-{:x}", std::hash<std::string>{}(link));
          if (isTorrent(link)) file = displayPath(asPath(link).stem());
          if (ed2k) file = link.substr(13, link.find('|', 13) - 13);
          if (base.ends_with(".m3u8") || base.ends_with(".mpd"))
            file = displayPath(asPath(file).stem()) + "." + formats[advanced.Get() ? format.Get() : 0];
          if (file.empty()) file = "download";
        }
        auto folder = asPath(model->folder->text);
        if (!folder.is_absolute() || file == "." || file == ".." ||
            file.find_first_of("/\\:\r\n") != std::string::npos) {
          model->error = std::string("请使用绝对目录和有效的文件名");
          return;
        }
        service->add(link, folder / asPath(file), std::move(options), std::exchange(model->reviewing, {}));
        model->error = std::string{};
        model->filter = 0;
        model->query = TextEditingValue{};
        model->adding = false;
      }),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
  }.With(Spacing(15), Padding(22), CornerRadius(16), Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View TaskRow(ModelPtr model, Id id) {
  if (!model->rows.contains(id)) return View{};
  const auto& row = model->rows.at(id).Get();
  const auto& s = row.status;
  const auto& c = UseTheme().colors;
  auto ratio = s.total ? std::min(1.0F, float(s.completed) / float(s.total)) : std::clamp(s.mediaProgress, 0.F, 1.F);
  auto desc = std::string(titles[group(s.state)]);
  if (s.state == Status::failed) desc = "失败 · " + s.errorCode;
  if (s.state == Status::removed) desc = "已取消";
  if (s.state == Status::downloading) desc += "   " + bytes(s.speed) + "/s";
  if (!s.phase.empty()) desc += "  " + s.phase;
  auto size = s.total ? bytes(s.completed) + "  /  " + bytes(s.total) : bytes(s.completed);
  if (s.speed && s.total > s.completed) {
    auto remaining = (s.total - s.completed) / s.speed;
    size += std::format("    剩余 {}:{:02}", remaining / 60, remaining % 60);
  }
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
        Text(s.total || ratio > 0 ? std::format("{:.0f}%", ratio * 100) : "—"),
      }.With(Foreground(c.on_surface_variant), FontSize(12)),
      Text(displayPath(row.path.parent_path())).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis)
          .With(FontSize(12), Foreground(c.on_surface_variant)),
    }.With(Spacing(8), Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
    Column {
      row.active() ? (s.state == Status::paused ? ActionButton(id, Action::resume, "继续", c.primary)
                                                : ActionButton(id, Action::pause, "暂停", c.primary))
                   : (s.state == Status::complete ? View{} : ActionButton(id, Action::retry, "重试", c.primary)),
      row.active() ? ActionButton(id, Action::cancel, "取消", c.error)
                   : ActionButton(id, Action::forget, "移除记录", c.on_surface_variant),
    }.With(CrossAlign(CrossAxisAlignment::Center)),
  }.With(Padding(18), Spacing(16), Background(c.surface), CornerRadius(14), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View StatusBar(ModelPtr model) {
  auto scope = UseTaskScope();
  const auto& c = UseTheme().colors;
  return Row {
    Text("↓  " + bytes(model->rate.Get()) + "/s").With(Foreground(c.primary)),
    Spacer(),
    Text("0.1.0   ·   查看更新 ↗").With(Foreground(c.on_surface_variant), Focusable(true))
        .OnClick([scope, model] {
          scope.Launch([model]() -> Task<void> {
            if (!(co_await RunWorker(startup.openReleases)))
              model->error = std::string("请访问 github.com/FarnaHerry/rivulo/releases");
          });
        }),
  }.With(FontSize(13), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View Desktop(ModelPtr model, huxerui::State<bool> dark) {
  const auto& c = UseTheme().colors;
  auto window = UseWindow();
  auto app = UseApplication();
  auto toast = UseToast();
  auto scope = UseTaskScope();
  auto notifications = app.LocalNotifications();
  Lifecycle([=] {
    model->window = window;
    model->notify = [toast, scope, notifications](Id id, std::string message) {
      toast.Show(message);
      if (notifications.Capabilities().can_show) {
        scope.Launch([notifications, id, message]() -> Task<void> {
          co_await notifications.ShowAsync({
              .identifier = "rivulo." + std::to_string(id), .title = "Rivulo", .body = message});
        });
      }
    };
    if (std::getenv("RIVULO_UI_SMOKE")) {
      scope.Launch([app]() -> Task<void> {
        co_await Delay(std::chrono::milliseconds(1800));
        app.Quit();
      });
    }
    return [model] { model->window.reset(); model->notify = {}; };
  });
  bool tray = app.SystemTray().IsAvailable();
  Lifecycle([window, tray] { if (!tray) window.Show(); }, tray);
  window.OnMinimizeRequest([window, tray] {
    if (tray) window.Hide();
    return tray;
  }, tray);
  const int filter = model->filter;
  const bool wide = UseViewportClass() == ViewportClass::Expanded;
  (void)model->revision.Get();
  std::array<int, 6> counts{};
  std::vector<Id> visible;
  for (const auto& [id, item] : model->summaries) {
    int index = item.group;
    ++counts[0];
    ++counts[index];
    if ((!filter || index == filter) && item.name.contains(model->query->text)) visible.push_back(id);
  }
  if (!model->newest.Get()) std::ranges::reverse(visible);
  return Row {
    Column {
      Row {
        Image(icon).With(Frame{36, 36}),
        Head("Rivulo", 22, c.on_surface),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
      Spacer().With(Grow(0), Frame{.height = 14}),
      Button("＋  新建下载").OnClick([model] { model->adding = true; }),
      model->proposed->empty() || model->adding.Get() ? View{} :
          View(Button("确认外部链接").OnClick([model] {
            model->reviewing = model->proposed.Get();
            model->proposed = std::string{};
            model->adding = true;
          })),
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
      model->error->empty() ? View{} : View(Text(model->error).With(Foreground(c.error)).OnClick([model] {
        model->error = std::string{};
      })),
      model->adding.Get() ? View(ScrollView {NewTask(model)}.With(Grow())) :
      visible.empty() ? View(Column {
        Spacer(),
        Text(counts[0] ? "没有符合条件的任务" : "还没有下载任务，点击「新建下载」开始").Align(TextAlign::Center).With(Foreground(c.on_surface_variant)),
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
          context.Provide(model);
          auto app = UseApplication();
          auto tray = app.SystemTray();
          auto show = [model] { if (model->window) model->window->Activate(); };
          tray.OnActivate(show);
          tray.Show(icon, {
              .tooltip = "Rivulo",
              .menu = {MenuItem("显示窗口", show), MenuItem("退出", [app] { app.Quit(); })},
          });
          auto scope = UseApplicationTaskScope();
          service = std::make_unique<DownloadService>(startup.exe, startup.root,
              [scope, weak = std::weak_ptr<Model>(model)](Change change) {
                scope.Post([weak, change = std::move(change)]() mutable {
                  auto target = weak.lock();
                  if (!target) return;
                  if (change.task) target->update(std::move(*change.task));
                  else if (change.forgotten) {
                    target->rows.erase(change.forgotten);
                    target->summaries.erase(change.forgotten);
                    ++target->revision;
                  } else if (!change.proposed.empty()) target->proposed = change.proposed;
                  else target->error = change.error;
                });
              }, true);
        }},
    },
};

export int run(const fs::path& exe, const fs::path& root, const fs::path& downloads, bool (*openReleases)()) {
  startup = {exe, root, downloads, openReleases};
  int code = RunApplication();
  service.reset();
  return code;
}
}
