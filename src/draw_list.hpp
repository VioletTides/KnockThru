#pragma once

#include "canvas.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace knockthru {

// Records one frame's drawing as commands, then paints only the parts of a canvas whose commands changed
// since the last paint. The panel is cut into 64 px tiles. Each tile hashes the commands that touch it, in
// order, and a tile whose hash is unchanged keeps its pixels.
class DrawList {
public:
    // Starts a new frame. Returns nothing drawn until paint().
    void reset();

    void rounded_rect(Rect rect, float radius, Color color);
    void circle(float cx, float cy, float radius, Color color) { arc(cx, cy, 0, radius, 0, 7, color); }
    // Fills closed rings with the even-odd rule, so a ring inside another cuts a hole.
    void polygon(const std::vector<std::vector<Point>>& rings, Color color);
    // A straight line `width` pixels thick with flat ends.
    void line(Point from, Point to, float width, Color color);
    // A ring between two radii, limited to angles from `from` to `to` (radians, 0 points right,
    // counterclockwise on screen).
    void arc(float cx, float cy, float inner, float outer, float from, float to, Color color);
    // Draws one line of text. `y` is the vertical centre of the line.
    void text(Font& font, std::string_view utf8, float x, float y, float size, Color color,
        Align align = Align::Left);
    // Blends `image` with its top left corner at (x, y). The image must stay unchanged until paint().
    void draw(const Canvas& image, int x, int y, float alpha = 1);

    static float measure(Font& font, std::string_view utf8, float size) {
        return Canvas::measure(font, utf8, size);
    }
    static std::string fit(Font& font, const std::string& utf8, float size, float width) {
        return Canvas::fit(font, utf8, size, width);
    }
    static std::vector<std::string> wrap(
        Font& font, const std::string& utf8, float size, float width, int max_lines) {
        return Canvas::wrap(font, utf8, size, width, max_lines);
    }

    // Brings `target` up to this frame, starting each changed tile from `background`, a canvas of the same
    // size. `target` must hold the last paint, or be new. Returns the rows it repainted as [top, bottom),
    // with top == bottom when nothing changed.
    std::pair<int, int> paint(Canvas& target, const Canvas& background);
    // A hash of every command since reset(), the same for the same drawing.
    std::uint64_t hash() const { return hash_; }

private:
    static constexpr int kTile = 64;
    enum class Kind : std::uint8_t { RoundedRect, Arc, Polygon, Text, Image };
    struct Command {
        Kind kind;
        Color color;
        float p[6]; // RoundedRect: x y w h radius. Arc: cx cy inner outer from to. Image: alpha.
        std::uint32_t first, count; // Polygon: rings in ring_sizes_. Text: glyphs in glyphs_.
        std::uint32_t point; // Polygon: the first point in points_
        const Canvas* image;
        int x0, y0, x1, y1; // the pixels it can touch
        std::uint64_t hash;
    };

    std::vector<Command> commands_;
    std::vector<Point> points_;
    std::vector<std::uint32_t> ring_sizes_;
    std::vector<Canvas::Placed> glyphs_;
    std::vector<std::uint64_t> tiles_, painted_; // this frame's tile hashes, and those on the target
    std::uint64_t hash_ = 0;

    void add(Command command);
    void replay(const Command& command, Canvas& target) const;
};

} // namespace knockthru
