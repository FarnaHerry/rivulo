export module rivulo.art;

import std;
import huxerui;

namespace rivulo::ui {
using namespace huxerui;

export enum class Glyph { all, download, clock, pause, done, failed, settings, sun, moon,
                          system, add, search, sort, folder, window, link, minus, close, play, retry, open, info,
                          forget, up, down, pulse, previous, next, file, video, audio, photo, archive,
                          document, book, installer, torrent, magnet, count };

Path circle(float x, float y, float r) {
  return Path::RoundedRect({x - r, y - r, r * 2, r * 2}, CornerRadii{r});
}

VectorAsset stroke(Path path) {
  return VectorAsset::Create({24, 24}, [&](VectorBuilder& b) {
    b.StrokePath(path, Color::White(), {.width = 1.8F, .cap = StrokeCap::Round, .join = StrokeJoin::Round});
  });
}

Path page() {
  return Path{}.MoveTo({14, 2.5F}).LineTo({20, 8.5F}).LineTo({20, 19.5F})
      .QuadraticTo({20, 21.5F}, {18, 21.5F}).LineTo({6, 21.5F}).QuadraticTo({4, 21.5F}, {4, 19.5F})
      .LineTo({4, 4.5F}).QuadraticTo({4, 2.5F}, {6, 2.5F}).Close()
      .MoveTo({14, 2.5F}).LineTo({14, 8.5F}).LineTo({20, 8.5F});
}

export const VectorAsset& symbol(Glyph glyph) {
  static const std::array assets{
    stroke(Path{}.MoveTo({4, 5}).LineTo({20, 5}).MoveTo({4, 12}).LineTo({20, 12})
                 .MoveTo({4, 19}).LineTo({15, 19})),
    stroke(Path{}.MoveTo({12, 3}).LineTo({12, 15}).MoveTo({7, 10}).LineTo({12, 15}).LineTo({17, 10})
                 .MoveTo({4, 15}).LineTo({4, 20}).LineTo({20, 20}).LineTo({20, 15})),
    stroke(circle(12, 12, 9).MoveTo({12, 7}).LineTo({12, 12}).LineTo({16, 14})),
    stroke(circle(12, 12, 9).MoveTo({10, 9}).LineTo({10, 15}).MoveTo({14, 9}).LineTo({14, 15})),
    stroke(circle(12, 12, 9).MoveTo({8, 12}).LineTo({11, 15}).LineTo({16, 9})),
    stroke(circle(12, 12, 9).MoveTo({12, 7}).LineTo({12, 12}).MoveTo({12, 16}).LineTo({12, 16.3F})),
    stroke(Path{}.MoveTo({3, 7}).LineTo({7, 7}).MoveTo({11, 7}).LineTo({21, 7})
                 .MoveTo({3, 17}).LineTo({13, 17}).MoveTo({17, 17}).LineTo({21, 17})
                 .MoveTo({7, 5}).LineTo({11, 5}).LineTo({11, 9}).LineTo({7, 9}).Close()
                 .MoveTo({13, 15}).LineTo({17, 15}).LineTo({17, 19}).LineTo({13, 19}).Close()),
    stroke(circle(12, 12, 4).MoveTo({12, 2}).LineTo({12, 4}).MoveTo({12, 20}).LineTo({12, 22})
                 .MoveTo({2, 12}).LineTo({4, 12}).MoveTo({20, 12}).LineTo({22, 12})
                 .MoveTo({5, 5}).LineTo({6.5F, 6.5F}).MoveTo({17.5F, 17.5F}).LineTo({19, 19})
                 .MoveTo({5, 19}).LineTo({6.5F, 17.5F}).MoveTo({17.5F, 6.5F}).LineTo({19, 5})),
    stroke(Path{}.MoveTo({21, 14}).CubicTo({13, 17}, {7, 10}, {10, 3})
                 .CubicTo({-3, 7}, {4, 26}, {16, 20}).QuadraticTo({20, 18}, {21, 14}).Close()),
    stroke(Path::RoundedRect({3, 4, 18, 13}, CornerRadii{2}).MoveTo({12, 17}).LineTo({12, 21})
                 .MoveTo({8, 21}).LineTo({16, 21})),
    stroke(Path{}.MoveTo({12, 4}).LineTo({12, 20}).MoveTo({4, 12}).LineTo({20, 12})),
    stroke(circle(10.5F, 10.5F, 7).MoveTo({16, 16}).LineTo({21, 21})),
    stroke(Path{}.MoveTo({3, 8}).LineTo({7, 4}).LineTo({11, 8}).MoveTo({7, 4}).LineTo({7, 20})
                 .MoveTo({13, 16}).LineTo({17, 20}).LineTo({21, 16}).MoveTo({17, 20}).LineTo({17, 4})),
    stroke(Path{}.MoveTo({3, 5}).LineTo({9, 5}).LineTo({12, 8}).LineTo({21, 8}).LineTo({21, 19})
                 .LineTo({3, 19}).Close().MoveTo({3, 11}).LineTo({21, 11})),
    stroke(Path::RoundedRect({3, 4, 18, 16}, CornerRadii{2}).MoveTo({3, 9}).LineTo({21, 9})),
    stroke(Path{}.MoveTo({9, 9}).LineTo({14, 4}).CubicTo({19, -1}, {25, 6}, {20, 11})
                 .LineTo({17, 14}).MoveTo({7, 10}).LineTo({4, 13}).CubicTo({-1, 18}, {6, 25}, {11, 20})
                 .LineTo({15, 16}).MoveTo({9, 15}).LineTo({15, 9})),
    stroke(Path{}.MoveTo({4, 12}).LineTo({20, 12})),
    stroke(Path{}.MoveTo({6, 6}).LineTo({18, 18}).MoveTo({6, 18}).LineTo({18, 6})),
    stroke(circle(12, 12, 9).MoveTo({10, 8}).LineTo({16, 12}).LineTo({10, 16}).Close()),
    stroke(Path{}.MoveTo({3, 5}).LineTo({3, 10}).LineTo({8, 10}).MoveTo({3, 10})
                 .CubicTo({5, 2}, {15, 1}, {19, 7}).CubicTo({24, 15}, {16, 24}, {8, 20})
                 .QuadraticTo({5, 19}, {3.5F, 15})),
    stroke(Path{}.MoveTo({10, 5}).LineTo({4, 5}).LineTo({4, 20}).LineTo({19, 20}).LineTo({19, 14})
                 .MoveTo({13, 4}).LineTo({20, 4}).LineTo({20, 11}).MoveTo({20, 4}).LineTo({10, 14})),
    stroke(circle(12, 12, 9).MoveTo({12, 7}).LineTo({12, 7.3F}).MoveTo({11, 11}).LineTo({12, 11})
                 .LineTo({12, 17}).MoveTo({10, 17}).LineTo({14, 17})),
    stroke(Path{}.MoveTo({3, 5}).LineTo({20, 5}).MoveTo({3, 12}).LineTo({10, 12})
                 .MoveTo({3, 19}).LineTo({9, 19}).MoveTo({14, 13}).LineTo({21, 20})
                 .MoveTo({21, 13}).LineTo({14, 20})),
    stroke(Path{}.MoveTo({12, 20}).LineTo({12, 4}).MoveTo({5, 11}).LineTo({12, 4}).LineTo({19, 11})),
    stroke(Path{}.MoveTo({12, 4}).LineTo({12, 20}).MoveTo({5, 13}).LineTo({12, 20}).LineTo({19, 13})),
    stroke(Path{}.MoveTo({2, 12}).LineTo({6, 12}).LineTo({10, 4}).LineTo({14, 20})
                 .LineTo({18, 12}).LineTo({22, 12})),
    stroke(Path{}.MoveTo({15, 5}).LineTo({8, 12}).LineTo({15, 19})),
    stroke(Path{}.MoveTo({9, 5}).LineTo({16, 12}).LineTo({9, 19})),
    // File types share the toolbar's 24-unit grid, rounded caps and stroke weight.
    stroke(page()),
    stroke(Path::RoundedRect({2, 4.5F, 20, 15}, CornerRadii{3})
                 .MoveTo({10, 8.5F}).LineTo({15.5F, 12}).LineTo({10, 15.5F}).Close()),
    stroke(circle(6, 18, 3).MoveTo({9, 18}).LineTo({9, 6}).LineTo({20, 3}).LineTo({20, 15})
                 .CubicTo({20, 19}, {14, 19}, {14, 15}).CubicTo({14, 11}, {20, 11}, {20, 15})),
    stroke(Path::RoundedRect({3, 3, 18, 18}, CornerRadii{3})
                 .MoveTo({3, 17}).LineTo({8, 12}).LineTo({11, 15}).LineTo({16, 10}).LineTo({21, 15})
                 .MoveTo({10, 8}).CubicTo({10, 10}, {7, 10}, {7, 8}).CubicTo({7, 6}, {10, 6}, {10, 8})),
    stroke(Path::RoundedRect({2, 4, 20, 5}, CornerRadii{1.5F})
                 .MoveTo({4, 9}).LineTo({4, 18}).QuadraticTo({4, 20}, {6, 20}).LineTo({18, 20})
                 .QuadraticTo({20, 20}, {20, 18}).LineTo({20, 9}).MoveTo({10, 13}).LineTo({14, 13})),
    stroke(page().MoveTo({8, 12.5F}).LineTo({16, 12.5F}).MoveTo({8, 16.5F}).LineTo({13, 16.5F})),
    stroke(Path{}.MoveTo({4, 18.5F}).LineTo({4, 6}).QuadraticTo({4, 3}, {7, 3}).LineTo({20, 3})
                 .LineTo({20, 21}).LineTo({6.5F, 21}).CubicTo({3, 21}, {3, 16}, {6.5F, 16}).LineTo({20, 16})
                 .MoveTo({10, 3}).LineTo({10, 11}).LineTo({13, 9}).LineTo({16, 11}).LineTo({16, 3})),
    stroke(Path::RoundedRect({2, 3, 20, 18}, CornerRadii{3}).MoveTo({2, 8}).LineTo({22, 8})
                 .MoveTo({12, 11}).LineTo({12, 17.5F}).MoveTo({9, 14.5F}).LineTo({12, 17.5F}).LineTo({15, 14.5F})),
    stroke(circle(12, 5, 3).MoveTo({8, 18}).CubicTo({8, 22}, {2, 22}, {2, 18})
                 .CubicTo({2, 14}, {8, 14}, {8, 18}).MoveTo({22, 18}).CubicTo({22, 22}, {16, 22}, {16, 18})
                 .CubicTo({16, 14}, {22, 14}, {22, 18}).MoveTo({10.5F, 8}).LineTo({6.5F, 15})
                 .MoveTo({13.5F, 8}).LineTo({17.5F, 15}).MoveTo({8, 18}).LineTo({16, 18})),
    stroke(Path{}.MoveTo({3, 4}).LineTo({8, 4}).LineTo({8, 12}).CubicTo({8, 17.5F}, {16, 17.5F}, {16, 12})
                 .LineTo({16, 4}).LineTo({21, 4}).LineTo({21, 12}).CubicTo({21, 24}, {3, 24}, {3, 12}).Close()
                 .MoveTo({3, 9}).LineTo({8, 9}).MoveTo({16, 9}).LineTo({21, 9})),
  };
  static_assert(assets.size() == static_cast<std::size_t>(Glyph::count));
  return assets.at(static_cast<std::size_t>(glyph));
}

export View mark(Glyph glyph, Color color, float size = 20) {
  return Image(symbol(glyph)).Tint(color).With(Frame{size, size}, Semantics{.hidden = true});
}

// A tray folded from three planes, with a suspended download arrow.
export VectorAsset inboxArt(const ColorScheme& c) {
  return VectorAsset::Create({208, 146}, [&](VectorBuilder& b) {
    auto soft = c.primary;
    soft.alpha = 0.09F;
    b.FillPath(circle(104, 72, 68), soft);
    b.FillPath(Path::RoundedRect({39, 117, 130, 8}, CornerRadii{4}), soft);
    b.FillPath(Path{}.MoveTo({39, 88}).LineTo({61, 52}).LineTo({147, 52}).LineTo({169, 88})
                    .LineTo({157, 108}).LineTo({51, 108}).Close(), c.primary);
    b.FillPath(Path::RoundedRect({72, 27, 64, 72}, CornerRadii{10}), c.surface);
    b.StrokePath(Path{}.MoveTo({104, 44}).LineTo({104, 74}).MoveTo({91, 61}).LineTo({104, 74}).LineTo({117, 61}),
                 c.primary, {.width = 6, .cap = StrokeCap::Round, .join = StrokeJoin::Round});
    b.FillPath(Path{}.MoveTo({39, 88}).LineTo({81, 88}).LineTo({90, 99}).LineTo({118, 99})
                    .LineTo({127, 88}).LineTo({169, 88}).LineTo({169, 108}).QuadraticTo({169, 120}, {157, 120})
                    .LineTo({51, 120}).QuadraticTo({39, 120}, {39, 108}).Close(), Color::Rgb(42, 181, 233));
    b.FillPath(circle(40, 44, 4), c.primary);
    b.FillPath(circle(184, 89, 3), Color::Rgb(42, 181, 233));
    b.StrokePath(Path{}.MoveTo({164, 26}).LineTo({164, 42}).MoveTo({156, 34}).LineTo({172, 34}),
                 Color::Rgb(237, 166, 70), {.width = 3, .cap = StrokeCap::Round});
  });
}
}
