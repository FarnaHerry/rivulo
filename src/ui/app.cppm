module;
#include "window_frame.h"

export module rivulo.ui;

import std;
import huxerui;
import rivulo.updates;
import rivulo.task_list;
import rivulo.task_card;
import rivulo.download_service;
import rivulo.art;
import app.resources;
import rivulo.desktop;

#include "theme.h"

namespace rivulo::ui {
using namespace huxerui;
namespace msg = ::app::strings;

auto UseGroups() {
  return std::array{UseString(msg::all), UseString(msg::active), UseString(msg::finished)};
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
  huxerui::State<TextEditingValue> url{TextEditingValue{}}, name{TextEditingValue{}}, mirrors{TextEditingValue{}},
      cookies{TextEditingValue{}};
  huxerui::State<bool> advanced{false};
  huxerui::State<Fields> fields{Fields{}};
  huxerui::State<std::size_t> mode{0}, format{0};
};

enum class DesktopPage { tasks, monitor, extensions, settings };
enum class SettingsPage { general, downloads, network, bt, ed2k, about };

struct Model {
  updates::Session updates;
  Draft draft;
  huxerui::State<std::size_t> browser{static_cast<std::size_t>(startup.browser)};
  huxerui::State<desktop::Installation> installation{desktop::Installation{}};

  fs::path capture, suggestedName;
  std::uint64_t browserSize = 0;
  bool standalone = false;
  bool canReturnToBrowser = false;
  huxerui::State<bool> capturing{false};
  huxerui::State<std::shared_ptr<Model>> inlineReview{std::shared_ptr<Model>{}};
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
  // The window only observes settings that affect the whole view tree.
  huxerui::State<Appearance> appearance{Appearance::system};
  huxerui::State<Language> language{Language::system};

  void applyPreferences(const Preferences& value) {
    prefs = value;
    appearance = value.appearance;
    language = value.language;
  }

  huxerui::State<DesktopPage> page{DesktopPage::tasks};
  huxerui::State<SettingsPage> settingsPage{SettingsPage::general};
  huxerui::State<EngineReport> engine{EngineReport{EngineCommand::status}};
  huxerui::State<bool> operating{false};
  bool inspecting = false;
  huxerui::State<bool> loaded{false};
  huxerui::State<bool> associating{false};
  huxerui::State<desktop::Associations> handlers{desktop::Associations{}};
  huxerui::State<bool> checkingHandlers{false};
  huxerui::State<std::vector<CookieSite>> cookies{std::vector<CookieSite>{}};
  huxerui::State<TextEditingValue> cookieHost{TextEditingValue{}};
  std::chrono::steady_clock::time_point revealUntil{};

  void change(auto mutation) {
    if (!loaded.Get()) return;
    auto next = prefs.Get();
    mutation(next);
    if (next == prefs.Get()) return;
    applyPreferences(next);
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
  std::function<void(const Download&, std::optional<Status>, bool)> notify;
#ifdef __linux__
  std::shared_ptr<desktop::Notifications> notifications;
#endif
  std::string saveError, removeError, captureExpired, reviewFailed, engineBlocked;
  TaskList tasks;
  huxerui::State<bool> adding{false};
  huxerui::State<Id> details{0};
  huxerui::State<Id> removing{0};
  huxerui::State<bool> deleteFiles{false};
  huxerui::State<TextEditingValue> folder{TextEditingValue::FromText(displayPath(startup.downloads))};
  std::vector<FileReference> grants;

  void update(Download row, bool restored) {
    if (removing.Get() == row.id && row.active()) requestRemoval();
    auto it = tasks.rows.find(row.id);
    if (notify && !row.active())
      notify(row, it == tasks.rows.end() ? std::nullopt : std::optional{it->second.info.Get()->status}, restored);
    tasks.update(std::move(row));
  }
};
using ModelPtr = std::shared_ptr<Model>;

View Head(std::string title, float size, Color color) {
  return Text(title).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis)
      .Style({Font::System(size).WithWeight(FontWeight::SemiBold), color});
}

SurfaceStyle secondaryAction(const ColorScheme& colors) {
  return {.background = colors.secondary_container, .foreground = colors.on_secondary_container,
          .shadow = Shadow{Color::Transparent()}};
}

Indication feedback(Color color) {
  auto hover = color, press = color;
  hover.alpha = 0.08F;
  press.alpha = 0.16F;
  return Indication{.focus = IndicationLayer{.border = Border{color, 1.5F}},
                    .hover = IndicationLayer{.fill = hover}, .press = IndicationLayer{.fill = press}};
}

[[huxerui::composable]]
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

std::string displaySource(const std::string& url);

constexpr float editorWidth = 590, editorHeight = 420, expandedHeight = 600, editorTitleHeight = 48;

View rule(const ColorScheme& c);

[[huxerui::composable]]
View SourceField(ModelPtr model, huxerui::State<TextEditingValue> url) {
  const bool captured = model->standalone;
  auto source = captured ? TextEditingValue{} : url.Get();
  if (captured) {
    // The original URL stays locked, including any private query string.
    auto origin = displaySource(model->reviewing);
    origin = origin.substr(0, origin.find('/', origin.find("://") + 3));
    if (model->browserSize) origin += "   ·   " + bytes(model->browserSize);
    source = TextEditingValue::FromText(origin);
  }
  return TextField(source).Variant(TextFieldVariant::Outlined)
      .Label(UseString(captured ? msg::taskSource : isTorrent(url->text) ? msg::torrentType : msg::url))
      .Placeholder(UseString(msg::urlHint)).LeadingIcon(symbol(Glyph::link))
      .InputConfiguration({.read_only = captured})
      .OnChanged([url, captured](const TextEditingValue& text) { if (!captured) url = text; });
}

[[huxerui::composable]]
View DraftField(huxerui::State<TextEditingValue> value, std::string label,
                std::string hint = {}, bool multiline = false) {
  return TextField(value).Variant(TextFieldVariant::Outlined).Label(label).Placeholder(hint)
      .LineLimits(multiline ? TextFieldLineLimits::MultiLine(2, 5) : TextFieldLineLimits::SingleLine())
      .OnChanged([value](const TextEditingValue& text) { value = text; });
}

[[huxerui::composable]]
View NewTask(ModelPtr model) {
  auto [url, name, mirrors, cookies, advanced, fields, mode, format] = model->draft;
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
  // Outlined fields reserve space above the border for the floating label.
  // Keep the button aligned with the outlined control below its floating label.
  const Frame pickerFrame{.min_width = 88, .height = 40};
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
            SourceField(model, url).With(Grow()),
            captured ? View{} : View(Button(UseString(msg::torrent)).With(pickerFrame, Background(c.primary_container), Foreground(c.on_primary_container),
                Enabled(picker->CanOpenFiles())).OnClick([scope, picker, model, url] {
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
          DraftField(name, UseString(msg::filename), UseString(msg::nameHint)),
          Row {
            DraftField(model->folder, UseString(msg::folder)).With(Grow()),
            Button(UseString(msg::browse)).With(pickerFrame, Background(c.primary_container), Foreground(c.on_primary_container),
                Enabled(picker->CanOpenDirectories(true))).OnClick([scope, picker, model] {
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
            DraftField(mirrors, UseString(msg::mirrors), {}, true),
            OptionField(fields, "checksum", UseString(msg::checksum)),
            OptionField(fields, "all-proxy", UseString(msg::proxy)),
            OptionField(fields, "user-agent", "User-Agent"),
            OptionField(fields, "referer", "Referer"),
            Row {
              DraftField(cookies, UseString(msg::cookieFile), UseString(msg::cookieHint)).With(Grow()),
              Button(UseString(msg::cookiePick)).With(pickerFrame, Background(c.primary_container), Foreground(c.on_primary_container),
                  Enabled(picker->CanOpenFiles())).OnClick([scope, picker, model, cookies] {
                scope.Launch([picker, model, cookies]() -> Task<void> {
                  FilePickerFilter filter{.name = "Netscape Cookies", .extensions = {"txt"}};
                  auto file = co_await picker->OpenFileAsync(std::move(filter));
                  if (file && file->AsFile()) {
                    cookies = TextEditingValue::FromText(file->AsFile()->Path());
                    model->grants.push_back(*file);
                  }
                });
              }),
            }.With(Spacing(12), CrossAlign(CrossAxisAlignment::End)),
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
        captured ? View(Button(UseString(msg::cancel))
          .With(secondaryAction(c), feedback(c.primary)).OnClick([model] {
            if (model->window && !model->capture.empty()) model->window->Close();
          })) : View{},
        captured && !model->canReturnToBrowser ? View{} : View(Button(UseString(model->reviewing.empty() || model->systemRequest() ? msg::cancel :
              model->capture.empty() ? msg::ignore : msg::browserResume))
            .With(secondaryAction(c), feedback(c.primary)).OnClick([model, captured] {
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
            if (!cookies->text.empty()) options["load-cookies"] = cookies->text;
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
          model->tasks.filter = 0;
          model->tasks.page = 1;
          model->tasks.search({});
          model->adding = false;
          if (captured && model->window) model->window->Close();
        }),
      }.With(Padding(railGutter), Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
    }.With(Grow(), Spacing(14), Padding(EdgeInsets::Symmetric(22, 18)), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(captured ? Frame{} : Frame{.width = editorWidth, .height = advanced.Get() ? expandedHeight : editorHeight},
         CornerRadius(captured ? 0 : 16), Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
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
  if (!model->tasks.rows.contains(id)) return View{};
  const auto& row = model->tasks.rows.at(id).live.Get();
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
        row.options.contains("load-cookies") && !row.options.at("load-cookies").empty()
            ? View(field(UseString(msg::taskCookies), displayPath(asPath(row.options.at("load-cookies")).filename())))
            : View{},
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
  if (!model->tasks.rows.contains(id)) return View{};
  const auto& row = model->tasks.rows.at(id).live.Get();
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
      Button(UseString(msg::cancel)).With(secondaryAction(c), feedback(c.primary))
          .OnClick([model] { model->requestRemoval(); }),
      Theme(ThemeDefinition{}.Set(ButtonStyle{
          .normal = {.background = erase ? c.error : c.primary},
          .label_style = {Font::System(14), erase ? c.surface : c.on_primary}}),
        Button(UseString(erase ? msg::deleteConfirm : msg::removeOnly)).OnClick([model, id, erase] {
          if (model->removing.Get() != id || model->deleteFiles.Get() != erase) return;
          model->requestRemoval();
          service->command(id, erase ? Action::forgetFiles : Action::forget);
        })),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
  }.With(Frame{.width = 456}, Padding(24), Spacing(15), CornerRadius(16),
         Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

Task<bool> showPath(ApplicationHandle app, fs::path path, bool reveal, bool known) {
  auto request = co_await RunWorker(desktop::inspectPath, path, reveal, known);
  if (!request) co_return false;
  const bool allowFallback = desktop::allowOpenFallback();
  try {
    if (request->select) {
      if (co_await app.RevealInFileManagerAsync(File(displayPath(request->path)))) co_return true;
      // The launcher also returns false on cancellation. Never retry a refused portal request.
      if (!allowFallback) co_return false;
      if (co_await app.OpenFileAsync(File(displayPath(request->path.parent_path())))) co_return true;
    } else if (co_await app.OpenFileAsync(File(displayPath(request->path)))) {
      co_return true;
    }
  } catch (const std::invalid_argument&) {
    co_return false;
  }
  if (!allowFallback) co_return false;
  co_return co_await RunWorker(desktop::openFallback, *request);
}

[[huxerui::composable]]
View RowActions(ModelPtr model, InfoPtr info) {
  const auto id = info->id;
  auto scope = UseTaskScope();
  auto app = UseApplication();
  auto clipboard = app.Clipboard();
  auto show = [scope, app, model, path = info->path, known = info->known](bool reveal, std::string error) {
    scope.Launch([app, model, path, known, reveal, error]() -> Task<void> {
      auto ok = co_await showPath(app, path, reveal, known);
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
    switch (info->status) {
      case Status::complete:
        return button(Glyph::open, UseString(msg::openDownload), info->known)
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
    button(Glyph::link, UseString(info->torrent ? msg::copyTorrent : msg::copyLink), info->hasLink)
        .OnClick([model, clipboard, id, copied, copyFailed] {
          if (!model->tasks.rows.contains(id)) return;
          const auto& url = model->tasks.rows.at(id).live->url;
          bool ok = !url.contains('\0') && clipboard->WriteText(url);
          model->toast(ok ? copied : copyFailed);
        }),
    button(Glyph::info, UseString(msg::taskDetails)).OnClick([model, id] { model->details = id; }),
    info->active ? command(Action::cancel, Glyph::close, UseString(msg::cancelDownload))
                 : View(button(Glyph::forget, UseString(msg::forget)).OnClick([model, id] {
                     model->requestRemoval(id);
                   })),
  }.With(CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TaskRow(ModelPtr model, Id id) {
  auto it = model->tasks.rows.find(id);
  if (it == model->tasks.rows.end()) return View{};
  const auto& item = it->second;
  const auto info = item.info.Get();
  return TaskCard(info, item.live, RowActions(model, info));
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
    auto before = model->appearance.Get();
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
        Transition{CircularRevealTransition{}, TweenSpec{motion.slow, Easing::EaseInOut}}, apply);
  };
}

View rule(const ColorScheme& c) {
  return Row {}.With(Frame{.height = 1}, Background(c.outline));
}

[[huxerui::composable]]
View Rate(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto rate = model->tasks.rate.Get();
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
  }.With(Spacing(16), Padding(20), CornerRadius(14), Background(c.surface_container_low),
         CrossAlign(CrossAxisAlignment::Stretch));
}

export {
[[huxerui::composable]]
View BrowserControls(huxerui::State<std::size_t> selected, huxerui::State<desktop::Installation> state,
                     std::function<void(bool)> prepare, std::function<void()> disconnect = {}) {
  using desktop::Browser;
  using desktop::Result;
  const auto& c = UseTheme().colors;
  const auto browser = static_cast<Browser>(selected.Get());
  const auto result = state->result;
  const bool busy = state->busy();
  const bool hasStore = !desktop::storePage(browser).empty();
  const bool firefox = browser == Browser::firefox;
  auto status = !hasStore ? msg::installInfo : firefox ? msg::firefoxStoreInfo :
                browser == Browser::edge ? msg::edgeStoreInfo : msg::storeInfo;
  if (result == Result::preparing) status = msg::installing;
  if (result == Result::disconnecting) status = msg::disconnecting;
  if (result == Result::ready) {
    if (state->selection.empty()) status = firefox ? msg::firefoxStoreDone : msg::storeDone;
    else status = firefox ? msg::firefoxDone : msg::installDone;
  }
  auto images = std::array{::app::images::chrome, ::app::images::edge,
                           ::app::images::chromium, ::app::images::firefox};
  return Column {
    Row {
      Select(std::array{0, 1, 2, 3}, selected, [images](int i) {
        constexpr std::array names{"Google Chrome", "Microsoft Edge", "Chromium", "Mozilla Firefox"};
        return Row{Image(images[i]).With(Frame{20, 20}), Text(names[i]).With(FontSize(14))}
            .With(Semantics{.label = names[i]}, Spacing(8), CrossAlign(CrossAxisAlignment::Center)).Key(i);
      }).OnChanged([selected, state](std::size_t i) {
        if (state->busy() || i == selected.Get()) return;
        selected = i;
        state = desktop::Installation{};
      }).With(Grow(), Enabled(!busy)),
      !hasStore ? View{} : View(Button(UseString(msg::storeInstall))
          .With(Enabled(!busy)).OnClick([prepare] { prepare(true); })),
      Button(UseString(msg::install)).With(Enabled(!busy)).OnClick([prepare] { prepare(false); }),
    }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center)),
    Text(UseString(status)).With(FontSize(13), Foreground(c.on_surface_variant)),
    !disconnect ? View{} : View(Row {
      Text(UseString(msg::disconnectHint)).With(FontSize(13), Foreground(c.on_surface_variant), Grow()),
      Button(UseString(msg::disconnectBrowsers)).With(Enabled(!busy)).OnClick(disconnect),
    }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center))),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch));
}
}

[[huxerui::composable]]
View Extensions(ModelPtr model) {
  using desktop::Browser;
  using desktop::Result;
  const auto& c = UseTheme().colors;
  auto scope = UseApplicationTaskScope();
  auto windowScope = UseTaskScope();
  auto app = UseApplication();
  auto clipboard = app.Clipboard();
  auto state = model->installation;
  auto selected = model->browser;
  auto browser = static_cast<Browser>(selected.Get());
  auto copied = UseString(msg::copied), failed = UseString(msg::copyFailed);
  auto missing = UseString(msg::noBrowser), installError = UseString(msg::installError);
  auto openFailed = UseString(msg::openFailed);
  auto prepare = [=](bool store) {
    if (state->busy()) return;
    state = desktop::Installation{Result::preparing};
    scope.Launch([state, clipboard, browser, store, model, missing, installError, openFailed, copied, failed]() -> Task<void> {
      auto prepared = co_await RunWorker([browser, store] {
        const auto root = startup.exe.parent_path().parent_path();
        auto source = root / "extension";
        if (!store && fs::is_directory(root / "vendor/rivulo-extension/extension"))
          source = root / "vendor/rivulo-extension/extension";
        return desktop::install(browser, startup.program, source, startup.root, store);
      });
      if (prepared.result != Result::ready) {
        model->toast(prepared.result == Result::missing ? missing : installError);
        state = desktop::Installation{};
        co_return;
      }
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
  std::function<void()> disconnect;
#ifdef _WIN32
  auto done = UseString(msg::disconnected), error = UseString(msg::disconnectError);
  disconnect = [=] {
    if (state->busy()) return;
    state = desktop::Installation{Result::disconnecting};
    scope.Launch([state, model, done, error]() -> Task<void> {
      bool ok = co_await RunWorker([] {
        return desktop::packagedMsix() ? desktop::disconnectMsix(/*keepKeys=*/true)
                                       : desktop::disconnectBrowsers(startup.program, startup.root);
      });
      state = desktop::Installation{};
      model->toast(ok ? done : error);
    });
  };
#endif
  auto path = state->selection;
  auto folderFailed = UseString(msg::extensionFolderError);
  auto copyLabel = UseString(msg::copyExtension), folderLabel = UseString(msg::extensionFolder);
  return panel(UseString(msg::browserSetup), Glyph::link, Column {
    BrowserControls(selected, state, prepare, disconnect),
    path.empty() ? View{} : View(Row {
        Text(displayPath(path)).With(FontSize(13), Grow()),
        IconButton(symbol(Glyph::link), copyLabel).With(Tooltip(copyLabel)).OnClick([=] {
          auto ok = clipboard->WriteText(displayPath(path));
          model->toast(ok ? copied : failed);
        }),
        IconButton(symbol(Glyph::folder), folderLabel).With(Tooltip(folderLabel)).OnClick([=] {
          windowScope.Launch([app, path, browser, model, folderFailed]() -> Task<void> {
            bool ok = co_await showPath(app, path, browser == Browser::firefox, true);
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
  const auto closeDialog = UseString(msg::updateCloseDialog);
  const auto pauseTransfers = UseString(msg::updatePauseTransfers);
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
        auto canRestart = [model, closeDialog, pauseTransfers] {
          if (model->quitting) return false;
          const auto block = updates::restartBlock(model->adding.Get(), model->reviewWindow,
                                                   model->tasks.counts->can(Action::pause));
          if (block == updates::RestartBlock::none) return true;
          model->toast(block == updates::RestartBlock::dialog ? closeDialog : pauseTransfers);
          return false;
        };
        if (!canRestart()) co_return;
        if (!(co_await update.apply(canRestart)) && update.phase.Get() != ready)
          model->toast(installFailed);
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
  auto app = UseApplication();
  const auto failed = UseString(msg::openFailed);
  auto openPage = [scope, app, model, failed](std::size_t index) {
    scope.Launch([app, model, index, failed]() -> Task<void> {
      const auto url = std::string("https://github.com/") +
          (index == desktop::projects.size() ? "FarnaHerry/rivulo/releases/latest" : desktop::projects.at(index));
      if (co_await app.OpenUriAsync(Uri(url))) co_return;
      if (!desktop::allowOpenFallback() || !(co_await RunWorker(desktop::openProjectUrl, url)))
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
View CookieSettings(ModelPtr model) {
  const auto& c = UseTheme().colors;
  auto picker = UseService<FilePicker>();
  auto scope = UseTaskScope();
  const auto sites = model->cookies.Get();
  auto removeLabel = UseString(msg::cookieRemove);
  auto entriesLabel = UseString(msg::cookieEntries);
  std::vector<View> items;
  if (sites.empty()) {
    items.push_back(Text(UseString(msg::cookieEmpty)).With(FontSize(13), Foreground(c.on_surface_variant)));
  } else {
    for (std::size_t i = 0; i < sites.size(); ++i) {
      if (i > 0) items.push_back(rule(c));
      const auto& site = sites[i];
      items.push_back(Row {
        Text(site.host).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis).With(Grow(), FontSize(14)),
        Text(std::to_string(site.count) + " " + entriesLabel).With(FontSize(13), Foreground(c.on_surface_variant)),
        Button(removeLabel).OnClick([host = site.host] { service->removeCookies(host); }),
      }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)).Key(site.host));
    }
  }
  return panel(UseString(msg::siteCookies), Glyph::link, Column {
    Text(UseString(msg::siteCookiesHint)).With(FontSize(13), Foreground(c.on_surface_variant)),
    Row {
      DraftField(model->cookieHost, UseString(msg::cookieDomain), UseString(msg::cookieDomainHint)).With(Grow()),
      Button(UseString(msg::cookieImport)).With(Frame{.height = 40}, Background(c.primary_container),
          Foreground(c.on_primary_container), Enabled(picker->CanOpenFiles())).OnClick([scope, picker, model] {
        scope.Launch([picker, model]() -> Task<void> {
          FilePickerFilter filter{.name = "Netscape Cookies", .extensions = {"txt"}};
          auto file = co_await picker->OpenFileAsync(std::move(filter));
          if (file && file->AsFile()) {
            model->grants.push_back(*file);
            service->importCookies(model->cookieHost->text, asPath(file->AsFile()->Path()));
          }
        });
      }),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::End)),
    rule(c),
    Column(std::move(items)).With(Spacing(8), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Stretch)), c);
}

[[huxerui::composable]]
View SettingsContent(ModelPtr model, SettingsPage page) {
  switch (page) {
    case SettingsPage::general: return GeneralSettings(model);
    case SettingsPage::downloads: return DownloadSettings(model);
    case SettingsPage::network:
      return Column {
        EngineSettings(model, page),
        CookieSettings(model),
      }.With(Spacing(14), CrossAlign(CrossAxisAlignment::Stretch));
    case SettingsPage::bt:
    case SettingsPage::ed2k: return EngineSettings(model, page);
    case SettingsPage::about: return AboutSettings(model);
  }
  std::unreachable();
}

[[huxerui::composable]]
View Settings(ModelPtr model) {
  const auto& theme = UseTheme();
  const auto& c = theme.colors;
  auto page = model->settingsPage.Get();
  const auto tab = [=](SettingsPage key, std::string label) {
    bool selected = page == key;
    return Row {
      Head(label, 14, selected ? c.primary : c.on_surface_variant),
    }.With(Frame{.height = 40}, Grow(), CornerRadius(theme.shapes.small), Focusable(true), feedback(c.primary),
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
    }.With(Spacing(theme.spacing.extra_small), Padding(theme.spacing.extra_small), Background(c.surface), CornerRadius(theme.shapes.medium)),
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
  const auto& counts = model->tasks.counts.Get();
  const int active = counts[Status::downloading], queued = counts[Status::queued], paused = counts[Status::paused];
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

// The flexible gap and optional review button make the row positions dynamic.
// Paint one shared highlight behind the buttons without moving their hit areas.
struct SidebarSelection {
  struct Selected { using Value = bool; };
  struct Extension;
  DesktopPage page;
  int filter;
  bool loaded;
  Color fill;
  TweenSpec motion;
  bool operator==(const SidebarSelection&) const = default;
};

struct SidebarSelection::Extension final : NodeExtension {
  SidebarSelection selection;
  Rect target{};
  MotionController y;
  bool slide = false;

  Extension(ViewNode&, const SidebarSelection& initial) : selection(initial) {}

  void Update(ViewNode&, const SidebarSelection& next) {
    // Restoring the saved home page should not animate from the default page.
    slide = selection.loaded && (selection.page != next.page || selection.filter != next.filter);
    selection = next;
    InvalidatePaint(PaintInvalidation::Content);
  }

  FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
    if (frame.reduced_motion) slide = false;
    const auto step = y.Advance(frame);
    if (step.changed) InvalidatePaint(PaintInvalidation::Content);
    // The new destination is measured after OnFrame.
    return {.needs_frame = slide || step.needs_frame, .wake_after = step.wake_after};
  }

  PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
    const bool animate = std::exchange(slide, false);
    for (const auto& row : node.Children()) {
      if (!row.LayoutValueOr<Selected>(false)) continue;
      const auto offset = row.LayoutOffset();
      const auto size = row.LayoutSize();
      const Rect bounds{offset.x, offset.y, size.width, size.height};
      if (bounds == target) return PaintInvalidation::None;
      if (animate && target.height > 0) y.AnimateTo(bounds.y, selection.motion);
      else y.Set(bounds.y);
      target = bounds;
      return PaintInvalidation::Content;
    }
    return PaintInvalidation::None;
  }

  void PaintBehindContent(const ViewNode&, PaintContext& context) const override {
    if (target.height <= 0) return;
    context.DrawRect({target.x, y.Value(), target.width, target.height}, selection.fill, CornerRadii{10});
  }
};

View navItem(bool compact, Glyph glyph, std::string label, bool selected, int count, const ColorScheme& c,
             std::function<void()> click) {
  auto fg = selected ? c.primary : c.on_surface_variant;
  if (compact) {
    auto hint = count > 0 ? std::format("{} ({})", label, count) : label;
    return IconButton(symbol(glyph), hint)
        .With(Frame{.height = 41}, Tooltip(hint), CornerRadius(10), Background(Color::Transparent()), Foreground(fg),
              Semantics{.role = SemanticRole::Button, .label = hint, .selected = selected})
        .LayoutValue<SidebarSelection::Selected>(selected)
        .OnClick(std::move(click));
  }
  return Row {
    mark(glyph, fg, 19),
    Head(label, 14, selected ? c.primary : c.on_surface),
    Spacer(),
    count <= 0 ? View{} : View(Text(std::to_string(count)).With(FontSize(13), Foreground(fg))),
  }.With(Frame{.height = 41}, Padding(EdgeInsets::Symmetric(12, 0)), Spacing(11), CornerRadius(10),
         CrossAlign(CrossAxisAlignment::Center), Focusable(true), feedback(c.primary),
         Semantics{.role = SemanticRole::Button, .label = label, .selected = selected})
   .LayoutValue<SidebarSelection::Selected>(selected)
   .OnClick(std::move(click));
}

[[huxerui::composable]]
View Sidebar(ModelPtr model, bool wide) {
  const bool compact = !wide;
  const auto& theme = UseTheme();
  const auto& c = theme.colors;
  auto titles = UseGroups();
  const auto& totals = model->tasks.counts.Get();
  const std::array counts{totals.total(), totals.active(), totals[Status::complete]};
  auto page = model->page.Get();
  auto adding = model->adding.Get();
  auto review = UseString(msg::review);
  auto openReview = [model] {
    model->begin(model->proposed.Get());
    model->proposed = std::string{};
  };
  int filter = model->tasks.filter.Get();
  return Column {
    model->proposed->empty() || adding ? View{} :
        compact ? View(IconButton(symbol(Glyph::link), review)
            .With(Tooltip(review), Background(c.primary_container), CornerRadius(9)).OnClick(openReview)) :
            View(Button(review).OnClick(openReview)),
    ForEach(std::array{0,1,2}, [=](int i) {
      return navItem(compact, std::array{Glyph::all, Glyph::download, Glyph::done}[i], titles[i], page == DesktopPage::tasks && filter == i, counts[i], c, [model, i] {
        if (model->tasks.filter.Get() != i) model->tasks.page = 1;
        model->tasks.filter = i;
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
  }.With(Frame{.width = wide ? 210.0F : 72.0F}, Padding(EdgeInsets::Symmetric(wide ? 16 : 12, 16)), Spacing(5),
         Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch),
         SidebarSelection{page, filter, model->loaded.Get(), c.primary_container,
                          TweenSpec{theme.motion.normal, theme.motion.enter}});
}

[[huxerui::composable]]
View EmptyState(ModelPtr model) {
  const auto& c = UseTheme().colors;
  const bool noTasks = model->tasks.counts->total() == 0;
  const bool search = !model->tasks.query->text.empty();
  return Column {
    Spacer(),
    Image(inboxArt(c)).With(Frame{178, 125}),
    Head(search ? UseString(msg::noMatch) : noTasks ? UseString(msg::noTasks) : UseString(msg::empty), 19, c.on_surface),
    Text(search ? UseString(msg::searchHint) :
         noTasks ? UseString(msg::emptyHint) : UseString(msg::groupHint))
        .With(FontSize(14), Foreground(c.on_surface_variant)),
    search ? View(Button(UseString(msg::clear)).OnClick([model] { model->tasks.search({}); })) :
        noTasks ? View{} :
                  View(Button(UseString(msg::showAll)).OnClick([model] { model->tasks.filter = 0; })),
    Spacer(),
  }.With(Grow(), Spacing(12), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View SortButton(ModelPtr model) {
  auto anchor = UseViewHandle();
  auto menu = UseMenu();
  const auto order = model->tasks.order.Get();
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
            model->tasks.page = 1;
            model->tasks.order = SortOrder{key, selected ? !descending : descending};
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
  const auto& counts = model->tasks.counts.Get();
  auto control = [&](Action action, Glyph glyph, std::string label) {
    bool enabled = counts.can(action);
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
    }.With(Spacing(2), CrossAlign(CrossAxisAlignment::Center), Background(c.surface_container_low), CornerRadius(12)),
    IconButton(symbol(Glyph::add), add)
        .With(Tooltip(add), Background(c.primary), Foreground(c.on_primary), CornerRadius(12), Enabled(model->loaded.Get()))
        .OnClick([model] { model->begin(); }),
  }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TaskSearch(ModelPtr model) {
  auto& tasks = model->tasks;
  auto search = TextField(tasks.query).Placeholder(UseString(msg::search)).LeadingIcon(symbol(Glyph::search))
      .Variant(TextFieldVariant::Outlined)
      .OnChanged([model](const TextEditingValue& value) { model->tasks.search(value); });
  if (!tasks.query->text.empty())
    search = std::move(search).TrailingIcon(symbol(Glyph::close), UseString(msg::clear))
        .OnTrailingIconClick([model] { model->tasks.search({}); });
  return std::move(search).With(Frame{.max_width = 224}, Grow());
}

[[huxerui::composable]]
View TaskHeading(ModelPtr model) {
  const auto& c = UseTheme().colors;
  const auto& tasks = model->tasks;
  const auto ids = tasks.visible.Get();
  return Row {
    Head(UseGroups()[tasks.filter.Get()], 22, c.on_surface),
    Text(std::to_string(ids ? ids->size() : 0))
        .With(Foreground(c.on_surface_variant), FontSize(13), Background(c.surface_container_high),
              Padding(EdgeInsets::Symmetric(8, 2)), CornerRadius(8)),
  }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TaskPager(ModelPtr model, TaskPage page) {
  const auto& c = UseTheme().colors;
  const auto sizes = Preferences::pageSizes;
  const auto selected = std::ranges::find(sizes, model->prefs->pageSize) - sizes.begin();
  const auto perPage = UseString(msg::pageSize);
  const auto previous = UseString(msg::previousPage), next = UseString(msg::nextPage);
  const auto label = UseString(msg::pageNumber), error = UseString(msg::invalidPage);
  const auto current = TextEditingValue::FromText(std::to_string(page.number));
  auto input = UseState(current);
  Lifecycle([input, current] { input = current; }, page.number);
  auto go = [model, input](std::size_t number) {
    model->tasks.page = number;
    input = TextEditingValue::FromText(std::to_string(number));
  };
  auto submit = [model, input, page, go, error] {
    if (auto value = page.parse(input->text)) go(*value);
    else {
      go(page.number);
      model->toast(error);
    }
  };
  return Row {
    Text(perPage).With(FontSize(13), Foreground(c.on_surface_variant)),
    Select(sizes, static_cast<std::size_t>(selected), [](int size) {
      return Text(std::to_string(size)).Key(size);
    }).OnChanged([model, sizes, go](std::size_t i) {
      if (model->prefs->pageSize == sizes[i]) return;
      go(1);
      model->change([size = sizes[i]](Preferences& p) { p.pageSize = size; });
    }).With(Frame{.width = 140}, Semantics{.label = perPage}),
    Spacer(),
    IconButton(symbol(Glyph::previous), previous)
        .With(Enabled(page.number > 1), Tooltip(previous))
        .OnClick([page, go] { go(page.number - 1); }),
    TextField(input).Variant(TextFieldVariant::Outlined)
        .Align(TextAlign::Center)
        .InputConfiguration({.type = TextInputType::Number, .action = TextInputAction::Go})
        .OnChanged([input](const TextEditingValue& value) { input = value; })
        .OnSubmitted(submit)
        .On<ViewEvents::FocusChanged>([input, current](bool focused) {
          auto value = current;
          if (focused) value.selection.anchor = 0;
          input = value;
        })
        .With(Frame{.width = 76}, Semantics{.label = label}, Tooltip(label)),
    Text("/ " + std::to_string(page.pages)).With(FontSize(14), Foreground(c.on_surface_variant)),
    IconButton(symbol(Glyph::next), next)
        .With(Enabled(page.number < page.pages), Tooltip(next))
        .OnClick([page, go] { go(page.number + 1); }),
  }.With(Spacing(8), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TaskResults(ModelPtr model) {
  const auto& tasks = model->tasks;
  auto scope = UseTaskScope();
  const auto revision = tasks.revision.Get();
  const auto order = tasks.order.Get();
  const auto filter = tasks.filter.Get();
  Lifecycle([=] {
    auto work = scope.Launch([model, revision, order, filter]() -> Task<void> {
      auto& list = model->tasks;
      auto ids = co_await RunWorker(TaskList::select, list.snapshot(), filter, list.query->text, order);
      if (revision == list.revision.Get() && order == list.order.Get() && filter == list.filter.Get()) {
        list.page = TaskPage(ids->size(), model->prefs->pageSize, list.page.Get()).number;
        list.visible = std::move(ids);
      }
    });
    return [work] { work.Cancel(); };
  }, revision, order, filter);
  const auto ids = tasks.visible.Get();
  if (!ids) return View(Spacer());
  if (ids->empty()) return EmptyState(model);
  const auto size = model->prefs->pageSize;
  const TaskPage page(ids->size(), size, tasks.page.Get());
  return Column {
    VirtualList(page.count, [model, ids, offset = page.offset](std::size_t index) {
      const auto id = ids->at(offset + index);
      return Row {TaskRow(model, id).With(Grow())}.With(Padding(railGutter)).Key(id);
    }).ItemExtent(taskCardHeight).With(UseScrollRail(), Grow(), Spacing(12))
        .Key(std::to_string(size) + "/" + std::to_string(page.number)),
    TaskPager(model, page),
  }.With(Grow(), Spacing(12), CrossAlign(CrossAxisAlignment::Stretch));
}

[[huxerui::composable]]
View Tasks(ModelPtr model) {
  return Column {
    Row {
      TaskHeading(model),
      Row {TaskSearch(model)}.With(Grow(), MainAlign(MainAxisAlignment::End)),
      TaskActions(model),
    }.With(Spacing(10), CrossAlign(CrossAxisAlignment::Center)),
    TaskResults(model),
  }.With(Grow(), Spacing(16), CrossAlign(CrossAxisAlignment::Stretch));
}

View App();

#ifdef __APPLE__
constexpr bool transparentFrame = true;
#else
constexpr bool transparentFrame = false;
#endif
const WindowOptions windowOptions{
    .title = "Rivulo", .initial_size = {1080.0F, 700.0F}, .minimum_size = Size{720, 510},
    .chrome_mode = WindowChromeMode::Custom, .title_bar_height = 48.0F,
    .transparent_background = transparentFrame};

void showDesktop(const ModelPtr& model, ApplicationHandle app, [[maybe_unused]] const std::string& token = {}) {
  if (model->quitting) return;
  if (model->retired) {
    model->window = app.OpenWindow([] { return App(); }, windowOptions);
    model->retired = false;
  }
  if (model->window && model->window->IsOpen()) {
    auto window = *model->window;
#ifdef __linux__
    if (!token.empty()) desktop::applyActivationToken(window, token);
    // GTK present maps hidden windows and unminimizes them. Restore also unmaximizes.
#else
    if (window.LifecycleState() == WindowLifecycleState::Background) window.Restore();
    window.Show();
#endif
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
  bool follow = model->appearance.Get() == Appearance::system;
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
#ifndef __linux__
  auto notifications = app.LocalNotifications();
#endif
  auto completed = UseString(msg::completedNotice), failed = UseString(msg::failedNotice);
  auto saveError = UseString(msg::saveError);
  auto removeError = UseString(msg::removeFailed);
  auto captureExpired = UseString(msg::captureExpired);
  auto reviewFailed = UseString(msg::reviewFailed);
  auto blocked = UseString(msg::engineBlocked);
  const auto updateFound = UseString(msg::updateFound);
  const auto updateFailed = UseString(msg::updateInstallFailed);
  const bool loaded = model->loaded.Get();
#ifdef __APPLE__
  const bool wantsNotifications = loaded && model->prefs->notifications;
  Lifecycle([=] {
    if (!wantsNotifications || std::getenv("RIVULO_UI_SMOKE") || !notifications.Capabilities().can_show) return;
    scope.Launch([notifications]() -> Task<void> {
      if (co_await notifications.CheckAuthorizationAsync() == PermissionStatus::NotDetermined)
        co_await notifications.RequestAuthorizationAsync();
    });
  }, wantsNotifications);
#endif
  Lifecycle([=] {
    if (!loaded || model->updates.initialized || std::getenv("RIVULO_UI_SMOKE")) return;
    model->updates.initialized = true;
    scope.Launch([model, updateFound, updateFailed]() -> Task<void> {
      auto& update = model->updates;
      if (auto diagnostic = co_await update.confirmStartup())
        model->toast(diagnostic->empty() ? updateFailed : updateFailed + " · " + *diagnostic);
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
    model->notify = [weak = std::weak_ptr<Model>(model), scope, app, completed, failed]
                    (const Download& task, std::optional<Status> previous, bool restored) {
      auto target = weak.lock();
      if (!target || target->quitting) return;
      auto lifecycle = app.LifecycleState();
      // AppKit can keep the application active while its only window is minimized.
      if ((!target->window || !target->window->IsOpen() ||
           target->window->LifecycleState() == WindowLifecycleState::Background) &&
          (!target->reviewWindow || !target->reviewWindow->IsOpen() ||
           target->reviewWindow->LifecycleState() == WindowLifecycleState::Background))
        lifecycle = ApplicationLifecycleState::Background;
      const auto notice = taskNotice(task.status.state, previous, restored, lifecycle, target->prefs->notifications);
      if (notice == TaskNotice::none) return;
      const bool ok = task.status.state == Status::complete;
      auto message = (ok ? completed : failed) + " · " + filename(task);
      auto fallback = ok || task.status.errorCode.empty() ? message : message + " · " + task.status.errorCode;
      if (notice == TaskNotice::inApp) {
        target->toast(std::move(fallback));
        return;
      }
#ifdef __linux__
      target->notifications->show(std::move(message), [scope, weak, fallback] {
        scope.Post([weak, fallback] {
          if (auto model = weak.lock(); model && !model->quitting) model->toast(fallback);
        });
      });
#else
      scope.Launch([weak, app, id = task.id, message, fallback]() -> Task<void> {
        bool sent = false;
        auto notifications = app.LocalNotifications();
        if (notifications.Capabilities().can_show) {
          const auto result = co_await notifications.ShowAsync({
              .identifier = "rivulo." + std::to_string(id), .title = "Rivulo", .body = message});
          sent = result == LocalNotificationOperationStatus::Accepted;
        }
        if (!sent) {
          if (auto model = weak.lock()) model->toast(fallback);
        }
      });
#endif
    };
  }, completed, failed, saveError, removeError, captureExpired, reviewFailed, blocked);
  bool tray = app.SystemTray().IsAvailable();
  Lifecycle([window, tray] {
    if (!tray) window.Show();
  }, tray);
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
          page == DesktopPage::monitor ? EngineMonitor(model) : Tasks(model),
      }.With(Grow(), Padding(EdgeInsets::Symmetric(wide ? 24 : 16, 24)), Spacing(16), CrossAlign(CrossAxisAlignment::Stretch)),
    }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Background(c.background), CrossAlign(CrossAxisAlignment::Stretch),
         Dialog {
           .visible = adding || model->details.Get() != 0 || model->removing.Get() != 0,
           .content = [model] {
             if (model->adding.Get()) return NewTask(model).Key("new-task");
             if (model->removing.Get()) return RemoveTask(model).Key("remove-task");
             return TaskDetails(model).Key("task-details");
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

void finishInlineCapture(const ModelPtr& target, ApplicationHandle app, bool allowHide = true) {
  if (!target->capturing.Get()) return;
  if (auto review = target->inlineReview.Get()) {
    review->leaveForm(true);
    target->inlineReview = std::shared_ptr<Model>{};
  }
  target->activeOffer.clear();
  target->capturing = false;
  if (target->window && target->window->IsOpen()) {
    auto window = *target->window;
    if (allowHide && app.SystemTray().IsAvailable()) window.Hide();
    (void)window.SetMinimumSize(windowOptions.minimum_size);
    (void)window.SetClientSize(windowOptions.initial_size);
  }
}

[[huxerui::composable]]
View InlineReviewBody(ModelPtr review) {
  UseWindowToasts(review);
  return NewTask(review);
}

[[huxerui::composable]]
View InlineReview(ModelPtr model) {
  auto window = UseWindow();
  auto review = model->inlineReview.Get();
  auto resized = UseState(false);
  Lifecycle([model, window, resized] {
    model->window = window;
    if (resized.Get()) return;
    resized = true;
    (void)window.SetMinimumSize(Size{440, 342});
    (void)window.SetClientSize({editorWidth, editorHeight});
  });
  window.OnShortcut(Key::Escape, {}, [model, window] {
    if (!model->capturing.Get()) return false;
    window.Close();
    return true;
  });
  if (review) {
    review->window = window;
    return InlineReviewBody(review).Key("inline-review");
  }
  const auto& c = UseTheme().colors;
  return Column {
    WindowTitleBar {
      Row {
        Image(icon).With(Frame{26, 26}),
        Head(UseString(msg::browserDownload), 16, c.on_surface).With(Grow()),
      }.With(Spacing(10), Grow(), CrossAlign(CrossAxisAlignment::Center)),
    }.With(Frame{.height = editorTitleHeight}, Padding(EdgeInsets::Symmetric(18, 0)),
           CrossAlign(CrossAxisAlignment::Center)),
    rule(c),
    Column {
      Text(UseString(msg::loading)).With(FontSize(14), Foreground(c.on_surface_variant)),
    }.With(Grow(), MainAlign(MainAxisAlignment::Center), CrossAlign(CrossAxisAlignment::Center)),
  }.With(Background(c.surface), CrossAlign(CrossAxisAlignment::Stretch));
}

// A cold browser launch reuses the native window for the desktop. Keep a single
// close handler across both compositions and decide from the current state.
void UseMainWindowClose(const ModelPtr& model) {
  auto window = UseWindow();
  auto app = UseApplication();
  auto scope = UseApplicationTaskScope();
  // Minimize stays native, including requests from the Windows taskbar.
  window.OnCloseRequest([window, model, app, scope] {
    if (model->retired || model->quitting) return false;
    if (model->capturing.Get()) {
      if (app.SystemTray().IsAvailable()) {
        finishInlineCapture(model, app);
        return true;
      }
      if (auto active = model->inlineReview.Get()) active->leaveForm(true);
    }
    if (!model->loaded.Get() || !model->prefs->closeToTray || !app.SystemTray().IsAvailable()) {
      model->quitting = true;
      app.Quit();
      return true;
    }
    if (!model->prefs->lightweight) {
#ifdef __linux__
      // Unmapping GTK cancels pointer input synchronously. Finish dispatching
      // the title-bar click before hiding the window.
      scope.Post([window] { if (window.IsOpen()) window.Hide(); });
#else
      window.Hide();
#endif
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
}

[[huxerui::composable]]
View Root(ModelPtr model) {
  if (!model->standalone) {
    UseTray(model);
    UseMainWindowClose(model);
  }
  const auto mode = model->appearance.Get();
  bool dark = isDark(mode, UseSystemThemeBrightness());
  auto theme = rivuloTheme(dark);
  const auto& c = theme.colors;
  auto definition = HuxerThemeDefinition(theme, {.glass = false});
  const bool compact = model->standalone || model->capturing.Get();
  if (compact) {
    // Leave the cancel, return and start buttons visible during validation.
    definition.Set(ToastStyle{
        .surface = {.background = c.inverse_surface, .corner_radii = CornerRadii{8.0F}},
        .text_style = {Font::System(14), c.inverse_on_surface},
        .viewport_padding = {.top = 16, .right = 16, .bottom = 64, .left = 16}});
  }
  return Theme {definition, model->standalone ? BrowserReview(model) :
      model->capturing.Get() ? InlineReview(model) : Desktop(model)};
}

View WindowContent(ModelPtr model) {
  auto window = UseWindow();
  const bool rounded = !window.IsMaximized() && !window.IsFullscreen();
  auto applyFrame = [window, rounded] { updateWindowFrame(window, rounded); };
#if defined(_WIN32) || defined(__linux__)
  // Win32 and non-composited X11 regions must follow the physical window size.
  Lifecycle(applyFrame, rounded, window.ClientSize(), window.CurrentDisplay(), window.IsMinimized());
#else
  Lifecycle(applyFrame, rounded);
#endif
  auto language = model->language.Get();
  auto locale = language == Language::system ? UseService<Resources>()->Configuration().locale :
      Locale::FromLanguageTag(language == Language::chinese ? "zh-CN" : "en-US");
  return ProvideEnvironment(locale, Scope([model] { return Root(model); }));
}

View App() { return WindowContent(UseService<Model>()); }

ModelPtr makeReviewModel(const ModelPtr& target, const Change& change) {
  auto review = std::make_shared<Model>();
  review->standalone = true;
  review->loaded = true;
  review->prefs = target->prefs;
  review->appearance = target->appearance;
  review->language = target->language;
  review->capture = change.capture;
  review->canReturnToBrowser = change.canReturnToBrowser;
  review->suggestedName = change.suggestedName;
  review->browserSize = change.browserSize;
  review->begin(change.proposed);
  return review;
}

void openReview(ModelPtr target, const Change& change, ApplicationHandle app) {
  // The editor owns a separate draft, independent of the main window's lifetime.
  auto review = makeReviewModel(target, change);
  try {
    auto window = app.OpenWindow([review] { return WindowContent(review); }, WindowOptions{
        .title = "Rivulo", .initial_size = {editorWidth, editorHeight}, .minimum_size = Size{440, 342},
        .chrome_mode = WindowChromeMode::Custom, .title_bar_height = editorTitleHeight,
        .transparent_background = transparentFrame});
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
        .viewport_breakpoints = {.expanded_width = 920},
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
          const auto& initial = app.StartupActivation();
          const bool urlCapture = initial && std::holds_alternative<UrlActivation>(*initial) &&
              std::get<UrlActivation>(*initial).url.Scheme() == "rivulo" &&
              std::get<UrlActivation>(*initial).url.Authority() == std::optional<std::string_view>{"capture"};
          if (std::exchange(startup.background, false) || urlCapture)
            model->capturing = true;
          auto tray = app.SystemTray();
          auto show = [model, app] { showDesktop(model, app); };
          tray.OnActivate(show);

          auto scope = UseApplicationTaskScope();
#ifdef __linux__
          model->notifications = std::make_shared<desktop::Notifications>(
              [scope, app, weak = std::weak_ptr<Model>(model)](std::string token) {
                scope.Post([weak, app, token = std::move(token)] {
                  if (auto target = weak.lock()) showDesktop(target, app, token);
                });
              });
#endif
          if (auto smoke = std::getenv("RIVULO_UI_SMOKE")) {
            if (std::string_view(smoke) == "settings") model->page = DesktopPage::settings;
            if (std::string_view(smoke) == "about") {
              model->page = DesktopPage::settings;
              model->settingsPage = SettingsPage::about;
            }
            if (std::string_view(smoke) == "monitor") model->page = DesktopPage::monitor;
            if (std::string_view(smoke) == "edge" || std::string_view(smoke) == "firefox") {
              auto browser = std::string_view(smoke) == "edge" ? desktop::Browser::edge : desktop::Browser::firefox;
              model->browser = static_cast<std::size_t>(browser);
              model->page = DesktopPage::extensions;
            }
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
                  } else if (change.cookies) {
                    target->cookies = std::move(*change.cookies);
                  } else if (change.captureExpired) {
                    target->toast(target->captureExpired);
                  } else if (change.preferences) {
                    target->applyPreferences(*change.preferences);
                    if (!target->loaded.Get() && target->page.Get() == DesktopPage::tasks) {
                      switch (change.preferences->home) {
                        case HomePage::monitor: target->page = DesktopPage::monitor; break;
                        case HomePage::extensions: target->page = DesktopPage::extensions; break;
                        case HomePage::settings: target->page = DesktopPage::settings; break;
                        default: target->tasks.filter = static_cast<int>(change.preferences->home); break;
                      }
                    }
                    target->loaded = true;
                  } else if (change.task) target->update(std::move(*change.task), change.restored);
                  else if (change.forgotten) {
                    if (target->removing.Get() == change.forgotten) target->requestRemoval();
                    if (target->details.Get() == change.forgotten) target->details = 0;
                    target->tasks.forget(change.forgotten);
                  } else if (change.removalFailed) target->toast(target->removeError);
                  else if (!change.proposed.empty()) {
                    if (change.fromSystem && !target->adding.Get() && !target->removing.Get() && !target->details.Get()) {
                      showDesktop(target, app);
                      target->begin(change.proposed);
                    } else if (change.capture.empty()) target->proposed = change.proposed;
                    else if (!target->quitting) {
                      if (target->capturing.Get() && !target->inlineReview.Get()) {
                        auto review = makeReviewModel(target, change);
                        review->window = target->window;
                        target->activeOffer = change.capture;
                        target->inlineReview = review;
                      } else {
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
                    }
                  } else if (!change.capture.empty()) {
                    if (target->activeOffer == change.capture) {
                      if (target->capturing.Get() && target->inlineReview.Get())
                        finishInlineCapture(target, app, true);
                      else if (target->reviewWindow && target->reviewWindow->IsOpen())
                        target->reviewWindow->Close();
                    }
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
#ifdef _WIN32
  desktop::registerNotifications(startup.packaged);
  const bool msix = desktop::packagedMsix();
  if (msix) desktop::pruneMissingMsixHosts(/*keepKeys=*/true);
#endif
  int code = RunApplication();
  service.reset();
#ifdef _WIN32
  if (msix) desktop::pruneMissingMsixHosts();
#endif
  return code;
}
}
