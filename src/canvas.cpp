#include "canvas.hpp"

#include "animation.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace knockthru {
namespace {

// Calls f(codepoint) for each character of UTF-8 `text`.
template <typename F> void each_codepoint(std::string_view text, F f) {
    for (std::size_t i = 0; i < text.size();) {
        const auto byte = static_cast<unsigned char>(text[i]);
        const int length = byte < 0x80 ? 1 : byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : 4;
        char32_t code = length == 1 ? byte : byte & (0x7F >> length);
        for (int k = 1; k < length && i + k < text.size(); ++k) code = (code << 6) | (text[i + k] & 0x3F);
        f(code);
        i += length;
    }
}

} // namespace

struct Font::Impl {
    std::vector<unsigned char> data;
    stbtt_fontinfo info{};
};

Font::Font(const std::filesystem::path& path) : impl_(std::make_unique<Impl>()) {
    std::ifstream stream(path, std::ios::binary);
    impl_->data.assign(std::istreambuf_iterator<char>(stream), {});
    if (impl_->data.empty() || !stbtt_InitFont(&impl_->info, impl_->data.data(), 0))
        throw std::runtime_error("Cannot load font " + path.string());
}

Font::~Font() = default;

const Font::Glyph& Font::glyph(char32_t codepoint, float size) {
    const auto key = static_cast<std::uint64_t>(codepoint) << 32 | static_cast<std::uint32_t>(size * 4);
    if (const auto found = glyphs_.find(key); found != glyphs_.end()) return found->second;
    Glyph glyph;
    const float scale = stbtt_ScaleForPixelHeight(&impl_->info, size);
    int advance = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(&impl_->info, static_cast<int>(codepoint), &advance, &bearing);
    glyph.advance = advance * scale;
    unsigned char* bitmap = stbtt_GetCodepointBitmap(&impl_->info, 0, scale, static_cast<int>(codepoint),
        &glyph.width, &glyph.height, &glyph.x_offset, &glyph.y_offset);
    if (bitmap) {
        glyph.coverage.assign(bitmap, bitmap + glyph.width * glyph.height);
        stbtt_FreeBitmap(bitmap, nullptr);
    }
    return glyphs_.emplace(key, std::move(glyph)).first->second;
}

float Font::kerning(char32_t left, char32_t right, float size) {
    // stb_truetype searches the font's kerning tables on every call, so each pair is looked up once.
    const auto key = static_cast<std::uint64_t>(left) << 32 | right;
    auto found = kerning_.find(key);
    if (found == kerning_.end())
        found = kerning_
                    .emplace(key,
                        stbtt_GetCodepointKernAdvance(
                            &impl_->info, static_cast<int>(left), static_cast<int>(right)))
                    .first;
    return found->second * stbtt_ScaleForPixelHeight(&impl_->info, size);
}

Canvas::Canvas(int width, int height)
    : width_(width), height_(height), clip_x1_(width), clip_y1_(height),
      pixels_(static_cast<std::size_t>(width) * height * 4, 0) {}

Canvas::Canvas(int width, int height, std::vector<std::uint8_t> pixels)
    : width_(width), height_(height), clip_x1_(width), clip_y1_(height), pixels_(std::move(pixels)) {}

void Canvas::clip(int x0, int y0, int x1, int y1) {
    clip_x0_ = std::clamp(x0, 0, width_);
    clip_y0_ = std::clamp(y0, 0, height_);
    clip_x1_ = std::clamp(x1, clip_x0_, width_);
    clip_y1_ = std::clamp(y1, clip_y0_, height_);
}

void Canvas::copy_clip(const Canvas& source) {
    const std::size_t row = static_cast<std::size_t>(width_) * 4, bytes = (clip_x1_ - clip_x0_) * 4;
    for (int y = clip_y0_; y < clip_y1_; ++y) {
        const std::size_t at = y * row + clip_x0_ * 4;
        std::memcpy(&pixels_[at], &source.pixels_[at], bytes);
    }
}

void Canvas::clear(Color color) {
    for (std::size_t i = 0; i < pixels_.size(); i += 4) {
        pixels_[i] = color.r;
        pixels_[i + 1] = color.g;
        pixels_[i + 2] = color.b;
        pixels_[i + 3] = color.a;
    }
}

namespace {

// std::lround for 0 <= v < 2^29 without the library call. The double sum is exact, so it rounds the same way.
int round_positive(float v) { return static_cast<int>(static_cast<double>(v) + 0.5); }

} // namespace

void Canvas::blend(int x, int y, Color color, float coverage) {
    if (x < clip_x0_ || y < clip_y0_ || x >= clip_x1_ || y >= clip_y1_ || coverage <= 0) return;
    auto* p = &pixels_[(static_cast<std::size_t>(y) * width_ + x) * 4];
    // A fully covered pixel of an opaque color, or one over transparency, is the color itself.
    if (coverage >= 1 && (color.a == 255 || p[3] == 0)) {
        p[0] = color.r;
        p[1] = color.g;
        p[2] = color.b;
        p[3] = color.a;
        return;
    }
    const float a = coverage * color.a / 255.0f;
    const float out_a = a + p[3] / 255.0f * (1 - a);
    if (out_a <= 0) return;
    const auto mix = [&](std::uint8_t src, std::uint8_t dst) {
        return static_cast<std::uint8_t>(round_positive((src * a + dst * (p[3] / 255.0f) * (1 - a)) / out_a));
    };
    p[0] = mix(color.r, p[0]);
    p[1] = mix(color.g, p[1]);
    p[2] = mix(color.b, p[2]);
    p[3] = static_cast<std::uint8_t>(round_positive(out_a * 255));
}

void Canvas::rounded_rect(Rect rect, float radius, Color color) {
    radius = std::min({radius, rect.w / 2, rect.h / 2});
    const int x0 = std::max(static_cast<int>(std::floor(rect.x)), clip_x0_),
              x1 = std::min(static_cast<int>(std::ceil(rect.x + rect.w)), clip_x1_);
    const int y0 = std::max(static_cast<int>(std::floor(rect.y)), clip_y0_),
              y1 = std::min(static_cast<int>(std::ceil(rect.y + rect.h)), clip_y1_);
    const auto coverage = [&](int x, int y) {
        const float px = x + 0.5f, py = y + 0.5f;
        // Signed distance to the rounded rectangle, negative inside.
        const float dx = std::max(std::abs(px - (rect.x + rect.w / 2)) - (rect.w / 2 - radius), 0.0f);
        const float dy = std::max(std::abs(py - (rect.y + rect.h / 2)) - (rect.h / 2 - radius), 0.0f);
        const float distance = std::sqrt(dx * dx + dy * dy) - radius;
        const float edge_x = std::min(px - rect.x, rect.x + rect.w - px) + 0.5f;
        const float edge_y = std::min(py - rect.y, rect.y + rect.h - py) + 0.5f;
        // With radius 0 the distance is 0 inside, which would cover every pixel only half way.
        const float corner = radius > 0 ? anim::clamp(0.5f - distance) : 1.0f;
        return corner * anim::clamp(edge_x) * anim::clamp(edge_y);
    };
    // The shape is convex, so each row's fully covered pixels form one run. Only
    // the pixels before and after it need the distance math. A clip edge inside the
    // run starts or ends it early, which leaves every pixel's value the same.
    for (int y = y0; y < y1; ++y) {
        int left = x0, right = x1 - 1;
        for (; left <= right; ++left) {
            const float c = coverage(left, y);
            if (c >= 1) break;
            blend(left, y, color, c);
        }
        for (; right > left; --right) {
            const float c = coverage(right, y);
            if (c >= 1) break;
            blend(right, y, color, c);
        }
        fill_span(y, left, right + 1, color);
    }
}

void Canvas::fill_span(int y, int from, int to, Color color) {
    if (y < clip_y0_ || y >= clip_y1_) return;
    from = std::max(from, clip_x0_);
    to = std::min(to, clip_x1_);
    if (color.a != 255) {
        for (int x = from; x < to; ++x) blend(x, y, color, 1);
        return;
    }
    // An opaque color replaces what is under it.
    auto* p = &pixels_[(static_cast<std::size_t>(y) * width_ + from) * 4];
    for (int x = from; x < to; ++x, p += 4) {
        p[0] = color.r;
        p[1] = color.g;
        p[2] = color.b;
        p[3] = 255;
    }
}

namespace {

// Rings as one run of points and a size per ring, the form Canvas::cover reads.
struct FlatRings {
    std::vector<Point> points;
    std::vector<std::uint32_t> sizes;
    explicit FlatRings(const std::vector<std::vector<Point>>& rings) {
        for (const auto& ring : rings) {
            points.insert(points.end(), ring.begin(), ring.end());
            sizes.push_back(static_cast<std::uint32_t>(ring.size()));
        }
    }
};

} // namespace

void Canvas::polygon(const std::vector<std::vector<Point>>& rings, Color color) {
    const FlatRings flat(rings);
    polygon(flat.points.data(), flat.sizes.data(), flat.sizes.size(), color);
}

void Canvas::polygon(const Point* points, const std::uint32_t* ring_sizes, std::size_t rings, Color color) {
    // cover() only plots inside the clip, and an opaque colour covering the whole pixel replaces it.
    std::uint32_t solid;
    std::memcpy(&solid, &color, 4);
    cover(points, ring_sizes, rings, [&](int x, int y, float coverage) {
        if (coverage >= 1 && color.a == 255)
            std::memcpy(&pixels_[(static_cast<std::size_t>(y) * width_ + x) * 4], &solid, 4);
        else
            blend(x, y, color, coverage);
    });
}

void Canvas::erase(const std::vector<std::vector<Point>>& rings) {
    const FlatRings flat(rings);
    cover(flat.points.data(), flat.sizes.data(), flat.sizes.size(), [&](int x, int y, float coverage) {
        auto& alpha = pixels_[(static_cast<std::size_t>(y) * width_ + x) * 4 + 3];
        alpha = static_cast<std::uint8_t>(round_positive(alpha * (1 - coverage)));
    });
}

template <typename Plot>
void Canvas::cover(const Point* points, const std::uint32_t* ring_sizes, std::size_t rings, Plot plot) {
    float top = static_cast<float>(height_), bottom = 0, left = static_cast<float>(width_), right = 0;
    std::size_t total = 0;
    for (std::size_t r = 0; r < rings; ++r) total += ring_sizes[r];
    for (std::size_t i = 0; i < total; ++i) {
        top = std::min(top, points[i].y);
        bottom = std::max(bottom, points[i].y);
        left = std::min(left, points[i].x);
        right = std::max(right, points[i].x);
    }
    const int first_x = std::max(0, static_cast<int>(left)),
              last_x = std::min(width_, static_cast<int>(std::ceil(right)) + 1);
    const int x0 = std::max(first_x, clip_x0_), x1 = std::min(last_x, clip_x1_);
    const int y0 = std::max(clip_y0_, static_cast<int>(top)),
              y1 = std::min(clip_y1_, static_cast<int>(std::ceil(bottom)));
    if (x0 >= x1 || y0 >= y1) return;
    // Four sample lines per pixel row. Each span adds its exact horizontal coverage.
    constexpr int kSamples = 4;
    const auto sample_y = [](int y, int sample) { return y + (sample + 0.5f) / kSamples; };
    // An edge crosses sample line sy when lo <= sy < hi. Only edges that reach a sample line inside the clip
    // are kept, sorted by their top, so each line visits only the edges it crosses.
    struct Edge {
        Point a, b;
        float lo, hi;
    };
    thread_local std::vector<Edge> edges, active;
    thread_local std::vector<float> coverage, crossings;
    edges.clear();
    active.clear();
    const float first_sy = sample_y(y0, 0), last_sy = sample_y(y1 - 1, kSamples - 1);
    const Point* ring = points;
    for (std::size_t r = 0; r < rings; ring += ring_sizes[r++]) {
        for (std::size_t i = 0; i < ring_sizes[r]; ++i) {
            const Point a = ring[i], b = ring[(i + 1) % ring_sizes[r]];
            const float lo = std::min(a.y, b.y), hi = std::max(a.y, b.y);
            if (hi > first_sy && lo <= last_sy) edges.push_back({a, b, lo, hi});
        }
    }
    std::sort(edges.begin(), edges.end(), [](const Edge& p, const Edge& q) { return p.lo < q.lo; });
    coverage.resize(width_ + 1);
    std::size_t next = 0;
    for (int y = y0; y < y1; ++y) {
        std::fill(coverage.begin() + x0, coverage.begin() + x1, 0.0f);
        for (int sample = 0; sample < kSamples; ++sample) {
            const float sy = sample_y(y, sample);
            while (next < edges.size() && edges[next].lo <= sy) active.push_back(edges[next++]);
            // Drops the edges that ended above this line and collects where the rest cross it, in order.
            // A line crosses only a few edges, so insertion sort beats std::sort here.
            crossings.clear();
            std::size_t kept = 0;
            for (const auto& edge : active) {
                if (edge.hi <= sy) continue;
                active[kept++] = edge;
                const Point a = edge.a, b = edge.b;
                const float x = a.x + (sy - a.y) * (b.x - a.x) / (b.y - a.y);
                std::size_t at = crossings.size();
                crossings.push_back(x);
                for (; at > 0 && crossings[at - 1] > x; --at) crossings[at] = crossings[at - 1];
                crossings[at] = x;
            }
            active.resize(kept);
            // Only pixels inside the clip are plotted, so only they collect coverage.
            for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
                const float c0 = std::clamp(crossings[i], 0.0f, static_cast<float>(width_));
                const float c1 = std::clamp(crossings[i + 1], 0.0f, static_cast<float>(width_));
                const int i0 = static_cast<int>(c0), i1 = static_cast<int>(c1);
                if (i1 < x0 || i0 >= x1) continue;
                if (i0 == i1) {
                    coverage[i0] += (c1 - c0) / kSamples;
                    continue;
                }
                if (i0 >= x0) coverage[i0] += (i0 + 1 - c0) / kSamples;
                for (int x = std::max(i0 + 1, x0); x < std::min(i1, x1); ++x) coverage[x] += 1.0f / kSamples;
                if (i1 < x1) coverage[i1] += (c1 - i1) / kSamples;
            }
        }
        for (int x = x0; x < x1; ++x)
            if (coverage[x] > 0) plot(x, y, anim::clamp(coverage[x]));
    }
}

void Canvas::arc(float cx, float cy, float inner, float outer, float from, float to, Color color) {
    const bool full = to - from >= 2 * anim::kPi - 0.001f; // a whole turn, give or take float rounding
    // The box around the arc, from the centre, with y up. A sliver needs only both ends at both
    // radii plus each quarter turn it passes, which keeps short arcs cheap.
    float left = -outer, right = outer, down = -outer, up = outer;
    if (!full) {
        left = right = outer * std::cos(from), down = up = outer * std::sin(from);
        const auto take = [&](float angle, float r) {
            left = std::min(left, r * std::cos(angle)), right = std::max(right, r * std::cos(angle));
            down = std::min(down, r * std::sin(angle)), up = std::max(up, r * std::sin(angle));
        };
        take(from, inner), take(to, inner), take(to, outer);
        const float quarter = anim::kPi / 2;
        for (float q = std::ceil(from / quarter) * quarter; q < to; q += quarter) take(q, outer);
    }
    const int x0 = std::max(static_cast<int>(std::floor(cx + left - 2)), clip_x0_),
              x1 = std::min(static_cast<int>(std::ceil(cx + right + 2)), clip_x1_);
    const int y0 = std::max(static_cast<int>(std::floor(cy - up - 2)), clip_y0_),
              y1 = std::min(static_cast<int>(std::ceil(cy - down + 2)), clip_y1_);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const float dx = x + 0.5f - cx, dy = cy - (y + 0.5f);
            const float r = std::sqrt(dx * dx + dy * dy);
            float coverage =
                anim::clamp(outer - r + 0.5f) * (inner > 0 ? anim::clamp(r - inner + 0.5f) : 1.0f);
            if (!full) {
                // Brings the angle into one turn starting at `from`, so arcs that
                // reach past -pi or pi draw whole.
                float angle = std::atan2(dy, dx);
                while (angle < from) angle += 2 * anim::kPi;
                while (angle >= from + 2 * anim::kPi) angle -= 2 * anim::kPi;
                const float outside = std::min(angle - from, to - angle);
                // Round the arc ends by softening a few pixels past each end.
                coverage *= anim::clamp(outside * r + 0.5f);
            }
            blend(x, y, color, coverage);
        }
    }
}

float Canvas::measure(Font& font, std::string_view utf8, float size) {
    float width = 0;
    char32_t last = 0;
    each_codepoint(utf8, [&](char32_t code) {
        if (last) width += font.kerning(last, code, size);
        width += font.glyph(code, size).advance;
        last = code;
    });
    return width;
}

std::string Canvas::fit(Font& font, const std::string& utf8, float size, float width) {
    if (measure(font, utf8, size) <= width) return utf8;
    std::string text = utf8;
    while (!text.empty()) {
        // Drop the last character: its continuation bytes, then its lead byte.
        while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
        if (!text.empty()) text.pop_back();
        const std::string out = text + "...";
        if (measure(font, out, size) <= width) return out;
    }
    return "";
}

std::vector<std::string> Canvas::wrap(
    Font& font, const std::string& utf8, float size, float width, int max_lines) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t start = 0;
    while (start <= utf8.size()) {
        auto end = utf8.find(' ', start);
        if (end == std::string::npos) end = utf8.size();
        const auto word = utf8.substr(start, end - start);
        const auto candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && measure(font, candidate, size) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        start = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    if (static_cast<int>(lines.size()) > max_lines) {
        std::string rest = lines[max_lines - 1];
        for (std::size_t i = max_lines; i < lines.size(); ++i) rest += " " + lines[i];
        lines.resize(max_lines);
        lines.back() = fit(font, rest, size, width);
    }
    return lines;
}

void Canvas::place(
    Font& font, std::string_view utf8, float x, float y, float size, Align align, std::vector<Placed>& out) {
    const float width = measure(font, utf8, size);
    if (align == Align::Center) x -= width / 2;
    if (align == Align::Right) x -= width;
    // Centers the cap height on y. Cap height is about 0.7 of the pixel size.
    const float baseline = y + size * 0.36f;
    float pen = x;
    char32_t last = 0;
    each_codepoint(utf8, [&](char32_t code) {
        if (last) pen += font.kerning(last, code, size);
        const auto& glyph = font.glyph(code, size);
        if (glyph.width > 0 && glyph.height > 0)
            out.push_back({&glyph, static_cast<int>(std::lround(pen)) + glyph.x_offset,
                static_cast<int>(std::lround(baseline)) + glyph.y_offset});
        pen += glyph.advance;
        last = code;
    });
}

void Canvas::glyph(const Placed& placed, Color color) {
    const auto& glyph = *placed.glyph;
    const int gx0 = std::max(0, clip_x0_ - placed.left), gx1 = std::min(glyph.width, clip_x1_ - placed.left);
    const int gy0 = std::max(0, clip_y0_ - placed.top), gy1 = std::min(glyph.height, clip_y1_ - placed.top);
    for (int gy = gy0; gy < gy1; ++gy)
        for (int gx = gx0; gx < gx1; ++gx)
            blend(placed.left + gx, placed.top + gy, color, glyph.coverage[gy * glyph.width + gx] / 255.0f);
}

namespace {

// The last pixel pair Canvas::draw blended and its result. Card interiors and the panel background repeat one
// pair across a row, so the result is reused.
struct BlendMemo {
    std::uint32_t s = 0, d = 0, out = 0;
    bool remembered = false;
};

// Blends `count` pixels of `s` over `d`, with the source opacity scaled by scale / 255.
void blend_row(const std::uint8_t* s, std::uint8_t* d, int count, int scale, BlendMemo& memo) {
    for (int i = 0; i < count; ++i, s += 4, d += 4) {
        std::uint32_t s_pixel, d_pixel;
        std::memcpy(&s_pixel, s, 4);
        std::memcpy(&d_pixel, d, 4);
        // An identical pixel blends to itself, give or take a little opacity.
        // During a screen change most of the panel is background, so this skips it.
        if (s_pixel == d_pixel) continue;
        if (memo.remembered && s_pixel == memo.s && d_pixel == memo.d) {
            std::memcpy(d, &memo.out, 4);
            continue;
        }
        memo.s = s_pixel;
        memo.d = d_pixel;
        memo.remembered = true;
        const int a = s[3] * scale / 255;
        if (a == 255 || (a > 0 && d[3] == 0)) {
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = static_cast<std::uint8_t>(a);
        } else if (a > 0) {
            // Source over destination, in 0..255 integers.
            const int under = d[3] * (255 - a) / 255, out = a + under;
            for (int c = 0; c < 3; ++c)
                d[c] = static_cast<std::uint8_t>((s[c] * a + d[c] * under + out / 2) / out);
            d[3] = static_cast<std::uint8_t>(out);
        }
        std::memcpy(&memo.out, d, 4);
    }
}

int alpha_scale(float alpha) { return static_cast<int>(std::lround(anim::clamp(alpha) * 255)); }

} // namespace

void Canvas::draw(const Canvas& image, int x, int y, float alpha) {
    const int scale = alpha_scale(alpha);
    const int ix0 = std::max(0, clip_x0_ - x), ix1 = std::min(image.width_, clip_x1_ - x);
    const int iy0 = std::max(0, clip_y0_ - y), iy1 = std::min(image.height_, clip_y1_ - y);
    BlendMemo memo;
    for (int iy = iy0; iy < iy1; ++iy)
        blend_row(&image.pixels_[(static_cast<std::size_t>(iy) * image.width_ + ix0) * 4],
            &pixels_[(static_cast<std::size_t>(y + iy) * width_ + x + ix0) * 4], ix1 - ix0, scale, memo);
}

void Canvas::compose(const Canvas& under, const Canvas& image, int dy, float alpha) {
    const int scale = alpha_scale(alpha);
    const std::size_t row = static_cast<std::size_t>(width_) * 4;
    // Blocks of 16 pixels, which a card or bare background repeats from one row to the next. On the Frame,
    // this inline compare beat memcmp on whole rows by about 6 times.
    constexpr int kBlock = 16;
    constexpr std::size_t kBytes = kBlock * 4;
    const auto same = [](const std::uint8_t* a, const std::uint8_t* b) {
        std::uint64_t differ = 0;
        for (std::size_t i = 0; i < kBytes; i += 8) {
            std::uint64_t x, y;
            std::memcpy(&x, a + i, 8);
            std::memcpy(&y, b + i, 8);
            differ |= x ^ y;
        }
        return differ == 0;
    };
    BlendMemo memo;
    for (int y = 0; y < height_; ++y) {
        const int iy = y - dy;
        auto* out = &pixels_[y * row];
        const auto* d = &under.pixels_[y * row];
        if (iy < 0 || iy >= image.height_) {
            std::memcpy(out, d, row);
            continue;
        }
        const auto* s = &image.pixels_[iy * row];
        const bool above = y > 0 && iy > 0;
        for (int x = 0; x < width_; x += kBlock) {
            const int count = std::min(kBlock, width_ - x);
            const std::size_t at = static_cast<std::size_t>(x) * 4;
            // A block whose source and background both repeat the row above blends the same way.
            if (above && count == kBlock && same(s + at, s + at - row) && same(d + at, d + at - row)) {
                std::memcpy(out + at, out + at - row, kBytes);
                continue;
            }
            std::memcpy(out + at, d + at, static_cast<std::size_t>(count) * 4);
            blend_row(s + at, out + at, count, scale, memo);
        }
    }
}

std::uint64_t Canvas::hash() const {
    // Four independent lanes, so the multiplies overlap and memory speed sets the pace.
    // Width times 4 bytes is a multiple of 32 for every canvas KnockThru draws, and the tail loop covers the
    // rest.
    constexpr std::uint64_t kPrime = 0x100000001b3ull;
    std::uint64_t lanes[4] = {0xcbf29ce484222325ull, 1, 2, 3};
    const auto* bytes = pixels_.data();
    const std::size_t size = pixels_.size();
    std::size_t i = 0;
    for (; i + 32 <= size; i += 32) {
        for (int lane = 0; lane < 4; ++lane) {
            std::uint64_t word;
            std::memcpy(&word, bytes + i + lane * 8, 8);
            lanes[lane] = (lanes[lane] ^ word) * kPrime;
        }
    }
    for (; i < size; ++i) lanes[0] = (lanes[0] ^ bytes[i]) * kPrime;
    return lanes[0] ^ (lanes[1] * 3) ^ (lanes[2] * 5) ^ (lanes[3] * 7);
}

bool Canvas::write_png(const std::filesystem::path& path) const {
    return stbi_write_png(path.c_str(), width_, height_, 4, pixels_.data(), width_ * 4) != 0;
}

} // namespace knockthru
