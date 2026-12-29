#include "window_frame.h"

#ifdef _WIN32
#include <huxerui/windows/platform_registry.h>
#pragma comment(lib, "gdi32.lib")
#elif defined(__APPLE__)
#include <huxerui/macos/platform_registry.h>
#include <objc/message.h>
#include <objc/runtime.h>
#elif defined(__linux__)
#include <huxerui/linux/platform_registry.h>
#include <cmath>
#include <dlfcn.h>
#include <glib-object.h>
#include <string>
#include <string_view>
#include <vector>

// GTK is already linked by HuxerUI. Only GLib headers are public to the app.
extern "C" {
struct _GtkCssProvider;
struct _GdkDisplay;
struct _GdkSurface;
_GtkCssProvider* gtk_css_provider_new();
void gtk_css_provider_load_from_string(_GtkCssProvider*, const char*);
void gtk_style_context_add_provider_for_display(_GdkDisplay*, void*, unsigned);
_GdkDisplay* gtk_widget_get_display(GtkWidget*);
int gdk_display_is_composited(_GdkDisplay*);
_GdkSurface* gtk_native_get_surface(GtkWindow*);
int gdk_surface_get_width(_GdkSurface*);
int gdk_surface_get_height(_GdkSurface*);
int gdk_surface_get_scale_factor(_GdkSurface*);
void gtk_widget_set_overflow(GtkWidget*, int);
void gtk_widget_add_css_class(GtkWidget*, const char*);
void gtk_widget_remove_css_class(GtkWidget*, const char*);
}
#endif

namespace rivulo::ui {
namespace {
constexpr int windowRadius = 14;

#ifdef __linux__
// X11 without a compositor displays transparent pixels as black. Shape the
// actual X window there, using the optional X11 backend already loaded by GTK.
void shapeUncompositedWindow(GtkWindow* window, _GdkDisplay* display, bool rounded) {
  if (gdk_display_is_composited(display) || std::string_view(G_OBJECT_TYPE_NAME(display)) != "GdkX11Display")
    return;
  auto* surface = gtk_native_get_surface(window);
  if (!surface) return;
  struct Rectangle { short x, y; unsigned short width, height; };
  using Combine = void(*)(void*, unsigned long, int, int, int, Rectangle*, int, int, int);
  using Reset = void(*)(void*, unsigned long, int, int, int, unsigned long, int);
  static auto getDisplay = reinterpret_cast<void*(*)(_GdkDisplay*)>(dlsym(RTLD_DEFAULT, "gdk_x11_display_get_xdisplay"));
  static auto getId = reinterpret_cast<unsigned long(*)(_GdkSurface*)>(dlsym(RTLD_DEFAULT, "gdk_x11_surface_get_xid"));
  static auto combine = reinterpret_cast<Combine>(dlsym(RTLD_DEFAULT, "XShapeCombineRectangles"));
  static auto reset = reinterpret_cast<Reset>(dlsym(RTLD_DEFAULT, "XShapeCombineMask"));
  if (!getDisplay || !getId || !combine || !reset) return;
  constexpr int bounding = 0, replace = 0, unsorted = 0;
  if (!rounded) {
    reset(getDisplay(display), getId(surface), bounding, 0, 0, 0, replace);
    return;
  }
  const int scale = gdk_surface_get_scale_factor(surface);
  const int width = gdk_surface_get_width(surface) * scale;
  const int height = gdk_surface_get_height(surface) * scale;
  const int radius = windowRadius * scale;
  if (width <= 2 * radius || height <= 2 * radius) return;
  std::vector<Rectangle> strips;
  strips.reserve(2 * radius + 1);
  strips.push_back({0, short(radius), static_cast<unsigned short>(width),
                    static_cast<unsigned short>(height - 2 * radius)});
  for (int y = 0; y < radius; ++y) {
    const double dy = radius - y - 0.5;
    const auto x = short(std::lround(radius - std::sqrt(radius * radius - dy * dy)));
    const auto span = static_cast<unsigned short>(width - 2 * x);
    strips.push_back({x, short(y), span, 1});
    strips.push_back({x, short(height - y - 1), span, 1});
  }
  combine(getDisplay(display), getId(surface), bounding, 0, 0, strips.data(),
          static_cast<int>(strips.size()), replace, unsorted);
}
#endif
}

void updateWindowFrame(const huxerui::WindowHandle& window, bool rounded) {
#ifdef _WIN32
  HWND hwnd = huxerui::windows::GetPlatformWindow(window);
  if (!hwnd || IsIconic(hwnd)) return;
  if (!rounded || IsZoomed(hwnd)) {
    SetWindowRgn(hwnd, nullptr, TRUE);
    return;
  }
  RECT bounds{};
  if (!GetWindowRect(hwnd, &bounds)) return;
  const int diameter = MulDiv(2 * windowRadius, GetDpiForWindow(hwnd), 96);
  HRGN shape = CreateRoundRectRgn(0, 0, bounds.right - bounds.left + 1,
                                 bounds.bottom - bounds.top + 1, diameter, diameter);
  // On success Windows takes ownership of the region.
  if (shape && !SetWindowRgn(hwnd, shape, TRUE)) DeleteObject(shape);
#elif defined(__APPLE__)
  auto native = reinterpret_cast<id>(huxerui::macos::GetPlatformWindow(window));
  if (!native) return;
  auto get = reinterpret_cast<id(*)(id, SEL)>(objc_msgSend);
  auto flag = reinterpret_cast<void(*)(id, SEL, BOOL)>(objc_msgSend);
  auto view = get(native, sel_registerName("contentView"));
  flag(view, sel_registerName("setWantsLayer:"), YES);
  auto layer = get(view, sel_registerName("layer"));
  reinterpret_cast<void(*)(id, SEL, double)>(objc_msgSend)(
      layer, sel_registerName("setCornerRadius:"), rounded ? windowRadius : 0.0);
  flag(layer, sel_registerName("setMasksToBounds:"), rounded);
#elif defined(__linux__)
  auto* native = huxerui::linux::GetPlatformWindow(window);
  if (!native) return;
  auto* widget = reinterpret_cast<GtkWidget*>(native);
  auto* display = gtk_widget_get_display(widget);
  if (!g_object_get_data(G_OBJECT(display), "rivulo-window-style")) {
    auto* provider = gtk_css_provider_new();
    // Breeze paints a window shadow into the transparent pixels outside the rounded clip.
    auto css = "window.rivulo-rounded { background: transparent; box-shadow: none; border-radius: " +
               std::to_string(windowRadius) + "px; }";
    gtk_css_provider_load_from_string(provider, css.c_str());
    constexpr unsigned applicationPriority = 600;
    gtk_style_context_add_provider_for_display(display, provider, applicationPriority);
    g_object_set_data(G_OBJECT(display), "rivulo-window-style", GINT_TO_POINTER(1));
    g_object_unref(provider);
  }
  constexpr int overflowHidden = 1;
  gtk_widget_set_overflow(widget, overflowHidden);
  if (rounded) gtk_widget_add_css_class(widget, "rivulo-rounded");
  else gtk_widget_remove_css_class(widget, "rivulo-rounded");
  shapeUncompositedWindow(native, display, rounded);
#endif
}
}
