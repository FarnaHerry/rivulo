export module rivulo.ui;

import std;
import huxerui;
import rivulo.updates;
import rivulo.download_service;
import rivulo.art;
import app.resources;
import rivulo.desktop;

namespace rivulo::ui {
using namespace huxerui;
using Status = rivulo::State;
using Id = std::uint64_t;

namespace msg = ::app::strings;

auto UseGroups() {
  return std::array{UseString(msg::all), UseString(msg::active), UseString(msg::finished)};
}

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
  fs::path program;
  desktop::Browser browser;
  bool background = false;
  bool packaged = false;
};
Startup startup;
std::unique_ptr<DownloadService> service;

const auto& icon = ::app::images::rivulo;

using Fields = std::map<std::string, TextEditingValue>;

struct Draft {
  huxerui::State<TextEditingValue> url{TextEditingValue{}}, name{TextEditingValue{}}, mirrors{TextEditingValue{}};
  huxerui::State<bool> advanced{false};
  huxerui::State<Fields> fields{Fields{}};
  huxerui::State<std::size_t> mode{0}, format{0};
};

enum class SortField { added, name, size };
enum class DesktopPage { tasks, monitor, extensions, settings };
enum class SettingsPage { general, downloads, network, bt, ed2k, about };

struct SortOrder {
  SortField field = SortField::added;
  bool descending = true;
  bool operator==(const SortOrder&) const = default;
};

struct Model {
  updates::Session updates;
  Draft draft;
  huxerui::State<std::size_t> browser{static_cast<std::size_t>(startup.browser)};
  huxerui::State<desktop::Installation> installation{desktop::Installation{}};

  fs::path capture, suggestedName;
  std::uint64_t browserSize = 0;
  bool standalone = false;
  fs::path activeOffer;
  std::optional<WindowHandle> reviewWindow;
  bool systemRequest() const {
    return isTorrent(reviewing) || reviewing.starts_with("magnet:") || reviewing.starts_with("ed2k:");
  }
  void leaveForm(bool ignore = false) {
    if (!reviewing.empty()) {
      if (ignore || !capture.empty() || systemRequest())
        service->dismiss(std::exchange(reviewing, {}), std::exchange(capture, {}));
      else proposed = std::exchange(reviewing, {});
    }
    adding = false;
  }
  std::optional<WindowHandle> window;
  bool retired = false;
  bool quitting = false;
  std::optional<ToastHandle> toastHost;
  LayerId visibleToast = 0;
  std::string deferredToast;

  void toast(std::string message) {
    if (message.empty()) return;
    if (!toastHost || !window || window->LifecycleState() == WindowLifecycleState::Background) {
      deferredToast = std::move(message);
      return;
    }
    if (visibleToast) toastHost->Dismiss(visibleToast);
    visibleToast = toastHost->Show(std::move(message), ToastOptions{3.5});
  }

  huxerui::State<std::string> proposed{std::string{}};
  std::string reviewing;
  huxerui::State<Preferences> prefs{Preferences{}};
  huxerui::State<DesktopPage> page{DesktopPage::tasks};
  huxerui::State<SettingsPage> settingsPage{SettingsPage::general};
  huxerui::State<EngineReport> engine{EngineReport{EngineCommand::status}};
  huxerui::State<bool> operating{false};
  bool inspecting = false;
  huxerui::State<bool> loaded{false};
  huxerui::State<bool> associating{false};
  huxerui::State<desktop::Associations> handlers{desktop::Associations{}};
  huxerui::State<bool> checkingHandlers{false};
  std::chrono::steady_clock::time_point revealUntil{};

  void change(auto mutation) {
    if (!loaded.Get()) return;
    auto next = prefs.Get();
    mutation(next);
    if (next == prefs.Get()) return;
    prefs = next;
    service->savePreferences(std::move(next));
  }

  std::string folderName() const {
    return prefs->folder.empty() ? displayPath(startup.downloads) : prefs->folder;
  }

  void requestRemoval(Id id = 0) {
    deleteFiles = false;
    removing = id;
  }

  void begin(std::string link = {}) {
    if (adding.Get() || removing.Get() || !loaded.Get()) return;
    details = 0;
    reviewing = std::move(link);
    draft = Draft{};
    draft.url = TextEditingValue::FromText(reviewing);
    if (!reviewing.empty() && !capture.empty())
      draft.name = TextEditingValue::FromText(displayPath(suggestedName));
    draft.fields = Fields{{"split", TextEditingValue::FromText(std::to_string(prefs->connections))}};
    folder = TextEditingValue::FromText(folderName());
    adding = true;
  }
  std::function<void(const Download&)> notify;
  std::string saveError, removeError, captureExpired, reviewFailed, engineBlocked;
  struct Summary {
    int group;
    Status status;
    std::uint64_t size;
    std::string name, sortName;
  };
  std::map<Id, Summary, std::greater<>> summaries;
  huxerui::State<bool> adding{false};
  huxerui::State<Id> details{0};
  huxerui::State<Id> removing{0};
  huxerui::State<bool> deleteFiles{false};
  huxerui::State<TextEditingValue> folder{TextEditingValue::FromText(displayPath(startup.downloads))};
  std::vector<FileReference> grants;

  std::map<Id, huxerui::State<Download>, std::greater<>> rows;
  huxerui::State<unsigned> revision{0};
  huxerui::State<int> filter{0};
  huxerui::State<TextEditingValue> query{TextEditingValue{}};
  huxerui::State<SortOrder> order{SortOrder{}};
  huxerui::State<std::uint64_t> rate{0};

  void update(Download row, bool restored) {
    auto id = row.id;
    if (removing.Get() == id && row.active()) requestRemoval();
    auto it = rows.find(id);
    auto& summary = summaries[id];
    if (it == rows.end() || summary.status != row.status.state || summary.size != row.status.total ||
        it->second->path != row.path) {
      auto name = filename(row);
      auto key = name;
      for (char& ch : key) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
      summary = {row.active() ? 1 : row.status.state == Status::complete ? 2 : 0,
                 row.status.state, row.status.total, std::move(name), std::move(key)};
      ++revision;
    }
    if (!restored && notify && (row.status.state == Status::failed ||
        (row.status.state == Status::complete && it != rows.end() && it->second->status.state != Status::complete)))
      notify(row);
    if (it == rows.end()) {
      rows.emplace(row.id, huxerui::State<Download>(row));
      rate += row.status.speed;
    } else {
      auto old = it->second->status;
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


Indication feedback(Color color) {
  auto hover = color, press = color;
  hover.alpha = 0.08F;
  press.alpha = 0.16F;
  return Indication{.focus = IndicationLayer{.border = Border{color, 1.5F}},
                    .hover = IndicationLayer{.fill = hover}, .press = IndicationLayer{.fill = press}};
}

View OptionField(huxerui::State<Fields> fields, std::string key, std::string label) {
  auto initial = fields->contains(key) ? fields->at(key) : TextEditingValue{};
  return TextField(initial).Variant(TextFieldVariant::Outlined).Label(label)
      .OnChanged([fields, key](const TextEditingValue& value) {
        fields.Update([&](Fields& options) { options[key] = value; });
      });
}

// Reserve space inside the scrolling content so the thumb never covers a field or card.
constexpr EdgeInsets railGutter{.right = 14};

ScrollBar UseScrollRail() {
  const auto& theme = UseTheme();
  auto style = ScrollBarStyle::Default();
  style.thickness = 4;
  style.margin = 3;
  style.minimum_thumb_extent = 32;
  style.track_color = theme.colors.on_surface;
  style.track_color.alpha = 0.08F;
  style.thumb_color = theme.colors.on_surface;
  style.thumb_color.alpha = 0.55F;
  style.fade_in_duration = theme.motion.reduced_motion ? 0 : theme.motion.fast;
  style.fade_out_duration = theme.motion.reduced_motion ? 0 : theme.motion.normal;
  return ScrollBar{style};
}

std::string fileLabel(const fs::path& path) {
  auto suffix = path.extension().u8string();
  std::string ext(suffix.begin(), suffix.end());
  ext = ext.size() > 1 && ext.size() <= 5 && std::ranges::all_of(ext, [](unsigned char ch) {
    return ch < 128;
  }) ? ext.substr(1) : "FILE";
  for (char& ch : ext) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  return ext;
}

std::string displaySource(const std::string& url);

constexpr float editorWidth = 590, editorHeight = 374, expandedHeight = 600, editorTitleHeight = 48;

View rule(const ColorScheme& c);

[[huxerui::composable]]
View NewTask(ModelPtr model) {
  auto [url, name, mirrors, advanced, fields, mode, format] = model->draft;
  const bool captured = model->standalone;
  const std::vector<std::string> modes{"auto", "file", "hls", "dash"};
  const std::vector<std::string> formats{"mp4", "mkv"};
  auto picker = UseService<FilePicker>();
  auto scope = UseTaskScope();
  const auto& c = UseTheme().colors;
  const auto invalidUrl = UseString(msg::invalidUrl), invalidPath = UseString(msg::invalidPath);
  const auto invalidCount = UseString(msg::invalidCount);
  auto title = UseString(captured ? msg::browserDownload : model->reviewing.empty() ? msg::newTask : msg::review);
  auto heading = Row {
    Image(icon).With(Frame{26, 26}), Head(title, 16, c.on_surface).With(Grow()),
  }.With(Spacing(10), Grow(), CrossAlign(CrossAxisAlignment::Center));
  auto source = captured ? TextEditingValue{} : url.Get();
  if (captured) {
    // The original URL stays locked, including any private query string.
    auto origin = displaySource(model->reviewing);
    origin = origin.substr(0, origin.find('/', origin.find("://") + 3));
    if (model->browserSize) origin += "   ·   " + bytes(model->browserSize);
    source = TextEditingValue::FromText(origin);
  }
  // Outlined fields reserve space above the border for the floating label.
  // Align the picker with the bottom of the 36 dp editor, excluding that inset.
  const Frame pickerFrame{.width = 88, .height = 36};
  return Column {
    captured ? View(WindowTitleBar {heading}.With(Frame{.height = editorTitleHeight},
        Padding(EdgeInsets::Symmetric(18, 0)), CrossAlign(CrossAxisAlignment::Center))) :
        View(Row {
          heading,
          IconButton(symbol(Glyph::close), UseString(msg::close)).OnClick([model] { model->leaveForm(); }),
        }.With(Frame{.height = editorTitleHeight}, Padding(EdgeInsets::Symmetric(18, 0)),
               CrossAlign(CrossAxisAlignment::Center))),
    rule(c),
    Column {
      ScrollView {
        Column {
          Row {
            TextField(source).Variant(TextFieldVariant::Outlined)
                .Label(UseString(captured ? msg::taskSource : isTorrent(url->text) ? msg::torrentType : msg::url))
                .Placeholder(UseString(msg::urlHint)).LeadingIcon(symbol(Glyph::link))
                .InputConfiguration({.read_only = captured})
                .OnChanged([url, captured](const TextEditingValue& text) { if (!captured) url = text; }).With(Grow()),
            captured ? View{} : View(Button(UseString(msg::torrent)).With(pickerFrame, Enabled(picker->CanOpenFiles())).OnClick([scope, picker, model, url] {
              scope.Launch([picker, model, url]() -> Task<void> {
                FilePickerFilter filter{.name = "Torrent", .extensions = {"torrent"}};
                auto file = co_await picker->OpenFileAsync(std::move(filter));
                if (file && file->AsFile()) {
                  url = TextEditingValue::FromText(file->AsFile()->Path());
                  model->grants.push_back(*file);
                }
              });
            })),
          }.With(Spacing(12), CrossAlign(CrossAxisAlignment::End)),
          TextField(name).Variant(TextFieldVariant::Outlined).Label(UseString(msg::filename)).Placeholder(UseString(msg::nameHint))
              .OnChanged([name](const TextEditingValue& text) { name = text; }),
          Row {
            TextField(model->folder).Variant(TextFieldVariant::Outlined).Label(UseString(msg::folder))
                .OnChanged([model](const TextEditingValue& text) { model->folder = text; }).With(Grow()),
            Button(UseString(msg::browse)).With(pickerFrame, Enabled(picker->CanOpenDirectories(true))).OnClick([scope, picker, model] {
              scope.Launch([picker, model]() -> Task<void> {
                auto selected = co_await picker->OpenDirectoryAsync(true);
                if (selected && selected->AsFile()) {
                  model->folder = TextEditingValue::FromText(selected->AsFile()->Path());
                  model->grants.push_back(*selected);
                }
              });
            }),
          }.With(Spacing(12), CrossAlign(CrossAxisAlignment::End)),
          Switch(UseString(msg::advanced), advanced).OnChanged([advanced, captured, model](bool value) {
            advanced = value;
            if (captured && model->window)
              (void)model->window->SetClientSize({editorWidth, value ? expandedHeight : editorHeight});
          }),
          !advanced.Get() ? View{} : View(Column {
            Row {
              OptionField(fields, "split", UseString(msg::connections)).With(Grow()),
              OptionField(fields, "max-download-limit", UseString(msg::limit)).With(Grow()),
            }.With(Spacing(12)),
            TextField(mirrors).Variant(TextFieldVariant::Outlined).Label(UseString(msg::mirrors))
                .LineLimits(TextFieldLineLimits::MultiLine(2, 5))
                .OnChanged([mirrors](const TextEditingValue& text) { mirrors = text; }),
            OptionField(fields, "checksum", UseString(msg::checksum)),
            OptionField(fields, "all-proxy", UseString(msg::proxy)),
            OptionField(fields, "user-agent", "User-Agent"),
            OptionField(fields, "referer", "Referer"),
            OptionField(fields, "select-file", UseString(msg::fileIds)),
            Row {
              Column {
                Text(UseString(msg::media)).With(FontSize(13), Foreground(c.on_surface_variant)),
                Select(modes, mode, [](const std::string& s) { return Text(s).Key(s); })
                    .Label(UseString(msg::media)).OnChanged([mode](std::size_t i) { mode = i; }),
              }.With(Grow(), Spacing(6), CrossAlign(CrossAxisAlignment::Stretch)),
              Column {
                Text(UseString(msg::format)).With(FontSize(13), Foreground(c.on_surface_variant)),
                Select(formats, format, [](const std::string& s) { return Text(s).Key(s); })
                    .Label(UseString(msg::format)).OnChanged([format](std::size_t i) { format = i; }),
              }.With(Grow(), Spacing(6), CrossAlign(CrossAxisAlignment::Stretch)),
            }.With(Spacing(12)),
            OptionField(fields, "media-video", UseString(msg::video)),
            OptionField(fields, "media-audio", UseString(msg::audio)),
            OptionField(fields, "media-subtitles", UseString(msg::subtitles)),
            OptionField(fields, "media-record-time", UseString(msg::record)),
          }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Stretch))),
        }.With(Padding(railGutter), Spacing(14), CrossAlign(CrossAxisAlignment::Stretch)),
      }.With(UseScrollRail(), Grow()),
      Row {
        Spacer(),
        captured ? View(Theme(ThemeDefinition{}.Set(ButtonStyle{
            .background = c.surface, .label_style = {Font::System(14), c.on_surface_variant},
            .indication = feedback(c.primary)}),
          Button(UseString(msg::cancel)).OnClick([model] {
            if (model->window && !model->capture.empty()) model->window->Close();
          }))) : View{},
        Theme(ThemeDefinition{}.Set(ButtonStyle{
            .background = c.background, .label_style = {Font::System(14), c.on_surface},
            .indication = feedback(c.primary)}),
          Button(UseString(model->reviewing.empty() || model->systemRequest() ? msg::cancel :
              model->capture.empty() ? msg::ignore : msg::browserResume)).OnClick([model, captured] {
            if (captured && model->window) {
              if (model->capture.empty()) return;
              service->dismiss(std::exchange(model->reviewing, {}), std::exchange(model->capture, {}), true);
              model->window->Close();
            }
            else model->leaveForm(true);
          })),
        Button(UseString(msg::start)).OnClick([=] {
          if (captured && model->capture.empty()) return;
          auto link = captured ? model->reviewing : url->text;
          if (auto first = link.find_first_not_of(" \r\n\t"); first != std::string::npos)
            link = link.substr(first, link.find_last_not_of(" \r\n\t") - first + 1);
          const bool magnet = link.starts_with("magnet:?");
          const bool ed2k = link.starts_with("ed2k://|file|");
          if (!link.starts_with("http://") && !link.starts_with("https://") &&
              !link.starts_with("sftp://") && !magnet && !ed2k && !isTorrent(link)) {
            model->toast(invalidUrl);
            return;
          }
          Options options{{"split", std::to_string(model->prefs->connections)}};
          if (advanced.Get()) {
            for (const auto& [key, field] : fields.Get()) if (!field.text.empty()) options[key] = field.text;
            const auto& split = options.at("split");
            int count = 0;
            auto end = split.data() + split.size();
            auto parsed = std::from_chars(split.data(), end, count);
            if (parsed.ec != std::errc{} || parsed.ptr != end || count < 1 || count > 64) {
              model->toast(invalidCount);
              return;
            }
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
            model->toast(invalidPath);
            return;
          }
          auto capture = model->reviewing.empty() ? fs::path{} : std::exchange(model->capture, {});
          service->add(link, folder / asPath(file), std::move(options), std::exchange(model->reviewing, {}), capture);
          model->page = DesktopPage::tasks;
          model->filter = 0;
          model->query = TextEditingValue{};
          model->adding = false;
          if (captured && model->window) model->window->Close();
        }),
      }.With(Padding(railGutter), Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
    }.With(Grow(), Spacing(14), Padding(EdgeInsets::Symmetric(22, 18)), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(captured ? Frame{} : Frame{.width = editorWidth, .height = advanced.Get() ? expandedHeight : editorHeight},
         CornerRadius(captured ? 0 : 16), Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

std::string UseTaskState(Status status) {
  if (status == Status::failed) return UseString(msg::failed);
  if (status == Status::removed) return UseString(msg::cancelled);
  return UseString(std::array{msg::all, msg::downloading, msg::waiting, msg::paused,
                              msg::finished, msg::other}[group(status)]);
}

std::string displaySource(const std::string& url) {
  if (isTorrent(url)) return url;
  if (url.starts_with("magnet:?")) return "Magnet";
  if (url.starts_with("ed2k:")) return "ED2K";
  auto source = url.substr(0, url.find_first_of("?#"));
  auto scheme = source.find("://");
  if (scheme != std::string::npos) {
    auto start = scheme + 3;
    auto at = source.rfind('@', source.find('/', start));
    if (at != std::string::npos && at >= start) source.erase(start, at - start + 1);
  }
  return source;
}

[[huxerui::composable]]
View TaskDetails(ModelPtr model) {
  auto id = model->details.Get();
  if (!model->rows.contains(id)) return View{};
  const auto& row = model->rows.at(id).Get();
  const auto& s = row.status;
  const auto& c = UseTheme().colors;
  auto field = [&](std::string label, std::string value) {
    return Row {
      Text(label).With(Frame{.width = 98}, FontSize(13), Foreground(c.on_surface_variant)),
      Text(value).With(Grow(), FontSize(14), Foreground(c.on_surface)),
    }.With(Spacing(12));
  };
  return Column {
    Row {
      Head(UseString(msg::taskDetails) + "  #" + std::to_string(id), 20, c.on_surface),
      Spacer(),
      IconButton(symbol(Glyph::close), UseString(msg::close)).OnClick([model] { model->details = 0; }),
    }.With(CrossAlign(CrossAxisAlignment::Center)),
    ScrollView {
      Column {
        field(UseString(msg::filename), filename(row)),
        field(UseString(msg::taskStatus), UseTaskState(s.state) + (s.phase.empty() ? "" : " · " + s.phase)),
        field(UseString(msg::taskProgress), bytes(s.completed) + " / " + (s.total ? bytes(s.total) : "—")),
        field(UseString(msg::taskSpeed), bytes(s.speed) + "/s"),
        s.state == Status::downloading
            ? View(field(UseString(msg::taskConnections), std::to_string(s.connections))) : View{},
        field(UseString(msg::taskPath), displayPath(row.knownOutput() ? row.path : row.path.parent_path())),
        field(UseString(msg::taskSource), displaySource(row.url)),
        row.gid.empty() ? View{} : View(field("GID", row.gid)),
        s.state == Status::failed && !s.errorCode.empty() ? View(field(UseString(msg::taskError), s.errorCode)) : View{},
      }.With(Padding(railGutter), Spacing(16), CrossAlign(CrossAxisAlignment::Stretch)),
    }.With(UseScrollRail(), Grow()),
  }.With(Frame{.width = 548, .height = 382}, Spacing(18), Padding(22), CornerRadius(16),
         Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View RemoveTask(ModelPtr model) {
  const auto id = model->removing.Get();
  if (!model->rows.contains(id)) return View{};
  const auto& row = model->rows.at(id).Get();
  const auto& c = UseTheme().colors;
  const bool allowed = row.knownOutput() && !row.files.empty();
  const bool erase = allowed && model->deleteFiles.Get();
  const auto path = displayPath(row.path);
  return Column {
    Head(UseString(msg::removeTitle), 19, c.on_surface),
    Text(path).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis)
        .With(Foreground(c.on_surface_variant), FontSize(14), Tooltip(path)),
    Checkbox(UseString(msg::deleteFiles), model->deleteFiles).With(Enabled(allowed))
        .OnChanged([model](bool value) { model->deleteFiles = value; }),
    !allowed ? View(Text(UseString(msg::deleteDisabled)).With(Foreground(c.on_surface_variant), FontSize(13))) :
        erase ? View(Text(UseString(msg::deleteWarning)).With(Foreground(c.error), FontSize(13))) : View{},
    Row {
      Spacer(),
      Theme(ThemeDefinition{}.Set(ButtonStyle{
          .background = c.background, .label_style = {Font::System(14), c.on_surface},
          .indication = feedback(c.primary)}),
        Button(UseString(msg::cancel)).OnClick([model] { model->requestRemoval(); })),
      Theme(ThemeDefinition{}.Set(ButtonStyle{
          .background = erase ? c.error : c.primary, .label_style = {Font::System(14), erase ? c.surface : c.on_primary}}),
        Button(UseString(erase ? msg::deleteConfirm : msg::removeOnly)).OnClick([model, id, erase] {
          if (model->removing.Get() != id || model->deleteFiles.Get() != erase) return;
          model->requestRemoval();
          service->command(id, erase ? Action::forgetFiles : Action::forget);
        })),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
  }.With(Frame{.width = 456}, Padding(24), Spacing(15), CornerRadius(16),
         Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View RowActions(ModelPtr model, Id id) {
  if (!model->rows.contains(id)) return View{};
  const auto& row = model->rows.at(id).Get();
  auto scope = UseTaskScope();
  auto clipboard = UseApplication().Clipboard();
  auto show = [scope, model, path = row.path, known = row.knownOutput()](bool reveal, std::string error) {
    scope.Launch([model, path, known, reveal, error]() -> Task<void> {
      auto ok = co_await RunWorker([path, known, reveal] { return desktop::showDownload(path, reveal, known); });
      if (!ok) model->toast(error);
    });
  };
  auto button = [](Glyph glyph, std::string label, bool enabled = true) {
    return IconButton(symbol(glyph), label).With(Enabled(enabled), Tooltip(label));
  };
  auto fileError = UseString(msg::fileError), folderError = UseString(msg::folderError);
  auto copied = UseString(msg::copied), copyFailed = UseString(msg::copyFailed);
  auto command = [id, button](Action action, Glyph glyph, std::string label) -> View {
    return button(glyph, std::move(label)).OnClick([id, action] { service->command(id, action); });
  };
  auto primary = [&]() -> View {
    switch (row.status.state) {
      case Status::complete:
        return button(Glyph::open, UseString(msg::openDownload), row.knownOutput())
            .OnClick([show, fileError] { show(false, fileError); });
      case Status::paused:
        return command(Action::resume, Glyph::play, UseString(msg::resume));
      case Status::failed:
      case Status::removed:
        return command(Action::retry, Glyph::retry, UseString(msg::retry));
      default:
        return command(Action::pause, Glyph::pause, UseString(msg::pause));
    }
  };
  return Row {
    primary(),
    button(Glyph::folder, UseString(msg::revealDownload)).OnClick([show, folderError] { show(true, folderError); }),
    button(Glyph::link, UseString(isTorrent(row.url) ? msg::copyTorrent : msg::copyLink), !row.url.empty())
        .OnClick([model, clipboard, id, copied, copyFailed] {
          if (!model->rows.contains(id)) return;
          const auto& url = model->rows.at(id)->url;
          bool ok = !url.contains('\0') && clipboard->WriteText(url);
          model->toast(ok ? copied : copyFailed);
        }),
    button(Glyph::info, UseString(msg::taskDetails)).OnClick([model, id] { model->details = id; }),
    row.active() ? command(Action::cancel, Glyph::close, UseString(msg::cancelDownload))
                 : View(button(Glyph::forget, UseString(msg::forget)).OnClick([model, id] {
                     model->requestRemoval(id);
                   })),
  }.With(CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TaskRow(ModelPtr model, Id id) {
  if (!model->rows.contains(id)) return View{};
  const auto& row = model->rows.at(id).Get();
  const auto& s = row.status;
  const auto& c = UseTheme().colors;
  auto ratio = s.total ? std::min(1.0F, float(s.completed) / float(s.total)) : std::clamp(s.mediaProgress, 0.F, 1.F);
  const bool dark = UseTheme().brightness == ThemeBrightness::Dark;
  auto accent = c.primary;
  if (s.state == Status::paused) accent = dark ? Color::Rgb(244, 189, 111) : Color::Rgb(154, 90, 15);
  if (s.state == Status::failed) accent = c.error;
  if (s.state == Status::removed || s.state == Status::queued) accent = c.on_surface_variant;
  auto tint = accent;
  tint.alpha = 0.11F;
  auto desc = UseTaskState(s.state);
  if (s.state == Status::downloading) desc += "   " + bytes(s.speed) + "/s";
  if (s.state != Status::failed && !s.phase.empty()) desc += "  " + s.phase;
  auto size = s.total ? bytes(s.completed) + "  /  " + bytes(s.total) : bytes(s.completed);
  if (s.speed && s.total > s.completed) {
    auto remaining = (s.total - s.completed) / s.speed;
    size += std::format("    {} {}:{:02}", UseString(msg::remaining), remaining / 60, remaining % 60);
  }
  auto ext = fileLabel(row.path);
  return Row {
    Text(ext).Align(TextAlign::Center).VerticalAlign(TextVerticalAlign::Center)
        .With(Frame{48.0F, 48.0F}, Background(tint), Foreground(accent),
              FontSize(12.0F), CornerRadius(12.0F)),
    Column {
      Row {
        Head(filename(row), 16, c.on_surface).With(Grow(), Tooltip(filename(row))),
        Row {
          mark(static_cast<Glyph>(group(s.state)), accent, 14),
          Text(desc).LineLimit(1).Overflow(TextOverflow::Ellipsis)
              .With(Frame{.max_width = 154}, Foreground(accent), FontSize(12), Tooltip(desc)),
          s.state == Status::downloading
              ? View(Text("·  " + UseString(msg::taskConnections) + " " + std::to_string(s.connections))
                         .LineLimit(1).With(Foreground(accent), FontSize(12)))
              : View{},
        }.With(Spacing(5), Padding(EdgeInsets::Symmetric(8, 4)), CornerRadius(8), Background(tint),
               CrossAlign(CrossAxisAlignment::Center)),
      }.With(Spacing(12.0F), CrossAlign(CrossAxisAlignment::Center)),
      Theme(ThemeDefinition{}.Set(ProgressBarStyle{
          .height = 5, .track_color = c.outline, .indicator_color = accent, .corner_radius = 2.5F}),
          ProgressBar(ratio)),
      Row {
        Text(s.total || ratio > 0 ? std::format("{:.0f}%", ratio * 100) : "—").With(Foreground(accent)),
        Text(size).LineLimit(1).Overflow(TextOverflow::Ellipsis).With(Grow(), Tooltip(size)),
        RowActions(model, id),
      }.With(Foreground(c.on_surface_variant), FontSize(12), Spacing(8), CrossAlign(CrossAxisAlignment::Center)),
    }.With(Spacing(8), Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Padding(16), Spacing(12), Background(c.surface), CornerRadius(14), CrossAlign(CrossAxisAlignment::Center));
}

using ThemeAction = std::function<void(Appearance)>;

bool isDark(Appearance mode, ThemeBrightness system) {
  return mode == Appearance::dark || (mode == Appearance::system && system == ThemeBrightness::Dark);
}

ThemeAction UseThemeAction(ModelPtr model) {
  auto scene = UseSceneTransition();
  auto system = UseSystemThemeBrightness();
  auto motion = UseTheme().motion;
  return [=](Appearance mode) {
    auto before = model->prefs->appearance;
    auto now = std::chrono::steady_clock::now();
    if (mode == before || now < model->revealUntil || !model->loaded.Get()) return;
    auto apply = [model, mode] { model->change([mode](Preferences& p) { p.appearance = mode; }); };
    if (motion.reduced_motion || isDark(before, system) == isDark(mode, system)) {
      apply();
      return;
    }
    // Match Clash-Flux's click origin, theme timings and re-entry guard.
    model->revealUntil = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(motion.slow + motion.fast));
    scene.RunFromCurrentInteraction(
        TransitionSpec{CircularRevealTransition{}, TweenSpec{motion.slow, Easing::EaseInOut}}, apply);
  };
}

View rule(const ColorScheme& c) {
  return Row {}.With(Frame{.height = 1}, Background(c.outline));
}

[[huxerui::composable]]
View Rate(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto rate = model->rate.Get();
  return Row {
    mark(Glyph::download, c.primary, 16),
    Text(rate ? bytes(rate) + "/s" : "0 B/s").With(FontSize(13), Foreground(c.on_surface_variant)),
  }.With(Spacing(7), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TitleBar(ModelPtr model) {
  const auto& c = UseTheme().colors;
  return WindowTitleBar {
    Image(icon).With(Frame{30, 30}),
    Head("Rivulo", 18, c.on_surface),
    Spacer(),
    Rate(model),
  }.With(Frame{.height = 48}, Padding(EdgeInsets::Symmetric(16, 0)), Spacing(10),
         Background(c.surface), CrossAlign(CrossAxisAlignment::Center));
}

View choiceRow(std::string label, std::vector<std::string> choices, std::size_t selected,
               std::function<void(std::size_t)> change) {
  return Row {
    Text(label).With(FontSize(14), Grow()),
    Select(choices, selected, [](const std::string& text) { return Text(text).Key(text); })
        .OnChanged(std::move(change)).With(Frame{.width = 204}, Semantics{.label = label}),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center));
}

View panel(std::string title, Glyph iconId, View body, const ColorScheme& c, View actions = {}) {
  return Column {
    Row {
      mark(iconId, c.primary),
      Head(title, 16, c.on_surface),
      Spacer(),
      actions,
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
    body,
  }.With(Spacing(16), Padding(20), CornerRadius(14), Background(c.surface),
         CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View Extensions(ModelPtr model) {
  using desktop::Browser;
  using desktop::Result;
  const auto& c = UseTheme().colors;
  auto scope = UseApplicationTaskScope();
  auto clipboard = UseApplication().Clipboard();
  auto state = model->installation;
  auto selected = model->browser;
  auto browser = static_cast<Browser>(selected.Get());
  auto result = state->result;
  bool busy = result == Result::preparing;
  auto copied = UseString(msg::copied), failed = UseString(msg::copyFailed);
  auto missing = UseString(msg::noBrowser), installError = UseString(msg::installError);
  auto openFailed = UseString(msg::openFailed);
  auto prepare = [=](bool store) {
    if (state->result == Result::preparing) return;
    state = desktop::Installation{Result::preparing};
    scope.Launch([state, clipboard, browser, store, model, missing, installError, openFailed, copied, failed]() -> Task<void> {
      auto prepared = co_await RunWorker([browser] {
        auto source = startup.exe.parent_path().parent_path() / "extension";
        return desktop::install(browser, startup.program, source, startup.root);
      });
      if (prepared.result != Result::ready) {
        model->toast(prepared.result == Result::missing ? missing : installError);
        state = desktop::Installation{};
        co_return;
      }
      if (store) prepared.selection.clear();
      const bool copiedPath = !store && clipboard->WriteText(displayPath(prepared.selection));
      bool opened = co_await RunWorker([binary = prepared.binary, browser, store] {
        return desktop::openExtensions(browser, binary, store);
      });
      if (!opened && store) prepared = {};
      if (!opened) model->toast(!store && !copiedPath ? openFailed + " · " + failed : openFailed);
      else if (!store) model->toast(copiedPath ? copied : failed);
      state = std::move(prepared);
    });
  };
  auto path = state->selection;
  auto folderFailed = UseString(msg::extensionFolderError);
  auto copyLabel = UseString(msg::copyExtension), folderLabel = UseString(msg::extensionFolder);
  auto status = busy ? msg::installing : result == Result::idle ? msg::installInfo :
      path.empty() ? msg::storeDone : browser == Browser::firefox ? msg::firefoxDone : msg::installDone;
  auto images = std::array{::app::images::chrome, ::app::images::edge,
                           ::app::images::chromium, ::app::images::firefox};
  return panel(UseString(msg::browserSetup), Glyph::link, Column {
    Row {
      Select(std::array{0, 1, 2, 3}, selected, [images](int i) {
        constexpr std::array names{"Google Chrome", "Microsoft Edge", "Chromium", "Mozilla Firefox"};
        return Row{Image(images[i]).With(Frame{20, 20}), Text(names[i]).With(FontSize(14))}
            .With(Semantics{.label = names[i]}, Spacing(8), CrossAlign(CrossAxisAlignment::Center)).Key(i);
      }).OnChanged([selected, state](std::size_t i) {
        if (state->result == Result::preparing || i == selected.Get()) return;
        selected = i;
        state = desktop::Installation{};
      }).With(Grow(), Enabled(!busy)),
      desktop::storePage(browser).empty() ? View{} : View(Button(UseString(msg::storeInstall))
          .With(Enabled(!busy)).OnClick([prepare] { prepare(true); })),
      Button(UseString(msg::install)).With(Enabled(!busy)).OnClick([prepare] { prepare(false); }),
    }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center)),
    Text(UseString(status)).With(FontSize(13), Foreground(c.on_surface_variant)),
    path.empty() ? View{} : View(Row {
        Text(displayPath(path)).With(FontSize(13), Grow()),
        IconButton(symbol(Glyph::link), copyLabel).With(Tooltip(copyLabel)).OnClick([=] {
          auto ok = clipboard->WriteText(displayPath(path));
          model->toast(ok ? copied : failed);
        }),
        IconButton(symbol(Glyph::folder), folderLabel).With(Tooltip(folderLabel)).OnClick([=] {
          scope.Launch([path, browser, model, folderFailed]() -> Task<void> {
            bool ok = co_await RunWorker([path, browser] {
              return desktop::showDownload(path, browser == Browser::firefox, true);
            });
            if (!ok) model->toast(folderFailed);
          });
        }),
    }.With(Spacing(6), CrossAlign(CrossAxisAlignment::Center))),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c);
}

[[huxerui::composable]]
View ExtensionsPage(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto guide = [&](std::string title, std::string hint) {
    return Column {
      Head(title, 14, c.on_surface),
      Text(hint).With(FontSize(13), Foreground(c.on_surface_variant)),
    }.With(Spacing(4), CrossAlign(CrossAxisAlignment::Stretch));
  };
  return ScrollView {
    Column {
      Extensions(model),
      panel(UseString(msg::extensionUsage), Glyph::info, Column {
        guide(UseString(msg::extensionCapture), UseString(msg::extensionCaptureHint)),
        rule(c),
        guide(UseString(msg::extensionScan), UseString(msg::extensionScanHint)),
        rule(c),
        guide(UseString(msg::extensionManual), UseString(msg::extensionManualHint)),
      }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch)), c),
    }.With(Padding(railGutter), Spacing(14), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(UseScrollRail(), Grow());
}

[[huxerui::composable]]
View EngineSettings(ModelPtr model, SettingsPage section) {
  const auto& c = UseTheme().colors;
  const auto p = model->prefs.Get();
  const auto less = UseString(msg::lessValue), more = UseString(msg::moreValue);
  auto line = [=](std::string label, int Preferences::*field, int low, int high, int step,
                  std::string suffix = {}, std::string zero = {}) {
    int value = p.*field;
    auto adjust = [=](int delta) {
      model->change([=](Preferences& next) { next.*field = std::clamp(next.*field + delta, low, high); });
    };
    return Row {
      Text(label).With(FontSize(14), Grow()),
      IconButton(symbol(Glyph::minus), less + " " + label).With(Enabled(value > low))
          .OnClick([adjust, step] { adjust(-step); }),
      Text(value == 0 && !zero.empty() ? zero : std::to_string(value) + suffix)
          .Align(TextAlign::Center).With(Frame{.width = 104}, FontSize(13), Foreground(c.primary)),
      IconButton(symbol(Glyph::add), more + " " + label).With(Enabled(value < high))
          .OnClick([adjust, step] { adjust(step); }),
    }.With(Spacing(4), CrossAlign(CrossAxisAlignment::Center));
  };
  auto toggle = [&](std::string label, bool Preferences::*field) {
    return Row {
      Text(label).With(Grow(), FontSize(14)),
      Switch(p.*field).OnChanged([model, field](bool on) {
        model->change([=](Preferences& next) { next.*field = on; });
      }),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center));
  };
  auto reset = [&] {
    return Row {
      Spacer(),
      Button(UseString(msg::protocolDefaults)).OnClick([model, section] {
        model->change([section](Preferences& next) {
          const Preferences defaults;
          if (section == SettingsPage::bt) {
            next.peers = defaults.peers;
            next.btUploads = defaults.btUploads;
            next.seedMinutes = defaults.seedMinutes;
            next.btPreview = defaults.btPreview;
            next.dht = defaults.dht;
            next.peerExchange = defaults.peerExchange;
            next.localDiscovery = defaults.localDiscovery;
          } else {
            next.ed2kConnections = defaults.ed2kConnections;
            next.ed2kUploads = defaults.ed2kUploads;
            next.ed2kPortMapping = defaults.ed2kPortMapping;
            next.ed2kPreview = defaults.ed2kPreview;
          }
        });
      }),
    };
  };
  if (section == SettingsPage::bt) {
    std::vector<int> times{-1, 0, 5, 15, 30, 60, 120, 360, 720, 1440};
    auto index = std::ranges::lower_bound(times, p.seedMinutes) - times.begin();
    if (index == times.size() || times[index] != p.seedMinutes)
      times.insert(times.begin() + index, p.seedMinutes);
    auto ratio = UseString(msg::btSeedAuto), off = UseString(msg::btSeedOff), unit = UseString(msg::btMinutes);
    return Column {
      panel(UseString(msg::btOptions), Glyph::download, Column {
        line(UseString(msg::peers), &Preferences::peers, 1, 500, 10),
        line(UseString(msg::btSlots), &Preferences::btUploads, 1, 100, 1),
        rule(c),
        toggle(UseString(msg::previewFirst), &Preferences::btPreview),
        Row {
          Text(UseString(msg::btSeed)).With(Grow(), FontSize(14)),
          Select(times, static_cast<std::size_t>(index), [ratio, off, unit](int value) {
            return Text(value < 0 ? ratio : !value ? off : std::to_string(value) + " " + unit).Key(value + 1);
          }).OnChanged([model, times](std::size_t i) {
            model->change([&](Preferences& next) { next.seedMinutes = times.at(i); });
          }).With(Frame{.width = 180}),
        }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center)),
        Text(UseString(msg::btHint)).With(FontSize(13), Foreground(c.on_surface_variant)),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c),
      panel(UseString(msg::btDiscovery), Glyph::link, Column {
        toggle(UseString(msg::btDht), &Preferences::dht),
        rule(c),
        toggle(UseString(msg::btExchange), &Preferences::peerExchange),
        rule(c),
        toggle(UseString(msg::btLocal), &Preferences::localDiscovery),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c),
      reset(),
    }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch));
  }
  if (section == SettingsPage::ed2k) {
    return Column {
      panel(UseString(msg::edNetwork), Glyph::link, Column {
        line(UseString(msg::edConnections), &Preferences::ed2kConnections, 1, 4096, 10),
        line(UseString(msg::edSlots), &Preferences::ed2kUploads, 1, 1000, 1),
        rule(c),
        toggle(UseString(msg::edMapping), &Preferences::ed2kPortMapping),
        Text(UseString(msg::edGlobalHint)).With(FontSize(13), Foreground(c.on_surface_variant)),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c),
      panel(UseString(msg::edTasks), Glyph::download, toggle(UseString(msg::previewFirst), &Preferences::ed2kPreview), c),
      reset(),
    }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch));
  }
  if (section == SettingsPage::network) {
    const auto seconds = " " + UseString(msg::seconds);
    return panel(UseString(msg::network), Glyph::settings, Column {
      line(UseString(msg::tries), &Preferences::tries, 1, 20, 1),
      line(UseString(msg::retryWait), &Preferences::retryWait, 0, 60, 1, seconds, UseString(msg::automatic)),
      line(UseString(msg::timeout), &Preferences::timeout, 5, 600, 5, seconds),
      line(UseString(msg::splitMiB), &Preferences::splitMiB, 1, 64, 1, " MiB"),
      rule(c),
      Row {
        Spacer(),
        Button(UseString(msg::restoreDefaults)).OnClick([model] {
          model->change([](Preferences& next) {
            const Preferences defaults;
            next.tries = defaults.tries;
            next.retryWait = defaults.retryWait;
            next.timeout = defaults.timeout;
            next.splitMiB = defaults.splitMiB;
          });
        }),
      },
    }.With(Spacing(6), CrossAlign(CrossAxisAlignment::Stretch)), c);
  }
  const auto unlimited = UseString(msg::unlimited);
  std::vector<int> rates{0, 1, 2, 3, 5, 8, 10, 15, 20, 30, 50, 100, 200, 500, 1024};
  auto selected = std::ranges::lower_bound(rates, p.bandwidth) - rates.begin();
  if (selected == rates.size() || rates[selected] != p.bandwidth)
    rates.insert(rates.begin() + selected, p.bandwidth);
  return panel(UseString(msg::queue), Glyph::download, Column {
      line(UseString(msg::concurrent), &Preferences::concurrent, 1, 32, 1),
      rule(c),
      Row {
        Text(UseString(msg::bandwidth)).With(FontSize(14), Grow()),
        Select(rates, static_cast<std::size_t>(selected), [unlimited](int rate) {
          return Text(rate ? std::to_string(rate) + " MiB/s" : unlimited).Key(rate);
        }).OnChanged([model, rates](std::size_t i) {
          model->change([&](Preferences& next) { next.bandwidth = rates.at(i); });
        }).With(Frame{.width = 180}),
      }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center)),
    }.With(Spacing(6), CrossAlign(CrossAxisAlignment::Stretch)), c);
}

[[huxerui::composable]]
View AssociationSettings(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto scope = UseApplicationTaskScope();
  auto refresh = [model, scope] {
    if (model->checkingHandlers.Get()) return;
    model->checkingHandlers = true;
    scope.Launch([model]() -> Task<void> {
      model->handlers = co_await RunWorker([] { return desktop::associations(startup.program); });
      model->checkingHandlers = false;
    });
  };
  Lifecycle([refresh] { refresh(); });
  UseWindow().OnLifecycleChanged([refresh](WindowLifecycleState state) {
    if (state == WindowLifecycleState::Active) refresh();
  });
  const bool busy = model->associating.Get() || model->checkingHandlers.Get();
  auto failed = UseString(msg::associationError), sent = UseString(msg::associationSent);
  auto button = [&](std::size_t index) {
    return Button(UseString(desktop::systemPicker ? msg::openSettings : msg::setHandler))
      .With(Enabled(!busy)).OnClick([=] {
        if (model->associating.Get()) return;
        model->associating = true;
        scope.Launch([model, failed, sent, index, refresh]() -> Task<void> {
          auto ok = co_await RunWorker([index] { return desktop::associate(startup.program, index); });
          model->associating = false;
          if (!ok) model->toast(failed);
          else if (!desktop::systemPicker) {
            model->toast(sent);
            refresh();
          }
        });
      });
  };
  auto refreshLabel = UseString(msg::refreshAssociations);
  auto actions = Row {
    IconButton(symbol(Glyph::retry), refreshLabel).With(Enabled(!busy), Tooltip(refreshLabel)).OnClick(refresh),
    desktop::systemPicker ? View(button(0)) : View{},
  }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center));
  auto row = [&](std::string name, std::size_t index) {
    using desktop::Association;
    auto status = model->handlers.Get().at(index);
    bool linked = status == Association::linked;
    auto label = UseString(linked ? msg::associated : status == Association::unlinked ? msg::notAssociated :
        status == Association::unknown ? msg::associationUnknown : msg::associationChecking);
    auto color = linked ? c.primary : c.on_surface_variant;
    return Row{
        Text(name).With(Grow(), FontSize(14)),
        Row{
          mark(linked ? Glyph::done : status == Association::unlinked ? Glyph::minus : Glyph::info, color, 15),
          Text(label).With(FontSize(13), Foreground(color)),
        }.With(Spacing(6), Padding(EdgeInsets::Symmetric(10, 5)), CornerRadius(8),
               Background(linked ? c.primary_container : c.background), CrossAlign(CrossAxisAlignment::Center)),
        desktop::systemPicker || linked ? View{} : View(button(index)),
    }
        .With(Spacing(10), CrossAlign(CrossAxisAlignment::Center));
  };
  return panel(UseString(msg::openWith), Glyph::link, Column {
    row(UseString(msg::torrentType), 0),
    rule(c),
    row(UseString(msg::magnetType), 1),
    rule(c),
    row(UseString(msg::ed2kType), 2),
    Text(UseString(desktop::systemPicker ? msg::openHint : msg::chooseType)).With(FontSize(13), Foreground(c.on_surface_variant)),
  }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Stretch)), c, actions);
}

[[huxerui::composable]]
View GeneralSettings(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto choose = UseThemeAction(model);
  const auto prefs = model->prefs.Get();
  auto groups = UseGroups();
  auto tray = UseApplication().SystemTray().IsAvailable();
  return Column {
      panel(UseString(msg::interfaceTitle), Glyph::sun, Column {
        choiceRow(UseString(msg::homePage), {groups[0], groups[1], groups[2], UseString(msg::monitor),
            UseString(msg::extensionsTab), UseString(msg::settings)}, static_cast<std::size_t>(prefs.home),
            [model](std::size_t i) {
              model->change([i](Preferences& p) { p.home = static_cast<HomePage>(i); });
            }),
        choiceRow(UseString(msg::appearance), {UseString(msg::system), UseString(msg::light), UseString(msg::dark)},
            static_cast<std::size_t>(prefs.appearance), [choose](std::size_t i) { choose(static_cast<Appearance>(i)); }),
        choiceRow(UseString(msg::language), {UseString(msg::system), "简体中文", "English"},
            static_cast<std::size_t>(prefs.language), [model](std::size_t i) {
              model->change([i](Preferences& p) { p.language = static_cast<Language>(i); });
            }),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c),
      AssociationSettings(model),
      panel(UseString(msg::desktop), Glyph::window, Column {
        Row {
          Text(tray ? UseString(msg::closeToTray) : UseString(msg::noTray)).With(FontSize(14)),
          Spacer(),
          Switch(tray && prefs.closeToTray).With(Enabled(tray)).OnChanged([model](bool on) {
            model->change([on](Preferences& p) { p.closeToTray = on; });
          }),
        }.With(CrossAlign(CrossAxisAlignment::Center)),
        rule(c),
        Row {
          Column {
            Text(UseString(msg::lightweight)).With(FontSize(14)),
            Text(UseString(msg::lightHint)).With(FontSize(12), Foreground(c.on_surface_variant)),
          }.With(Grow(), Spacing(4)),
          Switch(tray && prefs.closeToTray && prefs.lightweight).With(Enabled(tray && prefs.closeToTray))
              .OnChanged([model](bool on) { model->change([on](Preferences& p) { p.lightweight = on; }); }),
        }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center)),
        rule(c),
        Row {
          Text(UseString(msg::notify)).With(FontSize(14)),
          Spacer(),
          Switch(prefs.notifications).OnChanged([model](bool on) {
            model->change([on](Preferences& p) { p.notifications = on; });
          }),
        }.With(CrossAlign(CrossAxisAlignment::Center)),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c),
  }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View DownloadSettings(ModelPtr model) {
  const auto& c = UseTheme().colors;
  const auto prefs = model->prefs.Get();
  auto picker = UseService<FilePicker>();
  auto scope = UseTaskScope();
  const auto folder = model->folderName();
  const auto invalidDir = UseString(msg::invalidDir);
  auto selectFolder = [=] {
    scope.Launch([model, picker, invalidDir]() -> Task<void> {
      auto selected = co_await picker->OpenDirectoryAsync(true);
      if (!selected || !selected->AsFile()) co_return;
      auto path = selected->AsFile()->Path();
      if (!asPath(path).is_absolute()) {
        model->toast(invalidDir);
        co_return;
      }
      model->grants.push_back(*selected);
      model->change([&](Preferences& p) { p.folder = path; });
    });
  };
  return Column {
      panel(UseString(msg::downloads), Glyph::folder, Column {
        Text(UseString(msg::defaultFolder)).With(FontSize(14)),
        Row {
          Text(folder).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis)
              .With(Grow(), FontSize(13), Foreground(c.on_surface_variant), Tooltip(folder)),
          prefs.folder.empty() ? View{} : View(Button(UseString(msg::reset)).OnClick([model] {
            model->change([](Preferences& p) { p.folder.clear(); });
          })),
          Button(UseString(msg::pick)).With(Enabled(picker->CanOpenDirectories(true))).OnClick(selectFolder),
        }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center)),
        rule(c),
        Row {
          Text(UseString(msg::defaultConnections)).With(FontSize(14)),
          Spacer(),
          IconButton(symbol(Glyph::minus), UseString(msg::less)).With(Enabled(prefs.connections > 1))
              .OnClick([model] { model->change([](Preferences& p) { --p.connections; }); }),
          Text(std::to_string(prefs.connections)).Align(TextAlign::Center).With(Frame{.width = 28}),
          IconButton(symbol(Glyph::add), UseString(msg::more)).With(Enabled(prefs.connections < 64))
              .OnClick([model] { model->change([](Preferences& p) { ++p.connections; }); }),
        }.With(Spacing(4), CrossAlign(CrossAxisAlignment::Center)),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c),
      EngineSettings(model, SettingsPage::downloads),
  }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch));
}

bool updateBlocked(const Model& model) {
  return model.quitting || model.adding.Get() || model.reviewWindow ||
         std::ranges::any_of(model.summaries, [](const auto& entry) {
           return entry.second.status == Status::downloading || entry.second.status == Status::queued;
         });
}

[[huxerui::composable]]
View UpdateSettings(ModelPtr model, std::function<void()> releases) {
  using enum updates::Phase;
  const auto& c = UseTheme().colors;
  auto scope = UseApplicationTaskScope();
  auto& session = model->updates;
  auto phase = session.phase.Get();
  const bool busy = phase == checking || phase == downloading || phase == installing;
  const auto checkFailed = UseString(msg::updateCheckFailed);
  const auto downloadFailed = UseString(msg::updateDownloadFailed);
  const auto blocked = UseString(msg::updateBlocked);
  const auto installFailed = UseString(msg::updateInstallFailed);
  auto action = UseString(phase == checking ? msg::updateChecking : phase == available
      ? (session.native ? msg::updateDownload : msg::updateReleases) : phase == ready ? msg::updateInstall
      : phase == installing ? msg::installing : phase == downloading ? msg::updateDownloading : msg::update);
  if (phase == downloading) action += " " + std::to_string(session.percent.Get()) + "%";
  auto perform = [=] {
    if (busy || model->updates.phase.Get() != phase) return;
    if (phase == available && !model->updates.native) return releases();
    scope.Launch([=]() -> Task<void> {
      auto& update = model->updates;
      if (phase != update.phase.Get()) co_return;
      if (phase == ready) {
        if (updateBlocked(*model)) {
          model->toast(blocked);
          co_return;
        }
        if (!(co_await update.apply([model] { return !updateBlocked(*model); })))
          model->toast(update.phase.Get() == ready ? blocked : installFailed);
      } else if (phase == available) {
        if (!(co_await update.download())) model->toast(downloadFailed);
      } else if (!(co_await update.check())) model->toast(checkFailed);
    });
  };
  auto label = std::string(updates::version);
  if (session.release) label += "  →  " + session.release->version.ToString();
  else label += phase == current ? "  ·  " + UseString(msg::updateCurrent) : "  ·  MIT";
  return Column {
    Row {
      Image(icon).With(Frame{32, 32}),
      Text(label).With(FontSize(13), Foreground(c.on_surface_variant), Grow()),
      busy ? View(Text(action).With(FontSize(14), Foreground(c.primary), Padding(EdgeInsets::Symmetric(12, 8))))
           : View(Button(action).OnClick(perform)),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
    phase == downloading ? View(ProgressBar(session.percent.Get() / 100.0F)) : View{},
    session.native ? View{} : View(Text(UseString(session.managed ? msg::updateManaged : msg::updateManual))
        .With(FontSize(12), Foreground(c.on_surface_variant))),
    Row {
      Text(UseString(msg::updateStartup)).With(FontSize(14), Grow()),
      Switch(model->prefs->checkUpdates).OnChanged([model](bool on) {
        model->change([on](Preferences& p) { p.checkUpdates = on; });
      }),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View AboutSettings(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto scope = UseTaskScope();
  const auto failed = UseString(msg::openFailed);
  auto openPage = [scope, model, failed](std::size_t index) {
    scope.Launch([model, index, failed]() -> Task<void> {
      if (!(co_await RunWorker([index] { return desktop::projectPage(index); })))
        model->toast(failed);
    });
  };
  const bool dark = UseTheme().brightness == ThemeBrightness::Dark;
  const auto images = std::array{icon, ::app::images::aria2,
      dark ? ::app::images::github_white : ::app::images::github,
      ::app::images::hui};
  auto project = [=](std::string name, std::size_t index) {
    auto url = std::string("github.com/") + desktop::projects.at(index);
    return Row {
      Image(images.at(index)).With(Frame{23, 23}),
      Head(name, 14, c.on_surface),
      Spacer(),
      Text(url + " ↗").With(FontSize(13), Foreground(c.primary)),
    }.With(Frame{.height = 38}, Spacing(10), Padding(6), CornerRadius(8), Focusable(true), feedback(c.primary),
           CrossAlign(CrossAxisAlignment::Center), Semantics{.role = SemanticRole::Button, .label = url})
     .OnClick([openPage, index] { openPage(index); });
  };
  return panel(UseString(msg::about), Glyph::window, Column {
        Text(UseString(msg::aboutText)).With(FontSize(14)),
        UpdateSettings(model, [openPage] { openPage(desktop::projects.size()); }),
        rule(c),
        project("Rivulo", 0),
        project("aria2-next", 1),
        project("mcpp", 2),
        project("HuxerUI", 3),
      }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Stretch)), c);
}

[[huxerui::composable]]
View SettingsContent(ModelPtr model, SettingsPage page) {
  switch (page) {
    case SettingsPage::general: return GeneralSettings(model);
    case SettingsPage::downloads: return DownloadSettings(model);
    case SettingsPage::network:
    case SettingsPage::bt:
    case SettingsPage::ed2k: return EngineSettings(model, page);
    case SettingsPage::about: return AboutSettings(model);
  }
  std::unreachable();
}

[[huxerui::composable]]
View Settings(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto page = model->settingsPage.Get();
  const auto tab = [=](SettingsPage key, std::string label) {
    bool selected = page == key;
    return Row {
      Head(label, 14, selected ? c.primary : c.on_surface_variant),
    }.With(Frame{.height = 36}, Grow(), CornerRadius(8), Focusable(true), feedback(c.primary),
           MainAlign(MainAxisAlignment::Center), CrossAlign(CrossAxisAlignment::Center),
           Background(selected ? c.primary_container : Color::Transparent()),
           Semantics{.role = SemanticRole::Button, .label = label})
     .OnClick([model, key] { model->settingsPage = key; });
  };
  return Column {
    Row {
      tab(SettingsPage::general, UseString(msg::general)),
      tab(SettingsPage::downloads, UseString(msg::downloads)),
      tab(SettingsPage::network, UseString(msg::networkTab)),
      tab(SettingsPage::bt, "BT"),
      tab(SettingsPage::ed2k, "ED2K"),
      tab(SettingsPage::about, UseString(msg::aboutTab)),
    }.With(Spacing(4), Padding(4), Background(c.surface), CornerRadius(12)),
    ScrollView {
      Column {SettingsContent(model, page)}.With(Padding(railGutter), CrossAlign(CrossAxisAlignment::Stretch)),
    }.With(UseScrollRail(), Grow()).Key(static_cast<int>(page)),
  }.With(Grow(), Spacing(14), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View EngineMonitor(ModelPtr model) {
  auto scope = UseTaskScope();
  auto window = UseWindow();
  Lifecycle([scope, window, model] {
    auto polling = scope.Launch([window, model]() -> Task<void> {
      while (window.IsOpen() && model->page.Get() == DesktopPage::monitor) {
        if (!model->inspecting && !model->operating.Get() && window.LifecycleState() != WindowLifecycleState::Background) {
          model->inspecting = true;
          service->engineCommand(EngineCommand::status);
        }
        co_await Delay(std::chrono::seconds(1));
      }
    });
    return [polling] { polling.Cancel(); };
  });

  const auto& c = UseTheme().colors;
  const auto report = model->engine.Get();
  const auto& stats = report.stats;
  const bool busy = model->operating.Get();
  (void)model->revision.Get();
  int active = 0, queued = 0, paused = 0;
  for (const auto& [id, item] : model->summaries) {
    if (item.status == Status::downloading) ++active;
    if (item.status == Status::queued) ++queued;
    if (item.status == Status::paused) ++paused;
  }
  const bool working = active || queued || (stats && stats->active);
  auto operate = [model](EngineCommand command) {
    if (model->operating.Get()) return;
    model->operating = true;
    service->engineCommand(command);
  };
  auto metric = [&](Glyph glyph, std::string label, std::string value) {
    return Column {
      Row {
        mark(glyph, c.primary, 18),
        Text(label).With(Foreground(c.on_surface_variant), FontSize(13)),
      }.With(Spacing(7), CrossAlign(CrossAxisAlignment::Center)),
      Head(value, 22, c.on_surface),
    }.With(Grow(), Padding(18), Spacing(10), CornerRadius(14), Background(c.surface),
           CrossAlign(CrossAxisAlignment::Stretch));
  };
  auto detail = [&](std::string label, std::string value) {
    return Column {
      Text(label).With(FontSize(13), Foreground(c.on_surface_variant)),
      Head(value, 15, c.on_surface),
    }.With(Grow(), Spacing(6), CrossAlign(CrossAxisAlignment::Center));
  };
  auto counter = [&](std::string label, int value) {
    return Column {
      Head(std::to_string(value), 21, c.on_surface),
      Text(label).With(FontSize(13), Foreground(c.on_surface_variant)),
    }.With(Grow(), Spacing(4), CrossAlign(CrossAxisAlignment::Center));
  };
  const auto state = UseString(busy ? msg::engineBusy : !report.running ? msg::engineStopped :
                               stats ? msg::engineRunning : msg::engineOffline);
  const auto uptime = stats ? std::format("{:02}:{:02}:{:02}", stats->uptime / 3600,
                                         stats->uptime / 60 % 60, stats->uptime % 60) : "—";
  return Column {
    Head(UseString(msg::monitor), 23, c.on_surface),
    ScrollView {
      Column {
        Column {
          Row {
            mark(Glyph::pulse, c.primary, 24),
            Head(stats ? "aria2-next " + stats->version : "aria2-next", 18, c.on_surface),
            Text(state).With(FontSize(12), Padding(EdgeInsets::Symmetric(9, 4)), CornerRadius(8),
                Foreground(stats ? c.primary : report.running ? c.error : c.on_surface_variant),
                Background(stats ? c.primary_container : c.background)),
            Spacer(),
            !report.running ? View(Button(UseString(msg::engineStart)).With(Enabled(!busy))
                .OnClick([operate] { operate(EngineCommand::start); })) : View(Row {
              Button(UseString(msg::engineRestart)).With(Enabled(!busy && !working))
                  .OnClick([operate] { operate(EngineCommand::restart); }),
              Button(UseString(msg::engineStop)).With(Enabled(!busy && !working))
                  .OnClick([operate] { operate(EngineCommand::stop); }),
            }.With(Spacing(10))),
          }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
          Text(UseString(working ? msg::engineBlocked : report.running ? msg::engineReadyHint : msg::engineIdleHint))
              .With(FontSize(13), Foreground(c.on_surface_variant)),
        }.With(Padding(20), Spacing(10), CornerRadius(14), Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch)),
        Row {
          metric(Glyph::down, UseString(msg::downloadRate), stats ? bytes(stats->download) + "/s" : "—"),
          metric(Glyph::up, UseString(msg::uploadRate), stats ? bytes(stats->upload) + "/s" : "—"),
        }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch)),
        panel(UseString(msg::engineQueue), Glyph::all, Row {
          counter(UseString(msg::downloading), active),
          Column {}.With(Frame{1, 32}, Background(c.outline)),
          counter(UseString(msg::waiting), queued),
          Column {}.With(Frame{1, 32}, Background(c.outline)),
          counter(UseString(msg::paused), paused),
        }.With(CrossAlign(CrossAxisAlignment::Center)), c, Row {
          Button(UseString(msg::pauseAll)).With(Enabled(!busy && (active || queued)))
              .OnClick([] { service->batch(Action::pause); }),
          Button(UseString(msg::engineResume)).With(Enabled(!busy && paused > 0))
              .OnClick([] { service->batch(Action::resume); }),
        }.With(Spacing(10))),
        panel(UseString(msg::engineDetails), Glyph::system, Row {
          detail(UseString(msg::enginePid), stats ? std::to_string(stats->pid) : "—"),
          Column {}.With(Frame{1, 32}, Background(c.outline)),
          detail(UseString(msg::engineRpc), stats ? std::format("127.0.0.1:{}", stats->port) : "—"),
          Column {}.With(Frame{1, 32}, Background(c.outline)),
          detail(UseString(msg::engineUptime), uptime),
        }.With(CrossAlign(CrossAxisAlignment::Center)), c),
      }.With(Padding(railGutter), Spacing(14), CrossAlign(CrossAxisAlignment::Stretch)),
    }.With(UseScrollRail(), Grow()),
  }.With(Grow(), Spacing(16), CrossAlign(CrossAxisAlignment::Stretch));
}

View navItem(bool compact, Glyph glyph, std::string label, bool selected, int count, const ColorScheme& c,
             std::function<void()> click) {
  auto fg = selected ? c.primary : c.on_surface_variant;
  if (compact) {
    auto hint = count > 0 ? std::format("{} ({})", label, count) : label;
    return IconButton(symbol(glyph), hint)
        .With(Tooltip(hint), CornerRadius(10), Background(selected ? c.primary_container : Color::Transparent()))
        .OnClick(std::move(click));
  }
  return Row {
    mark(glyph, fg, 19),
    Head(label, 14, selected ? c.primary : c.on_surface),
    Spacer(),
    count <= 0 ? View{} : View(Text(std::to_string(count)).With(FontSize(13), Foreground(fg))),
  }.With(Frame{.height = 41}, Padding(EdgeInsets::Symmetric(12, 0)), Spacing(11), CornerRadius(9),
         Background(selected ? c.primary_container : Color::Transparent()), CrossAlign(CrossAxisAlignment::Center),
         Focusable(true), feedback(c.primary), Semantics{.role = SemanticRole::Button, .label = label})
   .OnClick(std::move(click));
}

[[huxerui::composable]]
View Sidebar(ModelPtr model, bool wide) {
  bool compact = UseViewportClass() == ViewportClass::Compact;
  const auto& c = UseTheme().colors;
  (void)model->revision.Get();
  auto titles = UseGroups();
  std::array<int, 3> counts{};
  counts[0] = static_cast<int>(model->summaries.size());
  for (const auto& [id, item] : model->summaries) if (item.group) ++counts[item.group];
  auto page = model->page.Get();
  auto adding = model->adding.Get();
  auto review = UseString(msg::review);
  auto openReview = [model] {
    model->begin(model->proposed.Get());
    model->proposed = std::string{};
  };
  int filter = model->filter.Get();
  return Column {
    model->proposed->empty() || adding ? View{} :
        compact ? View(IconButton(symbol(Glyph::link), review)
            .With(Tooltip(review), Background(c.primary_container), CornerRadius(9)).OnClick(openReview)) :
            View(Button(review).OnClick(openReview)),
    ForEach(std::array{0,1,2}, [=](int i) {
      return navItem(compact, std::array{Glyph::all, Glyph::download, Glyph::done}[i], titles[i], page == DesktopPage::tasks && filter == i, counts[i], c, [model, i] {
        model->filter = i;
        model->page = DesktopPage::tasks;
      }).Key(i);
    }),
    Spacer(),
    rule(c),
    navItem(compact, Glyph::pulse, UseString(msg::monitor), page == DesktopPage::monitor, 0, c, [model] {
      if (model->loaded.Get()) model->page = DesktopPage::monitor;
    }),
    navItem(compact, Glyph::link, UseString(msg::extensionsTab), page == DesktopPage::extensions, 0, c, [model] {
      if (model->loaded.Get()) model->page = DesktopPage::extensions;
    }),
    navItem(compact, Glyph::settings, UseString(msg::settings), page == DesktopPage::settings, 0, c, [model] {
      if (model->loaded.Get()) model->page = DesktopPage::settings;
    }),
  }.With(Frame{.width = compact ? 72.0F : wide ? 210.0F : 184.0F}, Padding(wide ? 16 : 12), Spacing(5),
         Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View EmptyState(ModelPtr model, bool noTasks) {
  const auto& c = UseTheme().colors;
  bool search = !model->query->text.empty();
  return Column {
    Spacer(),
    Image(inboxArt(c)).With(Frame{178, 125}),
    Head(search ? UseString(msg::noMatch) : noTasks ? UseString(msg::noTasks) : UseString(msg::empty), 19, c.on_surface),
    Text(search ? UseString(msg::searchHint) :
         noTasks ? UseString(msg::emptyHint) : UseString(msg::groupHint))
        .With(FontSize(14), Foreground(c.on_surface_variant)),
    search ? View(Button(UseString(msg::clear)).OnClick([model] { model->query = TextEditingValue{}; })) :
        noTasks ? View{} :
                  View(Button(UseString(msg::showAll)).OnClick([model] { model->filter = 0; })),
    Spacer(),
  }.With(Grow(), Spacing(12), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View SortButton(ModelPtr model) {
  auto anchor = UseViewHandle();
  auto menu = UseMenu();
  const auto order = model->order.Get();
  const auto accent = UseTheme().colors.primary;
  const std::array labels{UseString(msg::byAdded), UseString(msg::byName), UseString(msg::bySize)};
  const auto asc = UseString(msg::ascending), desc = UseString(msg::descending);
  auto hint = UseString(msg::sort) + " · " + labels[static_cast<int>(order.field)] +
              " · " + (order.descending ? desc : asc);
  return IconButton(symbol(Glyph::sort), hint).With(anchor, Tooltip(hint)).OnClick([=] {
    auto field = [&](SortField key) {
      const bool selected = order.field == key;
      const bool descending = selected ? order.descending : key != SortField::name;
      return MenuItem(symbol(descending ? Glyph::down : Glyph::up), labels[static_cast<int>(key)],
          [model, key, selected, descending] {
            model->order = SortOrder{key, selected ? !descending : descending};
          }).IconTint(selected ? accent : Color::Transparent());
    };
    menu.Show(anchor, {
      field(SortField::name), field(SortField::added), field(SortField::size),
    }, MenuOptions{.placement = {.alignment = AnchorAlignment::End}, .gap = 6, .width = 186});
  });
}

[[huxerui::composable]]
View TaskActions(ModelPtr model) {
  const auto& c = UseTheme().colors;
  (void)model->revision.Get();
  auto control = [&](Action action, Glyph glyph, std::string label) {
    bool enabled = std::ranges::any_of(model->summaries, [action](const auto& item) {
      return acceptsBatch(action, item.second.status);
    });
    return IconButton(symbol(glyph), label).With(Enabled(enabled), Tooltip(label))
        .OnClick([action] { service->batch(action); });
  };
  auto add = UseString(msg::newTask);
  return Row {
    Row {
      control(Action::pause, Glyph::pause, UseString(msg::pauseAll)),
      control(Action::resume, Glyph::play, UseString(msg::resumeAll)),
      control(Action::retry, Glyph::retry, UseString(msg::retryAll)),
      Column {}.With(Frame{1, 18}, Background(c.outline)),
      SortButton(model),
    }.With(Spacing(2), CrossAlign(CrossAxisAlignment::Center), Background(c.surface), CornerRadius(11)),
    IconButton(symbol(Glyph::add), add)
        .With(Tooltip(add), Background(c.primary_container), CornerRadius(11), Enabled(model->loaded.Get()))
        .OnClick([model] { model->begin(); }),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View Tasks(ModelPtr model, bool wide) {
  const auto& c = UseTheme().colors;
  const int filter = model->filter;
  (void)model->revision.Get();
  std::vector<Id> visible;
  for (const auto& [id, item] : model->summaries) {
    if ((!filter || item.group == filter) && item.name.contains(model->query->text)) visible.push_back(id);
  }
  const auto order = model->order.Get();
  // SQLite AUTOINCREMENT IDs preserve insertion order, including pre-0.1.1 history.
  if (order.field == SortField::added) {
    if (!order.descending) std::ranges::reverse(visible);
  } else {
    std::stable_sort(visible.begin(), visible.end(), [&](Id a, Id b) {
      const auto& left = model->summaries.at(a);
      const auto& right = model->summaries.at(b);
      if (order.field == SortField::name)
        return order.descending ? left.sortName > right.sortName : left.sortName < right.sortName;
      if (!left.size || !right.size) return left.size && !right.size;
      return order.descending ? left.size > right.size : left.size < right.size;
    });
  }
  auto titles = UseGroups();
  return Column {
    Row {
      Head(titles[filter], wide ? 24 : 20, c.on_surface),
      Text(std::to_string(visible.size()))
          .With(Foreground(c.on_surface_variant), FontSize(13), Background(c.outline),
                Padding(EdgeInsets::Symmetric(8, 2)), CornerRadius(8)),
      Spacer(),
      TextField(model->query).Placeholder(UseString(msg::search)).LeadingIcon(symbol(Glyph::search))
          .Variant(TextFieldVariant::Outlined)
          .OnChanged([model](const TextEditingValue& value) { model->query = value; })
          .With(Frame{.width = wide ? 224.0F : 156.0F}),
      TaskActions(model),
    }.With(Spacing(wide ? 14 : 8), CrossAlign(CrossAxisAlignment::Center)),
    visible.empty() ? EmptyState(model, model->summaries.empty()) :
        VirtualList(visible, [model](Id id) { return Row {TaskRow(model, id).With(Grow())}.With(Padding(railGutter)).Key(id); })
            .With(UseScrollRail(), Grow(), Spacing(12)),
  }.With(Grow(), Spacing(20), CrossAlign(CrossAxisAlignment::Stretch));
}

View App();

const WindowOptions windowOptions{
    .title = "Rivulo", .initial_size = {1080.0F, 700.0F}, .minimum_size = Size{720, 510},
    .chrome_mode = WindowChromeMode::Custom, .title_bar_height = 48.0F};

void showDesktop(const ModelPtr& model, ApplicationHandle app) {
  if (model->quitting) return;
  if (model->retired) {
    model->window = app.OpenWindow([] { return App(); }, windowOptions);
    model->retired = false;
  }
  if (model->window && model->window->IsOpen()) {
    auto window = *model->window;
    if (window.LifecycleState() == WindowLifecycleState::Background) window.Restore();
    window.Show();
    window.Activate();
  }
}

void UseTray(ModelPtr model) {
  auto app = UseApplication();
  auto tray = app.SystemTray();
  const bool dark = UseTheme().brightness == ThemeBrightness::Dark;
  auto showLabel = UseString(msg::showWindow), add = UseString(msg::newTask);
  auto pause = UseString(msg::pauseAll), resume = UseString(msg::resumeAll);
  auto retry = UseString(msg::retryAll), quit = UseString(msg::quit);
  bool loaded = model->loaded.Get();
  bool available = tray.IsAvailable();
  bool follow = model->prefs->appearance == Appearance::system;
  Lifecycle([dark, follow] { desktop::menuTheme(dark, follow); }, dark, follow);
  Lifecycle([=] {
    if (!available) return;
    auto show = [model, app] { showDesktop(model, app); };
    tray.Show(icon, {
      .tooltip = "Rivulo",
      .menu = {
        MenuItem(showLabel, show),
        MenuItem(add, [model, show] { show(); model->begin(); }).Enabled(loaded),
        MenuSection{},
        MenuItem(pause, [] { service->batch(Action::pause); }).Enabled(loaded),
        MenuItem(resume, [] { service->batch(Action::resume); }).Enabled(loaded),
        MenuItem(retry, [] { service->batch(Action::retry); }).Enabled(loaded),
        MenuSection{},
        MenuItem(quit, [model, app] { model->quitting = true; app.Quit(); }),
      },
    });
  }, available, loaded, showLabel, add, pause, resume, retry, quit);
}

void UseWindowToasts(ModelPtr model) {
  auto window = UseWindow();
  auto host = UseToast();
  Lifecycle([model, window, host] {
    model->window = window;
    model->toastHost = host;
    model->toast(std::exchange(model->deferredToast, {}));
    return [model] {
      model->window.reset();
      model->toastHost.reset();
      model->visibleToast = 0;
    };
  }, UseTheme().brightness);
  window.OnLifecycleChanged([model](WindowLifecycleState state) {
    if (state == WindowLifecycleState::Active)
      model->toast(std::exchange(model->deferredToast, {}));
  });
}

[[huxerui::composable]]
View Desktop(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto window = UseWindow();
  auto app = UseApplication();
  UseWindowToasts(model);
  auto scope = UseApplicationTaskScope();
  auto notifications = app.LocalNotifications();
  auto completed = UseString(msg::completedNotice), failed = UseString(msg::failedNotice);
  auto saveError = UseString(msg::saveError);
  auto removeError = UseString(msg::removeFailed);
  auto captureExpired = UseString(msg::captureExpired);
  auto reviewFailed = UseString(msg::reviewFailed);
  auto blocked = UseString(msg::engineBlocked);
  const auto updateFound = UseString(msg::updateFound);
  const bool loaded = model->loaded.Get();
  Lifecycle([=] {
    if (!loaded || model->updates.initialized || std::getenv("RIVULO_UI_SMOKE")) return;
    model->updates.initialized = true;
    scope.Launch([model, updateFound]() -> Task<void> {
      auto& update = model->updates;
      co_await update.confirmStartup();
      if (model->prefs->checkUpdates && update.phase.Get() == updates::Phase::idle &&
          (co_await update.check()) && update.release)
        model->toast(updateFound + " " + update.release->version.ToString());
    });
  }, loaded);
  Lifecycle([=] {
    model->saveError = saveError;
    model->removeError = removeError;
    model->captureExpired = captureExpired;
    model->reviewFailed = reviewFailed;
    model->engineBlocked = blocked;
    model->notify = [weak = std::weak_ptr<Model>(model), scope, notifications, completed, failed, prefs = model->prefs]
                    (const Download& task) {
      const bool ok = task.status.state == Status::complete;
      auto message = (ok ? completed : failed) + " · " + filename(task);
      if (auto target = weak.lock())
        target->toast(ok || task.status.errorCode.empty() ? message : message + " · " + task.status.errorCode);
      if (prefs->notifications && notifications.Capabilities().can_show) {
        scope.Launch([notifications, id = task.id, message]() -> Task<void> {
          co_await notifications.ShowAsync({
              .identifier = "rivulo." + std::to_string(id), .title = "Rivulo", .body = message});
        });
      }
    };
  }, completed, failed, saveError, removeError, captureExpired, reviewFailed, blocked);
  UseTray(model);
  bool tray = app.SystemTray().IsAvailable();
  Lifecycle([window, tray] {
    if (!tray) window.Show();
    else if (std::exchange(startup.background, false)) window.Hide();
  }, tray);
  // Minimize stays native, including requests from the Windows taskbar.
  window.OnCloseRequest([window, model, app, scope] {
    if (model->retired || model->quitting) return false;
    if (!model->loaded.Get() || !model->prefs->closeToTray || !app.SystemTray().IsAvailable()) {
      model->quitting = true;
      app.Quit();
      return true;
    }
    if (!model->prefs->lightweight) {
      window.Hide();
      return true;
    }
    // Retire this window only. The application owns the tray, queue and restore callback.
    model->retired = true;
    scope.Launch([model, app]() -> Task<void> {
      while (model->retired && !model->quitting) {
        co_await Delay(std::chrono::milliseconds(600));
        if (model->retired && !app.SystemTray().IsAvailable()) showDesktop(model, app);
      }
    });
    return false;
  });
  const bool wide = UseViewportClass() == ViewportClass::Expanded;
  const auto page = model->page.Get();
  const bool adding = model->adding.Get();
  return Column {
    TitleBar(model),
    rule(c),
    Row {
      Sidebar(model, wide),
      Column {}.With(Frame{.width = 1}, Background(c.outline)),
      Column {
        page == DesktopPage::settings ? Head(UseString(msg::settings), 23, c.on_surface) :
          page == DesktopPage::extensions ? Head(UseString(msg::extensions), 23, c.on_surface) : View{},
        page == DesktopPage::settings ? Settings(model) :
          page == DesktopPage::extensions ? ExtensionsPage(model) :
          page == DesktopPage::monitor ? EngineMonitor(model) : Tasks(model, wide),
      }.With(Grow(), Padding(wide ? 26 : 16), Spacing(16), CrossAlign(CrossAxisAlignment::Stretch)),
    }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Background(c.background), CrossAlign(CrossAxisAlignment::Stretch),
         Dialog {
           .visible = adding || model->details.Get() != 0 || model->removing.Get() != 0,
           .content = [model] {
             if (model->adding.Get()) return NewTask(model);
             if (model->removing.Get()) return RemoveTask(model);
             return TaskDetails(model);
           },
           .dismiss_on_outside_press = true,
           .dismiss_on_cancel = true,
           .on_dismiss_request = [model] {
             if (model->adding.Get()) model->leaveForm();
             else if (model->removing.Get()) model->requestRemoval();
             else model->details = 0;
           },
         });
}

[[huxerui::composable]]
View BrowserReview(ModelPtr model) {
  UseWindowToasts(model);
  auto window = UseWindow();
  window.OnCloseRequest([model] {
    if (!model->capture.empty()) model->leaveForm(true);
    return false;
  });
  window.OnShortcut(Key::Escape, {}, [window] { window.Close(); return true; });
  return NewTask(model);
}

[[huxerui::composable]]
View Root(ModelPtr model) {
  const auto mode = model->prefs->appearance;
  bool dark = isDark(mode, UseSystemThemeBrightness());
  auto theme = dark ? FlatDarkThemeSpec() : FlatLightThemeSpec();
  auto& c = theme.colors;
  c.primary = dark ? Color::Rgb(94, 196, 255) : Color::Rgb(14, 104, 208);
  c.on_primary = dark ? Color::Rgb(4, 32, 63) : Color::White();
  c.primary_container = dark ? Color::Rgb(22, 58, 96) : Color::Rgb(221, 239, 255);
  c.on_primary_container = c.primary;
  c.background = dark ? Color::Rgb(14, 22, 35) : Color::Rgb(243, 248, 254);
  c.surface = dark ? Color::Rgb(23, 35, 52) : Color::White();
  c.on_surface = dark ? Color::Rgb(234, 242, 245) : Color::Rgb(26, 43, 53);
  c.on_surface_variant = dark ? Color::Rgb(157, 177, 192) : Color::Rgb(87, 106, 124);
  c.outline = dark ? Color::Rgb(47, 61, 72) : Color::Rgb(224, 230, 235);
  auto definition = FlatThemeDefinition(theme);
  if (model->standalone) {
    // Leave the cancel, return and start buttons visible during validation.
    definition.Set(ToastStyle{
        .background = c.inverse_surface, .text_style = {Font::System(14), c.inverse_on_surface},
        .viewport_padding = {.top = 16, .right = 16, .bottom = 64, .left = 16}});
  }
  return Theme {definition, model->standalone ? BrowserReview(model) : Desktop(model)};
}

View WindowContent(ModelPtr model) {
  auto language = model->prefs->language;
  auto locale = language == Language::system ? UseService<Resources>()->Configuration().locale :
      Locale::FromLanguageTag(language == Language::chinese ? "zh-CN" : "en-US");
  return ProvideEnvironment(locale, Scope([model] { return Root(model); }));
}

View App() { return WindowContent(UseService<Model>()); }

void openReview(ModelPtr target, const Change& change, ApplicationHandle app) {
  // The editor owns a separate draft, independent of the main window's lifetime.
  auto review = std::make_shared<Model>();
  review->standalone = true;
  review->loaded = true;
  review->prefs = target->prefs;
  review->capture = change.capture;
  review->suggestedName = change.suggestedName;
  review->browserSize = change.browserSize;
  review->begin(change.proposed);
  try {
    auto window = app.OpenWindow([review] { return WindowContent(review); }, WindowOptions{
        .title = "Rivulo", .initial_size = {editorWidth, editorHeight}, .minimum_size = Size{440, 342},
        .chrome_mode = WindowChromeMode::Custom, .title_bar_height = editorTitleHeight});
    review->window = window;
    target->reviewWindow = window;
    target->activeOffer = change.capture;
    window.Show();
    window.Activate();
  } catch (const std::exception&) {
    review->leaveForm(true);
    target->toast(target->reviewFailed);
  }
}

const Application application{
    App, {
        .window = windowOptions,
        .viewport_breakpoints = {.medium_width = 860, .expanded_width = 1040},
        .show_debug_overlay = false,
        .quit_on_last_window_closed = false,
        .application_hooks = {[](ApplicationContext& context) {
          updates::install(context, startup.root);
#ifdef __linux__
          desktop::installWindowIcon(startup.program);
#endif
          auto model = std::make_shared<Model>();
          model->updates.bind(startup.packaged);
          context.Provide(model);
          auto app = UseApplication();
          auto tray = app.SystemTray();
          auto show = [model, app] { showDesktop(model, app); };
          tray.OnActivate(show);

          auto scope = UseApplicationTaskScope();
          if (auto smoke = std::getenv("RIVULO_UI_SMOKE")) {
            if (std::string_view(smoke) == "settings") model->page = DesktopPage::settings;
            if (std::string_view(smoke) == "about") {
              model->page = DesktopPage::settings;
              model->settingsPage = SettingsPage::about;
            }
            if (std::string_view(smoke) == "monitor") model->page = DesktopPage::monitor;
            scope.Launch([app]() -> Task<void> {
              co_await Delay(std::chrono::milliseconds(1800));
              app.Quit();
            });
          }
          service = std::make_unique<DownloadService>(startup.exe, startup.root,
              [scope, app, weak = std::weak_ptr<Model>(model)](Change change) {
                scope.Post([weak, scope, app, change = std::move(change)]() mutable {
                  auto target = weak.lock();
                  if (!target) return;
                  if (change.activate) showDesktop(target, app);
                  else if (change.engine) {
                    const auto& info = *change.engine;
                    if (info.command == EngineCommand::status) {
                      target->inspecting = false;
                      if (info.error != target->engine->error) target->toast(info.error);
                    } else {
                      target->operating = false;
                      if (info.blocked) target->toast(target->engineBlocked);
                      else target->toast(info.error);
                    }
                    target->engine = info;
                  } else if (change.captureExpired) {
                    target->toast(target->captureExpired);
                  } else if (change.preferences) {
                    target->prefs = *change.preferences;
                    if (!target->loaded.Get() && target->page.Get() == DesktopPage::tasks) {
                      switch (change.preferences->home) {
                        case HomePage::monitor: target->page = DesktopPage::monitor; break;
                        case HomePage::extensions: target->page = DesktopPage::extensions; break;
                        case HomePage::settings: target->page = DesktopPage::settings; break;
                        default: target->filter = static_cast<int>(change.preferences->home); break;
                      }
                    }
                    target->loaded = true;
                  } else if (change.task) target->update(std::move(*change.task), change.restored);
                  else if (change.forgotten) {
                    if (target->removing.Get() == change.forgotten) target->requestRemoval();
                    if (target->details.Get() == change.forgotten) target->details = 0;
                    target->rows.erase(change.forgotten);
                    target->summaries.erase(change.forgotten);
                    ++target->revision;
                  } else if (change.removalFailed) target->toast(target->removeError);
                  else if (!change.proposed.empty()) {
                    if (change.fromSystem && !target->adding.Get() && !target->removing.Get() && !target->details.Get()) {
                      showDesktop(target, app);
                      target->begin(change.proposed);
                    } else if (change.capture.empty()) target->proposed = change.proposed;
                    else if (!target->quitting) {
                      openReview(target, change, app);
                      scope.Launch([weak, capture = change.capture]() -> Task<void> {
                        co_await Delay(std::chrono::milliseconds(100));
                        auto target = weak.lock();
                        if (!target || target->quitting || target->activeOffer != capture || !target->reviewWindow) co_return;
                        auto window = *target->reviewWindow;
                        if (window.IsOpen() && window.LifecycleState() != WindowLifecycleState::Active) {
                          bool raised = window.SetAlwaysOnTop(true);
                          window.Activate();
                          if (raised) window.SetAlwaysOnTop(false);
                        }
                      });
                    }
                  } else if (!change.capture.empty()) {
                    if (target->activeOffer == change.capture && target->reviewWindow && target->reviewWindow->IsOpen())
                      target->reviewWindow->Close();
                  }
                  else target->toast(change.saveFailed ? target->saveError + " · " + change.error : change.error);
                });
              }, true, startup.downloads);
          auto activate = [show, model]([[maybe_unused]] const ApplicationActivation& activation) {
            show();
#ifdef __APPLE__
            if (auto url = std::get_if<UrlActivation>(&activation)) service->openFromSystem(url->url.ToString());
            if (auto files = std::get_if<FileActivation>(&activation))
              for (const auto& ref : files->files)
                if (auto path = ref.AsFile()) {
                  model->grants.push_back(ref);
                  service->openFromSystem(path->Path());
                }
#endif
          };
          context.OnActivation(activate);
#ifdef __APPLE__
          if (const auto& initial = app.StartupActivation(); initial &&
              (std::holds_alternative<FileActivation>(*initial) || std::holds_alternative<UrlActivation>(*initial)))
            activate(*initial);
#endif
        }},
    },
};

export int run(const fs::path& exe, const fs::path& root, const fs::path& downloads, const fs::path& program, bool background = false) {
  startup = {exe, root, downloads, program, desktop::preferredBrowser(), background, updates::packaged(program)};
  int code = RunApplication();
  service.reset();
  return code;
}
}
