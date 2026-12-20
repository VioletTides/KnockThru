#include "panel.hpp"
#include "panel_style.hpp"
#include "hat_shapes.hpp"
#include "logo_shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <tuple>

namespace knockthru {

using namespace panel_style;

Panel::Panel(const std::filesystem::path& fonts)
    : bold_(fonts / "NotoSans-SemiBold.ttf"), regular_(fonts / "NotoSans-Regular.ttf"),
      canvas_(kWidth, kHeight), risen_(kWidth, kHeight), background_(kWidth, kHeight) {
    background_.rounded_rect({0, 0, kWidth, kHeight}, 28, kBackground);
}

// Drawing the icon from its outlines is slow, so each size is drawn once and kept.
const Canvas& Panel::icon(int size, bool santa_hat) {
    const auto key = std::make_pair(size, santa_hat);
    auto found = icons_.find(key);
    if (found == icons_.end()) {
        found = icons_.emplace(key, Canvas(size, size)).first;
        draw_icon(found->second, IconStyle::Tile, santa_hat);
    }
    return found->second;
}

// The sidebar page a card or the Advanced warning draws over.
Panel::Screen Panel::page_of(Screen screen, Screen warning_from) {
    switch (screen) {
    case Screen::ActionList: return Screen::Actions;
    case Screen::LogoList:
    case Screen::Reset:
    case Screen::Report: return Screen::General;
    case Screen::RestoreDefaults: return Screen::Debug;
    case Screen::AdvancedWarning: return warning_from;
    default: return screen;
    }
}

bool santa_hat_day(const std::tm& local) {
    return (local.tm_mon == 11 && local.tm_mday >= 20) || (local.tm_mon == 0 && local.tm_mday == 1);
}

// Draws `text` wrapped to `width` in at most `max_lines` lines, `leading` pixels apart.
// Returns the y after the last line.
float Panel::paragraph(Font& font, const std::string& text, float x, float y, float size, float leading,
    float width, int max_lines, Color color) {
    for (const auto& line : draw_.wrap(font, text, size, width, max_lines)) {
        draw_.text(font, line, x, y, size, color);
        y += leading;
    }
    return y;
}

bool Panel::hovered(Rect rect) {
    const bool in = hover_ && rect.contains(hover_->first, hover_->second);
    hover_tests_.push_back({rect, in});
    return in;
}

// True when a render would draw the last frame again: it read no clock, nothing was clicked since, the
// state is equal, and the pointer is inside the same hovered rectangles. Advanced reads a DebugView that
// changes behind its pointer, so it never repeats.
bool Panel::repeats(const PanelState& state, std::optional<std::pair<float, float>> hover) const {
    if (reads_clock_ || clicked_ || debug_open() || !(state == drawn_state_)) return false;
    if (hover == hover_) return true;
    for (const auto& [rect, in] : hover_tests_)
        if ((hover && rect.contains(hover->first, hover->second)) != in) return false;
    return true;
}

void Panel::switch_control(float right, float cy, bool on, bool enabled, float scale) {
    const float h = 48 * scale, w = 80 * scale, r = h / 2;
    const Rect track{right - w, cy - r, w, h};
    Color fill = kRaisedHover, knob = kKnobOff;
    if (!enabled) {
        fill = kSurfaceHover;
        knob = kDim;
    } else if (on) {
        fill = kAccent;
        knob = kText;
    }
    draw_.rounded_rect(track, r, fill);
    draw_.circle(on ? track.x + track.w - r : track.x + r, cy, r - 6 * scale, knob);
}

void Panel::button(Rect rect, const std::string& label, std::optional<PanelClick> click,
    std::optional<Screen> go_to, Look look, float size) {
    if (look == Look::Off) {
        draw_.rounded_rect(rect, kControlRadius, kSurfaceHover);
        draw_.text(bold_, label, rect.x + rect.w / 2, rect.y + rect.h / 2, size, kDim, Align::Center);
        return;
    }
    const bool hover = hovered(rect);
    Color fill = hover ? kRaisedHover : kRaised, ink = look == Look::Danger ? kError : kText;
    if (look == Look::PrimaryDanger) {
        fill = hover ? kErrorHover : kError;
        ink = kOnError;
    } else if (look == Look::Primary) {
        fill = hover ? kAccentFillHover : kAccentFill;
    }
    draw_.rounded_rect(rect, kControlRadius, fill);
    draw_.text(bold_, label, rect.x + rect.w / 2, rect.y + rect.h / 2, size, ink, Align::Center);
    targets_.push_back({rect, click, go_to});
}

// A button's width for `label`: the label with 32 px each side, and at least 170.
float Panel::button_width(const std::string& label, float min) {
    return std::max(min, std::ceil(draw_.measure(bold_, label, kBody)) + 64);
}

// A track with one segment per name. The selected segment has the selection fill and the hovered one lights
// up. Returns the segments, for the caller's targets.
std::vector<Rect> Panel::segments(Rect track, const std::vector<std::string>& names,
    std::optional<int> selected, float size, Color raised) {
    (void)raised;
    draw_.rounded_rect(track, kRadius, kSurface);
    const float w = (track.w - 12) / names.size();
    std::vector<Rect> out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const Rect segment{track.x + 6 + i * w, track.y + 6, w, track.h - 12};
        const bool on = selected == static_cast<int>(i);
        if (on)
            draw_.rounded_rect(segment, kRadius - 6, kActive);
        else if (hovered(segment))
            draw_.rounded_rect(segment, kRadius - 6, kSurfaceHover);
        draw_.text(bold_, names[i], segment.x + segment.w / 2, segment.y + segment.h / 2, size,
            on ? kText : kDim, Align::Center);
        out.push_back(segment);
    }
    return out;
}

void Panel::message(const PanelState& state, float y) {
    paragraph(regular_, state.message, kMargin, y, kDetail, kDetailLeading, kWidth - 2 * kMargin, 2,
        state.message_is_error ? kError : kDim);
}

// An error line in the page column, under a sidebar page.
void Panel::page_message(const PanelState& state, std::optional<float> right) {
    header_note(state.message, state.message_is_error ? kError : kDim, right);
}

void Panel::field(Rect rect, Color fill) { draw_.rounded_rect(rect, kRadius, fill); }

// A title, and under it a dim detail line when there is one, centred on the row.
void Panel::row_text(
    Rect rect, const std::string& title, const std::string& detail, bool bold, Color color, float indent) {
    (void)bold; // every row title is semibold
    const float cy = rect.y + rect.h / 2, width = rect.w - indent - 150;
    draw_.text(bold_, draw_.fit(bold_, title, kBody, width), rect.x + indent, detail.empty() ? cy : cy - 15,
        kBody, color);
    if (!detail.empty())
        draw_.text(
            regular_, draw_.fit(regular_, detail, kDetail, width), rect.x + indent, cy + 19, kDetail, kDim);
}

// A field with a switch at its right. The whole field takes the press.
void Panel::field_switch(Rect rect, std::optional<PanelClick> click, bool on, const std::string& title,
    const std::string& detail, bool enabled, bool bold, Color fill) {
    const bool hover = enabled && click && hovered(rect);
    if (hover) fill = fill == kActive ? kActiveHover : kSurfaceHover;
    field(rect, fill);
    row_text(rect, title, detail, bold, enabled ? kText : kDim);
    switch_control(rect.x + rect.w - 24, rect.y + rect.h / 2, on, enabled, 1);
    if (enabled && click) targets_.push_back({rect, click});
}

// A field with a title and a button at its right.
void Panel::field_button(Rect rect, const std::string& title, const std::string& label,
    std::optional<PanelClick> click, std::optional<Screen> go_to, Look look) {
    field(rect, kSurface);
    row_text(rect, title, "", false, kText);
    const float w = button_width(label);
    button({rect.x + rect.w - kInset - w, rect.y + (rect.h - kButtonHeight) / 2, w, kButtonHeight}, label,
        click, go_to, look);
}

// A chevron 14 px across, pointing right or down, centred on (x, cy).
void Panel::chevron(float x, float cy, bool down) {
    const float w = 3, a = 7;
    const std::array<Point, 3> points = down
        ? std::array<Point, 3>{{{x - a, cy - a / 2}, {x, cy + a / 2}, {x + a, cy - a / 2}}}
        : std::array<Point, 3>{{{x - a / 2, cy - a}, {x + a / 2, cy}, {x - a / 2, cy + a}}};
    draw_.line(points[0], points[1], w, kDim);
    draw_.line(points[1], points[2], w, kDim);
    for (const auto& point : points) draw_.circle(point.x, point.y, w / 2, kDim);
}

// A raised cell with a value and a down chevron, which opens a list. The caller adds the target.
void Panel::picker(Rect rect, const std::string& value, bool dim) {
    draw_.rounded_rect(rect, kControlRadius, hovered(rect) ? kRaisedHover : kRaised);
    const float cy = rect.y + rect.h / 2;
    auto& font = dim ? regular_ : bold_;
    draw_.text(font, draw_.fit(font, value, kDetail, rect.w - 18 - 50), rect.x + 18, cy, kDetail,
        dim ? kDim : kText);
    chevron(rect.x + rect.w - 34, cy, true);
}

// Steam's centred list over the page: a title, one item per name, then Cancel. The selected item is lit with
// a check, and the default says so. `indent` leaves room left of the names. An item with a detail shows it
// dim under its name. Returns the items, for the caller's targets.
std::vector<Rect> Panel::list_card(const std::string& title, const std::vector<std::string>& items,
    std::optional<int> selected, std::optional<int> fallback, Screen close, float indent,
    const std::vector<std::string>& details) {
    scrim();
    const float n = static_cast<float>(items.size()), w = 560, x = (kWidth - w) / 2;
    const float h = 72 + n * 76 + 17 + 76 + 8, y = (kHeight - h) / 2;
    draw_.rounded_rect({x, y, w, h}, kRadius, kSurface);
    draw_.text(bold_, title, x + kInset, y + 40, kHeading, kText);
    std::vector<Rect> out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Rect item{x + 8, y + 72 + i * 76, w - 16, 68};
        const float cy = item.y + item.h / 2;
        const bool on = selected == static_cast<int>(i);
        if (on)
            draw_.rounded_rect(item, kControlRadius, kActive);
        else if (hovered(item))
            draw_.rounded_rect(item, kControlRadius, kSurfaceHover);
        const bool detail = i < details.size() && !details[i].empty();
        const float name_y = detail ? cy - 14 : cy;
        draw_.text(bold_, items[i], x + indent, name_y, kBody, kText);
        if (fallback == static_cast<int>(i))
            draw_.text(regular_, "(default)", x + indent + draw_.measure(bold_, items[i], kBody) + 10, name_y,
                kDetail, kDim);
        if (detail) draw_.text(regular_, details[i], x + indent, cy + 18, kDetail, kDim);
        if (on) check_mark(x + w - 40, cy, 20, 1);
        out.push_back(item);
    }
    const float line = y + 72 + n * 76 + 8;
    draw_.rounded_rect({x + 24, line, w - 48, 1.5f}, 0, kHairline);
    const Rect cancel{x + 8, line + 9, w - 16, 68};
    if (hovered(cancel)) draw_.rounded_rect(cancel, kControlRadius, kSurfaceHover);
    draw_.text(bold_, "Cancel", x + kInset, cancel.y + cancel.h / 2, kBody, kText);
    targets_.push_back({cancel, std::nullopt, close});
    return out;
}

// One bar per step at the top right. Steps up to `current` (from 1) are filled.
void Panel::steps(int current, int total) {
    const float w = 44, gap = 10, right = kWidth - kMargin, y = 64;
    const float left = right - total * w - (total - 1) * gap;
    draw_.text(regular_, "Step " + std::to_string(current) + " of " + std::to_string(total), left - 20, y + 4,
        kDetail, kDim, Align::Right);
    for (int i = 0; i < total; ++i)
        draw_.rounded_rect({left + i * (w + gap), y, w, 8}, 4, i < current ? kAccent : kRaised);
}

// A check mark drawn as two bars on an accent circle, or on `fill`. `pop` scales it from 0 to 1.
void Panel::check_mark(float cx, float cy, float radius, float pop, std::optional<Color> fill) {
    draw_.circle(cx, cy, radius * pop, fill.value_or(kAccent));
    const float s = pop * radius / 34;
    draw_.polygon({{{cx - 16 * s, cy}, {cx - 6 * s, cy + 11 * s}, {cx - 6 * s, cy + 20 * s},
                      {cx - 21 * s, cy + 5 * s}}},
        kText);
    draw_.polygon({{{cx - 6 * s, cy + 11 * s}, {cx + 16 * s, cy - 13 * s}, {cx + 21 * s, cy - 8 * s},
                      {cx - 6 * s, cy + 20 * s}}},
        kText);
}

// A button that fills from the left with a blue tint as `progress` goes from 0 to 1. It takes no clicks.
void Panel::progress_button(Rect rect, const std::string& label, float progress) {
    draw_.rounded_rect(rect, kControlRadius, kRaised);
    // The button's outline with every point right of the fill's edge pulled back to it. The outline
    // is convex, so this is the button shape cut off at the edge.
    const float edge = rect.x + rect.w * std::clamp(progress, 0.0f, 1.0f), r = kControlRadius;
    if (edge > rect.x) {
        std::vector<Point> outline;
        const std::array<std::array<float, 3>, 4> corners{
            {{rect.x + rect.w - r, rect.y + r, -anim::kPi / 2}, {rect.x + rect.w - r, rect.y + rect.h - r, 0},
                {rect.x + r, rect.y + rect.h - r, anim::kPi / 2}, {rect.x + r, rect.y + r, anim::kPi}}};
        for (const auto& [cx, cy, start] : corners)
            for (int i = 0; i <= 8; ++i) {
                const float a = start + anim::kPi / 2 * static_cast<float>(i) / 8;
                outline.push_back({std::min(cx + r * std::cos(a), edge), cy + r * std::sin(a)});
            }
        draw_.polygon({outline}, Color{kAccent.r, kAccent.g, kAccent.b, 110});
    }
    draw_.text(bold_, label, rect.x + rect.w / 2, rect.y + rect.h / 2, kBody, kText, Align::Center);
}

// Steam's alert mark from its Settings icon, a tapered bar over a dot, centered on (cx, cy).
// At scale 1 it is about 17 px tall.
void Panel::alert_mark(float cx, float cy, float s, Color color) {
    const float top = cy - 8.37f * s;
    draw_.polygon({{{cx - 3.37f * s, top}, {cx + 3.37f * s, top}, {cx + 2.22f * s, top + 8 * s},
                      {cx - 2.22f * s, top + 8 * s}}},
        color);
    draw_.circle(cx, top + 13.87f * s, 2.87f * s, color);
}

const Canvas& Panel::render(
    const PanelState& state, std::optional<std::pair<float, float>> hover, double now) {
    if (repeats(state, hover)) return *shown_;
    hover_ = hover;
    now_ = now;
    reads_clock_ = clicked_ = false;
    hover_tests_.clear();
    targets_.clear();
    draw_.reset();
    const auto& calibration = state.calibration;
    if (!calibration && was_calibrating_) {
        // Canceled, timed out, or saved. The tour shows its own marks, so Saved is only for Knocks.
        if (state.tour) {
            screen_ = Screen::Home;
        } else if (state.calibration_saved) {
            saved_ = *state.calibration_saved;
            screen_ = Screen::Saved;
        } else {
            screen_ = Screen::Knocks;
        }
    }
    was_calibrating_ = calibration.has_value();
    if ((screen_ == Screen::AdvancedWarning || debug_open()) && !state.debug) screen_ = Screen::Home;
    if (state.tour.has_value() != was_touring_) screen_ = Screen::Home; // started, finished, or skipped
    was_touring_ = state.tour.has_value();
    // The tour's Calibrate step hands over to the Learn screen, whose Back returns to the tour.
    const bool tour_on_screen = state.tour && screen_ != Screen::Learn;

    // Every sidebar page and its cards share one view, so switching pages does not rise. Saved stays on the
    // Try it screen.
    Screen view = screen_;
    std::optional<TourView::Step> tour_step;
    if (calibration) {
        using Phase = CalibrationView::Phase;
        view = calibration->phase == Phase::Recording ? Screen::Record : Screen::Try;
        if (view == Screen::Record)
            record_screen(state, *calibration);
        else
            try_screen(state, *calibration);
    } else if (tour_on_screen) {
        view = Screen::Tour;
        tour_step = state.tour->step;
        tour_screen(state, *state.tour);
        if (screen_ == Screen::SkipTour)
            confirm_card("Skip the tour?", "You can replay it any time from General", "Keep going",
                Screen::Home, "Skip tour", PanelClick{PanelCommand::TourSkip}, Screen::Home, false, true);
    } else if (screen_ == Screen::Learn) {
        learn_screen(state);
    } else if (screen_ == Screen::Saved) {
        view = Screen::Try;
        saved_screen(state);
    } else {
        const Screen page = page_of(screen_, warning_from_);
        view = Screen::Home;
        sidebar(state, page);
        switch (page) {
        case Screen::Knocks: knocks_page(state); break;
        case Screen::Actions: actions_page(state); break;
        case Screen::General: general_page(state); break;
        case Screen::Updates: updates_page(state); break;
        case Screen::Debug: debug_screen(state); break;
        default: home_page(state); break;
        }
        switch (screen_) {
        case Screen::ActionList: action_list(state); break;
        case Screen::LogoList: logo_list(state); break;
        case Screen::Reset:
            confirm_card("Reset KnockThru?",
                "This deletes your settings, blocked games, and calibration. The tour starts again "
                "afterward.",
                "Cancel", Screen::General, "Reset", PanelClick{PanelCommand::FactoryReset}, Screen::Home,
                true);
            break;
        case Screen::Report: report_card(state); break;
        case Screen::AdvancedWarning: advanced_warning(); break;
        case Screen::RestoreDefaults:
            confirm_card("Restore defaults?",
                "Every knock number goes back to the default. Calibrate again afterward.", "Cancel",
                Screen::Debug, "Restore", PanelClick{PanelCommand::RestoreDefaults}, Screen::Debug, true);
            break;
        default: break;
        }
    }
    if (state.update_notice && !calibration && !tour_on_screen) update_card(state);

    // A new view rises into place. The first render has nothing to move from.
    if ((view_ && *view_ != view) || (tour_step && tour_step_ && *tour_step_ != *tour_step)) view_t_ = now;
    view_ = view;
    tour_step_ = tour_step;
    const float entering = static_cast<float>((now - view_t_) / 0.3);
    const bool rising = entering < 1 && now > 0;
    auto [top, bottom] = draw_.paint(canvas_, background_);
    // A rise moves the whole view, and its first and last frames switch images.
    if (rising || shown_ == &risen_) {
        top = 0;
        bottom = kHeight;
    }
    if (top < bottom) {
        changed_top_ = std::min(changed_top_, top);
        changed_bottom_ = std::max(changed_bottom_, bottom);
    }
    frame_hash_ = draw_.hash();
    shown_ = &canvas_;
    if (rising) {
        const int dy = static_cast<int>(std::lround(20 * (1 - anim::ease_out(entering))));
        risen_.compose(background_, canvas_, dy, anim::ease_out(entering));
        frame_hash_ ^= std::hash<float>{}(entering) * 0x9e3779b97f4a7c15ull;
        shown_ = &risen_;
    }
    transitioning_ = entering < 1;
    reads_clock_ |= transitioning_;
    if (!(state == drawn_state_)) drawn_state_ = state;
    // The knock pictures loop on these, and the Live graph moves.
    animating_ = view == Screen::Learn || view == Screen::Record || view == Screen::Try
        || view == Screen::Tour || debug_open() || entering < 1;
    return *shown_;
}

std::pair<int, int> Panel::take_changed_rows() {
    const std::pair<int, int> rows{std::min(changed_top_, changed_bottom_), changed_bottom_};
    changed_top_ = kHeight;
    changed_bottom_ = 0;
    return rows;
}

std::optional<PanelClick> Panel::click(float x, float y) {
    clicked_ = true;
    for (const auto& target : targets_) {
        if (!target.rect.contains(x, y)) continue;
        if (target.go_to) {
            const Screen from = screen_;
            screen_ = *target.go_to;
            if (screen_ == Screen::AdvancedWarning) {
                warning_from_ = page_of(from, warning_from_);
                dont_remind_ = false;
            }
            if (screen_ == Screen::Updates && from != Screen::Updates) whats_new_page_ = 0;
            if (target.learn) learn_ = *target.learn;
        }
        if (target.cell) std::tie(list_way_, list_count_) = *target.cell;
        if (target.tab) debug_tab_ = *target.tab;
        if (target.all_settings) {
            debug_all_ = *target.all_settings;
            debug_page_ = 0;
        }
        if (target.debug_page) debug_page_ = *target.debug_page;
        if (target.dont_remind) dont_remind_ = *target.dont_remind;
        if (target.page) whats_new_page_ = *target.page;
        return target.click ? target.click : PanelClick{PanelCommand::Navigate};
    }
    return std::nullopt;
}

void Panel::draw_icon(Canvas& canvas, IconStyle style, bool santa_hat) {
    const bool tile = style == IconStyle::Tile;
    const float s = static_cast<float>(canvas.width());
    canvas.clear({0, 0, 0, 0});
    if (tile) canvas.rounded_rect({0, 0, s, s}, s * 0.22f, {kBackground.r, kBackground.g, kBackground.b});
    // Two Steam Frame controllers knocking heads, from logo_shapes.hpp on a 64 by 64 grid. The
    // mark spans x 7.3 to 56.7 and y 8.1 to 56.2. Without the tile, it fills the canvas. The
    // hat reaches left to x 1.9, so with the hat it fills a wider square.
    const float k = tile ? s / 64 : santa_hat ? s / 55.5f : s / 50;
    const Point shift = tile ? Point{0, 0} : santa_hat ? Point{1.6f, 4.4f} : Point{7, 7};
    const auto rings_of = [&](int first, int count, const int* ring_sizes, const float*& point) {
        std::vector<std::vector<Point>> rings;
        for (int r = first; r < first + count; ++r) {
            auto& ring = rings.emplace_back();
            for (int i = 0; i < ring_sizes[r]; ++i, point += 2)
                ring.push_back({(point[0] - shift.x) * k, (point[1] - shift.y) * k});
        }
        return rings;
    };
    // The white bar icon takes Steam's tint: grey when idle, and white on hover. Its colored
    // parts are half transparent, so they stay apart from the white parts like the blue does.
    // It has no cel shading.
    const auto bar_white = [&](Color color, bool colored) {
        return style == IconStyle::BarWhite
            ? Color{255, 255, 255, static_cast<std::uint8_t>(colored ? 128 : 255)}
            : color;
    };
    // The bar version has wider gaps, so they stay visible at the bar's 38 px.
    const int* ring_sizes = tile ? logo::kRingSizes : logo::bar::kRingSizes;
    const float* point = tile ? logo::kPoints : logo::bar::kPoints;
    static_assert(std::size(logo::kShapes) == std::size(logo::bar::kShapes));
    for (std::size_t n = 0; n < std::size(logo::kShapes); ++n) {
        const auto& shape = tile ? logo::kShapes[n] : logo::bar::kShapes[n];
        const auto rings = rings_of(shape.first_ring, shape.ring_count, ring_sizes, point);
        const bool cel = shape.fill != logo::Fill::Text && shape.fill != logo::Fill::Accent;
        if (cel && style == IconStyle::BarWhite) continue;
        switch (shape.fill) {
        case logo::Fill::Text: canvas.polygon(rings, bar_white(kText, false)); break;
        case logo::Fill::Shade: canvas.polygon(rings, kShade); break;
        case logo::Fill::Highlight: canvas.polygon(rings, kHighlight); break;
        case logo::Fill::Accent: canvas.polygon(rings, bar_white(kAccent, true)); break;
        case logo::Fill::AccentShade: canvas.polygon(rings, kShadeAccent); break;
        }
    }
    if (!santa_hat) return;
    constexpr Color kHatRed{216, 52, 63};
    const float* hat_point = hat::kPoints;
    for (const auto& shape : hat::kShapes) {
        const auto rings = rings_of(shape.first_ring, shape.ring_count, hat::kRingSizes, hat_point);
        // On the tile, a gap shows the tile. Elsewhere it shows whatever is behind the icon.
        if (shape.fill == hat::Fill::Gap && tile)
            canvas.polygon(rings, {kBackground.r, kBackground.g, kBackground.b});
        else if (shape.fill == hat::Fill::Gap)
            canvas.erase(rings);
        else
            canvas.polygon(rings,
                bar_white(shape.fill == hat::Fill::Red ? kHatRed : kText, shape.fill == hat::Fill::Red));
    }
}

} // namespace knockthru
