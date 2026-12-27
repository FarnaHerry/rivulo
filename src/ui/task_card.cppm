export module rivulo.task_card;
import std;
import huxerui;
import app.resources;
import rivulo.download_service;
import rivulo.task_list;
import rivulo.art;

namespace rivulo::ui {
using namespace huxerui;
namespace msg = ::app::strings;

export std::string bytes(std::uint64_t n) {
  double value = static_cast<double>(n);
  for (auto unit : {"B", "KB", "MB", "GB", "TB"}) {
    if (value < 1024) return std::format("{:.1f} {}", value, unit);
    value /= 1024;
  }
  return std::format("{:.1f} PB", value);
}

struct FileStyle {
  Glyph glyph;
  StringResource label;
  Color accent;
};

FileStyle fileStyle(FileKind kind, const ThemeSpec& theme) {
  const bool dark = theme.brightness == ThemeBrightness::Dark;
  switch (kind) {
    case FileKind::video:
      return {Glyph::video, msg::kindVideo, dark ? Color::Rgb(197, 169, 255) : Color::Rgb(114, 71, 190)};
    case FileKind::audio:
      return {Glyph::audio, msg::kindAudio, dark ? Color::Rgb(250, 160, 203) : Color::Rgb(176, 51, 115)};
    case FileKind::image:
      return {Glyph::photo, msg::kindImage, dark ? Color::Rgb(96, 213, 205) : Color::Rgb(0, 117, 114)};
    case FileKind::archive:
      return {Glyph::archive, msg::kindArchive, dark ? Color::Rgb(255, 173, 115) : Color::Rgb(177, 78, 14)};
    case FileKind::document:
      return {Glyph::document, msg::kindDocument, dark ? Color::Rgb(133, 191, 255) : Color::Rgb(38, 100, 182)};
    case FileKind::pdf:
      return {Glyph::book, msg::kindPdf, dark ? Color::Rgb(255, 147, 143) : Color::Rgb(192, 53, 56)};
    case FileKind::application:
      return {Glyph::installer, msg::kindApplication, dark ? Color::Rgb(166, 178, 255) : Color::Rgb(74, 83, 191)};
    case FileKind::torrent: return {Glyph::torrent, msg::kindTorrent, theme.colors.primary};
    case FileKind::magnet:
      return {Glyph::magnet, msg::kindMagnet, dark ? Color::Rgb(115, 213, 159) : Color::Rgb(21, 122, 77)};
    case FileKind::folder:
      return {Glyph::folder, msg::kindFolder, dark ? Color::Rgb(245, 196, 101) : Color::Rgb(152, 99, 5)};
    case FileKind::generic: return {Glyph::file, msg::kindFile, theme.colors.on_surface_variant};
  }
  std::unreachable();
}

[[huxerui::composable]]
View FileBadge(FileKind kind) {
  const auto& theme = UseTheme();
  const auto style = fileStyle(kind, theme);
  const auto label = UseString(style.label);
  auto tint = style.accent;
  tint.alpha = 0.11F;
  return Row {
    mark(style.glyph, style.accent, 26),
  }.With(Frame{48, 48}, MainAlign(MainAxisAlignment::Center), CrossAlign(CrossAxisAlignment::Center),
         CornerRadius(theme.shapes.medium), Background(tint), Tooltip(label),
         Semantics{.role = SemanticRole::Image, .label = label});
}

export std::string UseTaskState(Status status) {
  switch (status) {
    case Status::downloading: return UseString(msg::downloading);
    case Status::queued: return UseString(msg::waiting);
    case Status::paused: return UseString(msg::paused);
    case Status::complete: return UseString(msg::finished);
    case Status::failed: return UseString(msg::failed);
    case Status::removed: return UseString(msg::cancelled);
  }
  std::unreachable();
}

struct TaskStyle {
  Glyph glyph;
  Color accent;
};

TaskStyle taskStyle(Status status, const ThemeSpec& theme) {
  const auto& c = theme.colors;
  switch (status) {
    case Status::downloading: return {Glyph::download, c.primary};
    case Status::queued: return {Glyph::clock, c.on_surface_variant};
    case Status::paused: return {Glyph::pause, theme.brightness == ThemeBrightness::Dark
        ? Color::Rgb(244, 189, 111) : Color::Rgb(154, 90, 15)};
    case Status::complete: return {Glyph::done, c.primary};
    case Status::failed: return {Glyph::failed, c.error};
    case Status::removed: return {Glyph::close, c.on_surface_variant};
  }
  std::unreachable();
}

float fraction(const TaskStatus& s) {
  return s.total ? std::min(1.0F, float(s.completed) / float(s.total))
                 : std::clamp(s.mediaProgress, 0.0F, 1.0F);
}

// Only these leaves observe live transfer updates. The name, icon and commands
// stay mounted when aria2 reports a new speed, peer count or byte offset.
using LiveTask = huxerui::State<Download>;

[[huxerui::composable]]
View TaskBadge(LiveTask live, TaskStyle style, Color tint) {
  const auto& s = live->status;
  const bool compact = UseViewportClass() != ViewportClass::Expanded;
  auto label = UseTaskState(s.state);
  std::string speed;
  if (s.state == Status::downloading) {
    speed = bytes(s.speed) + "/s";
    label += "   " + speed;
  }
  if (s.state != Status::failed && !s.phase.empty()) label += "  " + s.phase;
  const auto& text = compact && !speed.empty() ? speed : label;
  return Row {
    mark(style.glyph, style.accent, 14),
    Text(text).LineLimit(1).Overflow(TextOverflow::Ellipsis)
        .With(Frame{.max_width = compact ? 154.0F : 230.0F}, Tooltip(label)),
    s.state == Status::downloading
        ? View(Text("·  " + UseString(msg::taskConnections) + " " + std::to_string(s.connections)).LineLimit(1))
        : View{},
  }.With(Spacing(6), Padding(EdgeInsets::Symmetric(8, 4)), CornerRadius(8), Background(tint),
         Foreground(style.accent), FontSize(12), CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]]
View TaskProgress(LiveTask live) {
  return ProgressBar(fraction(live->status));
}

[[huxerui::composable]]
View TaskMetrics(LiveTask live, Color accent) {
  const auto& s = live->status;
  const auto ratio = fraction(s);
  auto size = s.total ? bytes(s.completed) + "  /  " + bytes(s.total) : bytes(s.completed);
  if (s.speed && s.total > s.completed) {
    auto remaining = (s.total - s.completed) / s.speed;
    size += std::format("    {} {}:{:02}", UseString(msg::remaining), remaining / 60, remaining % 60);
  }
  return Row {
    Text(s.total || ratio > 0 ? std::format("{:.0f}%", ratio * 100) : "—").With(Foreground(accent)),
    Text(size).LineLimit(1).Overflow(TextOverflow::Ellipsis).With(Grow(), Tooltip(size)),
  }.With(FontSize(12), Foreground(UseTheme().colors.on_surface_variant), Spacing(8),
         CrossAlign(CrossAxisAlignment::Center));
}

export {
inline constexpr float taskCardHeight = 124.0F;

[[huxerui::composable]]
View TaskCard(InfoPtr info, LiveTask live, View actions) {
  const auto& theme = UseTheme();
  const auto& c = theme.colors;
  const auto style = taskStyle(info->status, theme);
  auto tint = style.accent;
  tint.alpha = 0.11F;
  return Row {
    FileBadge(info->kind),
    Column {
      Row {
        Text(info->name).LineLimit(1).Overflow(TextOverflow::MiddleEllipsis)
            .Style({Font::System(16).WithWeight(FontWeight::SemiBold), c.on_surface})
            .With(Grow(), Tooltip(info->name)),
        TaskBadge(live, style, tint),
      }.With(Spacing(12), CrossAlign(CrossAxisAlignment::Center)),
      Theme(ThemeDefinition{}.Set(ProgressBarStyle{
          .height = 5, .track_color = c.outline, .indicator = style.accent, .corner_radius = 2.5F}),
          TaskProgress(live)),
      Row {
        TaskMetrics(live, style.accent).With(Grow()),
        actions,
      }.With(Spacing(theme.spacing.small), CrossAlign(CrossAxisAlignment::Center)),
    }.With(Spacing(theme.spacing.small), Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
  }.With(Frame{.height = taskCardHeight}, Padding(theme.spacing.medium), Spacing(12), Background(c.surface_container_low),
         CornerRadius(theme.shapes.large), CrossAlign(CrossAxisAlignment::Center));
}
}
}
