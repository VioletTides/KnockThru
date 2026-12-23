#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace knockthru {

struct Color {
    std::uint8_t r, g, b, a = 255;
};
inline bool operator==(Color x, Color y) { return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a; }
inline bool operator!=(Color x, Color y) { return !(x == y); }

struct Point {
    float x, y;
};

struct Rect {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

enum class Align { Left, Center, Right };

// Text rendering from one TrueType font file, through stb_truetype.
class Font {
public:
    explicit Font(const std::filesystem::path& path);
    ~Font();
    Font(const Font&) = delete;

    struct Glyph {
        int width = 0, height = 0, x_offset = 0, y_offset = 0;
        float advance = 0;
        std::vector<std::uint8_t> coverage;
    };
    // The reference stays valid as long as the font.
    const Glyph& glyph(char32_t codepoint, float size);
    float kerning(char32_t left, char32_t right, float size);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::unordered_map<std::uint64_t, Glyph> glyphs_; // by codepoint and size, as glyph() rounds it
    std::unordered_map<std::uint64_t, int> kerning_; // by codepoint pair, in font units
};

// An RGBA image with anti-aliased shapes and text. Row 0 is the top.
class Canvas {
public:
    Canvas(int width, int height);
    // Takes RGBA pixels, row by row from the top. There must be width * height * 4 of them.
    Canvas(int width, int height, std::vector<std::uint8_t> pixels);

    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }

    // Limits drawing to x0 <= x < x1 and y0 <= y < y1. A pixel inside comes out the same as without the
    // limit, so a canvas can be redrawn in parts. clip() with no arguments lifts the limit.
    void clip(int x0, int y0, int x1, int y1);
    void clip() { clip(0, 0, width_, height_); }
    // Copies the clipped part of `source`, a canvas of the same size.
    void copy_clip(const Canvas& source);

    void clear(Color color);
    void rounded_rect(Rect rect, float radius, Color color);
    // Fills closed rings with the even-odd rule, so a ring inside another cuts a hole.
    void polygon(const std::vector<std::vector<Point>>& rings, Color color);
    // The same, with the rings one after another in `points`, `ring_sizes[i]` points each.
    void polygon(const Point* points, const std::uint32_t* ring_sizes, std::size_t rings, Color color);
    // Clears what the rings cover to transparent, with the same edges as polygon.
    void erase(const std::vector<std::vector<Point>>& rings);
    // A ring between two radii, limited to angles from `from` to `to` (radians,
    // 0 points right, counterclockwise on screen).
    void arc(float cx, float cy, float inner, float outer, float from, float to, Color color);

    // A glyph with its top left pixel at (left, top), as text() places it.
    struct Placed {
        const Font::Glyph* glyph;
        int left, top;
    };
    // Appends the glyphs of one line of text to `out`. `y` is the vertical centre of the line.
    static void place(Font& font, std::string_view utf8, float x, float y, float size, Align align,
        std::vector<Placed>& out);
    void glyph(const Placed& placed, Color color);
    static float measure(Font& font, std::string_view utf8, float size);
    // Shrinks `utf8` with a trailing "..." until it fits in `width`.
    static std::string fit(Font& font, const std::string& utf8, float size, float width);

    // Splits `utf8` at spaces into lines no wider than `width`, except that a wider
    // word stays whole. The last of `max_lines` lines is shortened with "..." if the
    // text does not fit.
    static std::vector<std::string> wrap(
        Font& font, const std::string& utf8, float size, float width, int max_lines);

    // Blends another canvas onto this one with its top left corner at (x, y),
    // with its opacity scaled by `alpha`.
    void draw(const Canvas& image, int x, int y, float alpha = 1);

    // Sets this canvas to `under` with `image` drawn over it `dy` rows lower, as copying `under` and then
    // calling draw(image, 0, dy, alpha) would. All three canvases are the same size.
    void compose(const Canvas& under, const Canvas& image, int dy, float alpha);

    // A 64-bit hash of the pixels, to tell whether a frame changed without keeping a copy.
    std::uint64_t hash() const;

    bool write_png(const std::filesystem::path& path) const;

private:
    int width_, height_;
    int clip_x0_ = 0, clip_y0_ = 0, clip_x1_, clip_y1_;
    std::vector<std::uint8_t> pixels_;

    void blend(int x, int y, Color color, float coverage);
    // Blends `color` at full coverage over pixels `from` to `to` (exclusive) of row `y`.
    void fill_span(int y, int from, int to, Color color);
    // Calls plot(x, y, coverage) for each pixel the rings touch inside the clip, with the even-odd rule.
    template <typename Plot>
    void cover(const Point* points, const std::uint32_t* ring_sizes, std::size_t rings, Plot plot);
};

} // namespace knockthru
