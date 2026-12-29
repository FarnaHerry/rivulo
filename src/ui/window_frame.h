#pragma once

namespace huxerui { class WindowHandle; }

namespace rivulo::ui {
// Clip the native window, including its title bar and presentation layers.
void updateWindowFrame(const huxerui::WindowHandle& window, bool rounded);
}
