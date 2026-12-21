#include "draw_list.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace knockthru {
namespace {

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) {
    // splitmix64's finalizer over the running hash, so the order of values matters.
    std::uint64_t h = hash + value + 0x9e3779b97f4a7c15ull;
    h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ull;
    h = (h ^ (h >> 27)) * 0x94d049bb133111ebull;
    return h ^ (h >> 31);
}

std::uint64_t bits(float value) {
    std::uint32_t out;
    std::memcpy(&out, &value, sizeof out);
    return out;
}

std::uint64_t bits(Color color) {
    return static_cast<std::uint64_t>(color.r) << 24 | color.g << 16 | color.b << 8 | color.a;
}

} // namespace

void DrawList::reset() {
    commands_.clear();
    points_.clear();
    ring_sizes_.clear();
    glyphs_.clear();
    hash_ = 0;
}

void DrawList::add(Command command) {
    command.hash = mix(mix(command.hash, static_cast<std::uint64_t>(command.kind)), bits(command.color));
    for (const float p : command.p) command.hash = mix(command.hash, bits(p));
    hash_ = mix(hash_, command.hash);
    commands_.push_back(command);
}

void DrawList::rounded_rect(Rect rect, float radius, Color color) {
    add({Kind::RoundedRect, color, {rect.x, rect.y, rect.w, rect.h, radius}, 0, 0, 0, nullptr,
        static_cast<int>(std::floor(rect.x)), static_cast<int>(std::floor(rect.y)),
        static_cast<int>(std::ceil(rect.x + rect.w)), static_cast<int>(std::ceil(rect.y + rect.h)), 0});
}

void DrawList::arc(float cx, float cy, float inner, float outer, float from, float to, Color color) {
    add({Kind::Arc, color, {cx, cy, inner, outer, from, to}, 0, 0, 0, nullptr,
        static_cast<int>(std::floor(cx - outer - 1)), static_cast<int>(std::floor(cy - outer - 1)),
        static_cast<int>(std::ceil(cx + outer + 1)), static_cast<int>(std::ceil(cy + outer + 1)), 0});
}

void DrawList::polygon(const std::vector<std::vector<Point>>& rings, Color color) {
    Command command{Kind::Polygon, color, {}, static_cast<std::uint32_t>(ring_sizes_.size()),
        static_cast<std::uint32_t>(rings.size()), static_cast<std::uint32_t>(points_.size()), nullptr, 0, 0,
        0, 0, 0};
    float top = 1e9f, bottom = -1e9f, left = 1e9f, right = -1e9f;
    for (const auto& ring : rings) {
        ring_sizes_.push_back(static_cast<std::uint32_t>(ring.size()));
        command.hash = mix(command.hash, ring.size());
        for (const auto& p : ring) {
            points_.push_back(p);
            command.hash = mix(command.hash, bits(p.x) << 32 | bits(p.y));
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
            left = std::min(left, p.x);
            right = std::max(right, p.x);
        }
    }
    if (left > right) return;
    // The rows and columns Canvas::cover visits.
    command.x0 = static_cast<int>(left);
    command.y0 = static_cast<int>(top);
    command.x1 = static_cast<int>(std::ceil(right)) + 1;
    command.y1 = static_cast<int>(std::ceil(bottom));
    add(command);
}

void DrawList::line(Point from, Point to, float width, Color color) {
    const float dx = to.x - from.x, dy = to.y - from.y, length = std::sqrt(dx * dx + dy * dy);
    if (length <= 0) return;
    // Half the width along the normal, on each side.
    const float nx = -dy / length * width / 2, ny = dx / length * width / 2;
    polygon({{{from.x + nx, from.y + ny}, {to.x + nx, to.y + ny}, {to.x - nx, to.y - ny},
                {from.x - nx, from.y - ny}}},
        color);
}

void DrawList::text(
    Font& font, std::string_view utf8, float x, float y, float size, Color color, Align align) {
    const auto first = glyphs_.size();
    Canvas::place(font, utf8, x, y, size, align, glyphs_);
    if (glyphs_.size() == first) return;
    Command command{Kind::Text, color, {}, static_cast<std::uint32_t>(first),
        static_cast<std::uint32_t>(glyphs_.size() - first), 0, nullptr, 1 << 30, 1 << 30, -(1 << 30),
        -(1 << 30), 0};
    for (auto g = glyphs_.begin() + first; g != glyphs_.end(); ++g) {
        command.hash = mix(mix(command.hash, reinterpret_cast<std::uintptr_t>(g->glyph)),
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(g->left)) << 32
                | static_cast<std::uint32_t>(g->top));
        command.x0 = std::min(command.x0, g->left);
        command.y0 = std::min(command.y0, g->top);
        command.x1 = std::max(command.x1, g->left + g->glyph->width);
        command.y1 = std::max(command.y1, g->top + g->glyph->height);
    }
    add(command);
}

void DrawList::draw(const Canvas& image, int x, int y, float alpha) {
    add({Kind::Image, {}, {alpha}, 0, 0, 0, &image, x, y, x + image.width(), y + image.height(),
        mix(image.hash(),
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32
                | static_cast<std::uint32_t>(y))});
}

void DrawList::replay(const Command& c, Canvas& target) const {
    switch (c.kind) {
    case Kind::RoundedRect: target.rounded_rect({c.p[0], c.p[1], c.p[2], c.p[3]}, c.p[4], c.color); break;
    case Kind::Arc: target.arc(c.p[0], c.p[1], c.p[2], c.p[3], c.p[4], c.p[5], c.color); break;
    case Kind::Polygon: target.polygon(&points_[c.point], &ring_sizes_[c.first], c.count, c.color); break;
    case Kind::Text:
        for (std::uint32_t i = c.first; i < c.first + c.count; ++i) target.glyph(glyphs_[i], c.color);
        break;
    case Kind::Image: target.draw(*c.image, c.x0, c.y0, c.p[0]); break;
    }
}

std::pair<int, int> DrawList::paint(Canvas& target, const Canvas& background) {
    const int columns = (target.width() + kTile - 1) / kTile, rows = (target.height() + kTile - 1) / kTile;
    tiles_.assign(static_cast<std::size_t>(columns) * rows, 0);
    for (const auto& c : commands_) {
        const int tx0 = std::max(c.x0, 0) / kTile, tx1 = std::min((c.x1 - 1) / kTile, columns - 1);
        const int ty0 = std::max(c.y0, 0) / kTile, ty1 = std::min((c.y1 - 1) / kTile, rows - 1);
        for (int ty = ty0; ty <= ty1; ++ty)
            for (int tx = tx0; tx <= tx1; ++tx) {
                auto& tile = tiles_[ty * columns + tx];
                tile = mix(tile, c.hash);
            }
    }
    if (painted_.size() != tiles_.size()) painted_.assign(tiles_.size(), ~0ull);
    // Each run of changed tiles in a row is cleared and redrawn as one clipped rectangle.
    int top = target.height(), bottom = 0;
    for (int ty = 0; ty < rows; ++ty) {
        for (int tx = 0; tx < columns;) {
            if (tiles_[ty * columns + tx] == painted_[ty * columns + tx]) {
                ++tx;
                continue;
            }
            const int start = tx;
            while (tx < columns && tiles_[ty * columns + tx] != painted_[ty * columns + tx]) ++tx;
            const int x0 = start * kTile, x1 = tx * kTile, y0 = ty * kTile, y1 = y0 + kTile;
            top = std::min(top, y0);
            bottom = std::max(bottom, std::min(y1, target.height()));
            target.clip(x0, y0, x1, y1);
            target.copy_clip(background);
            for (const auto& c : commands_)
                if (c.x1 > x0 && c.x0 < x1 && c.y1 > y0 && c.y0 < y1) replay(c, target);
        }
    }
    target.clip();
    painted_ = tiles_;
    return {std::min(top, bottom), bottom};
}

} // namespace knockthru
