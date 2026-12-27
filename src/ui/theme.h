#pragma once

namespace rivulo::ui {

// Both the desktop module and the native installer supply the HuxerUI types.
inline huxerui::ThemeSpec rivuloTheme(bool dark) {
  using namespace huxerui;
  auto theme = dark ? HuxerDarkThemeSpec() : HuxerLightThemeSpec();
  auto& c = theme.colors;
  c.primary = dark ? Color::Rgb(94, 196, 255) : Color::Rgb(14, 104, 208);
  c.on_primary = dark ? Color::Rgb(4, 32, 63) : Color::White();
  c.primary_container = dark ? Color::Rgb(22, 58, 96) : Color::Rgb(221, 239, 255);
  c.on_primary_container = c.primary;
  c.background = dark ? Color::Rgb(14, 22, 35) : Color::Rgb(243, 248, 254);
  c.surface = dark ? Color::Rgb(23, 35, 52) : Color::White();
  c.surface_container_low = c.surface;
  c.surface_container = dark ? Color::Rgb(28, 42, 62) : Color::Rgb(249, 251, 255);
  c.surface_container_high = dark ? Color::Rgb(37, 53, 75) : Color::Rgb(228, 237, 248);
  c.surface_container_highest = dark ? Color::Rgb(45, 65, 89) : Color::Rgb(216, 229, 245);
  c.on_surface = dark ? Color::Rgb(234, 242, 245) : Color::Rgb(26, 43, 53);
  c.on_surface_variant = dark ? Color::Rgb(157, 177, 192) : Color::Rgb(87, 106, 124);
  c.outline = dark ? Color::Rgb(47, 61, 72) : Color::Rgb(224, 230, 235);
  c.secondary_container = c.surface_container_high;
  c.on_secondary_container = c.on_surface;
  return theme;
}

} // namespace rivulo::ui
