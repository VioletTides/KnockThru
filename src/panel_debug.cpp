#include "panel.hpp"
#include "panel_style.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace knockthru {

using namespace panel_style;

namespace {

constexpr float kMaxAccel = 100; // m/s², the graph's full scale
constexpr float kGraphPad = 8; // above and below the full scale, inside the graph
constexpr float kTuningTop = kTop + 8, kTuningRow = 76; // the rows of the Tuning field

// All settings in 4 pages by what the numbers measure, as indexes into DebugView::tunables.
struct TuningPage {
    const char* name;
    std::vector<int> rows;
};
const std::array<TuningPage, 4> kTuningPages{{{"Strength", {0, 1, 2, 5, 6}}, {"Speed", {3, 7, 8, 9}},
    {"Timing", {4, 12, 13, 14, 15}}, {"Distance", {10, 11}}}};

Color verdict_color(const FeedEntry& entry) { return entry.good ? kAccent : kError; }

} // namespace

// Advanced: the tabs at the right of the header, a message left of them, and the tab's content below.
void Panel::debug_screen(const PanelState& state) {
    const DebugView& view = *state.debug;
    page_title("Advanced");
    // The tabs sit on the header line at the right, and a message fits between them and the title.
    const Rect track{kPage + kPageWidth - 456, kHeaderY - 34, 456, 68};
    const auto tabs =
        segments(track, {"Live", "Tuning", "Status"}, static_cast<int>(debug_tab_), kBody, kActive);
    for (std::size_t i = 0; i < tabs.size(); ++i)
        targets_.push_back({tabs[i], std::nullopt, std::nullopt, std::nullopt, static_cast<DebugTab>(i)});
    if (!state.message.empty()) page_message(state, track.x - 24);
    switch (debug_tab_) {
    case DebugTab::Live: debug_live(view); break;
    case DebugTab::Tuning: debug_tuning(view); break;
    case DebugTab::Status: debug_status(view); break;
    }
}

// Under an "Earlier" heading, one row per entry: its title, its verdict, and its detail.
void Panel::feed_rows(Rect rect, const std::vector<FeedEntry>& entries) {
    if (entries.empty()) return;
    field(rect, kSurface);
    const float x = rect.x + 24, w = rect.w - 48;
    canvas_.text(bold_, "Earlier", x, rect.y + 38, kBody, kText);
    const int rows = std::min<int>(entries.size(), 3);
    for (int i = 0; i < rows; ++i) {
        const auto& entry = entries[i];
        const float y = rect.y + 96 + i * 96;
        if (i > 0) canvas_.rounded_rect({x, y - 34, w, 1.5f}, 0, kHairline);
        const float verdict_w = canvas_.measure(bold_, entry.verdict, kDetail);
        canvas_.text(bold_, entry.verdict, x + w, y, kDetail, verdict_color(entry), Align::Right);
        canvas_.text(bold_, canvas_.fit(bold_, entry.title, kBody, w - verdict_w - 16), x, y, kBody, kText);
        if (!entry.detail.empty())
            canvas_.text(regular_, canvas_.fit(regular_, entry.detail, kDetail, w), x, y + 32, kDetail, kDim);
    }
}

// Three traces over the graph's span, newest at the right, and the threshold on top. A value
// above the full scale leaves the graph: its line is cut at the top edge and a triangle marks the spot.
void Panel::debug_graph(Rect rect, const DebugView& view) {
    constexpr int points = static_cast<int>(DebugModel::kGraphSeconds / DebugModel::kBucketSeconds + 0.5);
    const float top = rect.y + kGraphPad, bottom = rect.y + rect.h - kGraphPad;
    // Not a number reads as off the scale too, because `!(value <= full scale)` holds for it.
    const auto off_scale = [](float accel) { return !(accel <= kMaxAccel); };
    const auto y_of = [&](float accel) {
        return off_scale(accel) ? top : bottom - accel / kMaxAccel * (bottom - top);
    };
    const auto x_of = [&](int i) { return rect.x + i * rect.w / (points - 1); };
    // Headset first, so the controllers draw over it.
    const std::array<std::pair<Device, Color>, 3> traces{
        {{Device::Hmd, kHeadsetTrace}, {Device::Right, kUpdate}, {Device::Left, kAccent}}};
    for (const auto& [device, color] : traces) {
        const auto& values = view.accel[static_cast<int>(device)];
        const int count = std::min<int>(values.size(), points), first = points - count;
        const std::size_t skip = values.size() - count;
        for (int i = 1; i < count; ++i) {
            const float a = values[skip + i - 1], b = values[skip + i];
            // A segment with an end off the scale runs toward a point above the graph, and the part above
            // the top edge is cut. Two off-scale ends leave nothing to draw.
            const float reach = 2 * kGraphPad;
            Point from{x_of(first + i - 1), y_of(a)}, to{x_of(first + i), y_of(b)};
            if (off_scale(a) && off_scale(b)) continue;
            if (off_scale(a)) {
                const float cut = (to.y - top) / (to.y - (top - reach));
                from = {to.x + (from.x - to.x) * cut, top};
            } else if (off_scale(b)) {
                const float cut = (from.y - top) / (from.y - (top - reach));
                to = {from.x + (to.x - from.x) * cut, top};
            }
            canvas_.line(from, to, 3, color);
        }
        // One triangle per run of off-scale buckets.
        for (int i = 0; i < count; ++i) {
            if (!off_scale(values[skip + i])) continue;
            int end = i;
            while (end + 1 < count && off_scale(values[skip + end + 1])) ++end;
            const float cx = (x_of(first + i) + x_of(first + end)) / 2;
            canvas_.polygon({{{cx - 6, top + 1}, {cx + 6, top + 1}, {cx, rect.y - 4}}}, color);
            i = end;
        }
    }
    // The line sits on a whole pixel row so its two pixels stay crisp.
    const float ty = std::round(y_of(static_cast<float>(view.threshold)));
    canvas_.rounded_rect({rect.x, ty - 1, rect.w, 2}, 1, kDim);
    const std::string label = number(view.threshold, 0) + " m/s²";
    const float pill_w = canvas_.measure(regular_, label, 24) + 32;
    canvas_.rounded_rect({rect.x + rect.w - pill_w, ty - 18, pill_w, 36}, kTagRadius, kRaised);
    canvas_.text(regular_, label, rect.x + rect.w - pill_w / 2, ty, kDetail, kDim, Align::Center);
}

// Three dots in a row, the first `filled` of them solid.
void Panel::set_dots(float x, float cy, float radius, int filled) {
    for (int i = 0; i < 3; ++i) {
        const float cx = x + radius + i * (2 * radius + 10);
        if (i < filled)
            canvas_.circle(cx, cy, radius, kAccent);
        else
            canvas_.arc(cx, cy, radius - 2.5f, radius, 0, 7, kDim);
    }
}

void Panel::debug_live(const DebugView& view) {
    const float top = kTop, gw = (kPageWidth - kGroupGap) / 2;
    field({kPage, top, gw, kBottom - top}, kSurface);
    // The key to the three traces.
    float key_x = kPage + 24;
    const std::array<std::pair<const char*, Color>, 3> keys{
        {{"Left", kAccent}, {"Right", kUpdate}, {"Headset", kHeadsetTrace}}};
    for (const auto& [name, color] : keys) {
        canvas_.rounded_rect({key_x, top + 36, 18, 4}, 2, color);
        canvas_.text(regular_, name, key_x + 26, top + 38, kDetail, kDim);
        key_x += 26 + canvas_.measure(regular_, name, kDetail) + 28;
    }
    debug_graph({kPage + 20, top + 64, gw - 40, kBottom - top - 64 - 72}, view);
    canvas_.text(regular_, "Knocks", kPage + 24, 700, kDetail, kText);
    set_dots(kPage + 115, 700, 9, view.set_knocks);

    // The last knock, and the ones before it.
    const Rect last{kPage + gw + kGroupGap, top, kPageWidth - gw - kGroupGap, 200};
    const float x = last.x + 24, w = last.w - 48;
    field(last, kSurface);
    canvas_.text(bold_, "Last knock", x, top + 38, kBody, kText);
    if (view.last) {
        // The device or set it came from, beside the heading.
        const float heading_w = canvas_.measure(bold_, "Last knock", kBody) + 16;
        canvas_.text(regular_, canvas_.fit(regular_, view.last->title, kDetail, w - heading_w), x + w,
            top + 38, kDetail, kDim, Align::Right);
        canvas_.text(bold_, canvas_.fit(bold_, view.last->verdict, kLarge, w), x, top + 100, kLarge,
            verdict_color(*view.last));
        canvas_.text(regular_, canvas_.fit(regular_, view.last->detail, kBody, w), x, top + 156, kBody, kDim);
    } else {
        canvas_.text(bold_, canvas_.fit(bold_, "No knocks yet", kLarge, w), x, top + 100, kLarge, kDim);
    }
    feed_rows({last.x, top + 200 + kGroupGap, last.w, kBottom - top - 200 - kGroupGap}, view.recent);
}

// A detector number: its name, its detail, and a stepper. A changed value is yellow until it is kept.
void Panel::tuning_row(Rect rect, const Tunable& tunable, int index, bool divider) {
    if (divider) canvas_.rounded_rect({rect.x + kInset, rect.y, rect.w - 2 * kInset, 1.5f}, 0, kHairline);
    const float cy = rect.y + rect.h / 2, right = rect.x + rect.w - kInset;
    row_text({rect.x, rect.y, rect.w - 216 - kInset + 150 - 16, rect.h}, tunable.label, tunable.detail, true,
        kText);
    stepper(right, cy, number(tunable.value, tunable.decimals), tunable.changed() ? kUpdate : kText, index);
}

// One raised control 216 wide: minus, the value, plus. Each end lights on hover and takes its own press.
void Panel::stepper(float right, float cy, const std::string& value, Color ink, int index) {
    const float w = 216, h = 60, end = 64, x = right - w, top = cy - h / 2;
    canvas_.rounded_rect({x, top, w, h}, kControlRadius, kRaised);
    for (int side = 0; side < 2; ++side) {
        const Rect hit{side == 0 ? x : right - end, top, end, h};
        if (hovered(hit)) {
            canvas_.rounded_rect(hit, kControlRadius, kRaisedHover);
            // The inner edge is square, where the end meets the value.
            canvas_.rounded_rect({side == 0 ? hit.x + end / 2 : hit.x, top, end / 2, h}, 0.5f, kRaisedHover);
        }
        const float bx = hit.x + end / 2;
        canvas_.rounded_rect({bx - 8, cy - 1.5f, 16, 3}, 0.5f, kText);
        if (side == 1) canvas_.rounded_rect({bx - 1.5f, cy - 8, 3, 16}, 0.5f, kText);
        canvas_.rounded_rect({side == 0 ? x + end : right - end - 1.5f, cy - 18, 1.5f, 36}, 0, kSurface);
        PanelClick click{side == 0 ? PanelCommand::TuneDown : PanelCommand::TuneUp};
        click.tunable = index;
        targets_.push_back({hit, click});
    }
    canvas_.text(bold_, value, x + w / 2, cy, kBody, ink, Align::Center);
}

// Unsaved changes get Undo and Save. Saved settings get Restore defaults, for tuning that broke knocks.
void Panel::debug_footer(const DebugView& view, Rect rect) {
    field(rect, kSurface);
    const bool dirty =
        std::any_of(view.tunables.begin(), view.tunables.end(), [](const Tunable& t) { return t.changed(); });
    const float x = rect.x + kInset, cy = rect.y + rect.h / 2, by = cy - kButtonHeight / 2,
                right = rect.x + rect.w - kInset;
    if (!dirty) {
        canvas_.text(bold_, "Using saved settings", x, cy, kBody, kText);
        const float w = button_width("Restore defaults");
        button({right - w, by, w, kButtonHeight}, "Restore defaults", std::nullopt, Screen::RestoreDefaults);
        return;
    }
    canvas_.text(bold_, "Not saved yet", x, cy - 15, kBody, kText);
    canvas_.text(regular_, "Yellow", x, cy + 19, kDetail, kUpdate);
    canvas_.text(regular_, " values work until KnockThru restarts",
        x + canvas_.measure(regular_, "Yellow", kDetail), cy + 19, kDetail, kDim);
    const float undo_w = button_width("Undo changes");
    const Rect keep{right - kButtonWidth, by, kButtonWidth, kButtonHeight};
    button(keep, "Save", PanelClick{PanelCommand::KeepTuning}, std::nullopt, Look::Primary);
    button({keep.x - kControlGap - undo_w, by, undo_w, kButtonHeight}, "Undo changes",
        PanelClick{PanelCommand::UndoTuning}, std::nullopt);
}

// The 5 numbers calibration sets, then All settings. All settings shows every number, a page at a time.
void Panel::debug_tuning(const DebugView& view) {
    field({kPage, kTop, kPageWidth, 472}, kSurface);
    const int count = static_cast<int>(view.tunables.size());
    const auto row = [&](int i) { return Rect{kPage, kTuningTop + i * kTuningRow, kPageWidth, kTuningRow}; };
    std::vector<int> shown;
    if (debug_all_) {
        debug_page_ = std::clamp(debug_page_, 0, static_cast<int>(kTuningPages.size()) - 1);
        shown = kTuningPages[debug_page_].rows;
    } else {
        shown = {0, 1, 2, 3, 4};
    }
    int n = 0;
    for (const int index : shown)
        if (index < count) {
            tuning_row(row(n), view.tunables[index], index, n > 0);
            ++n;
        }
    const Rect last = row(5);
    canvas_.rounded_rect({last.x + 24, last.y, last.w - 48, 1.5f}, 0, kHairline);
    const float cy = last.y + last.h / 2;
    if (!debug_all_) {
        const Rect hit{last.x + 8, last.y + 4, last.w - 16, last.h - 8};
        if (hovered(hit)) canvas_.rounded_rect(hit, kControlRadius, kSurfaceHover);
        canvas_.text(bold_, "All settings", last.x + kInset, cy, kBody, kText);
        chevron(last.x + last.w - 44, cy, false);
        targets_.push_back({hit, std::nullopt, std::nullopt, std::nullopt, std::nullopt, true});
    } else {
        const float right = kPage + kPageWidth - kInset, fewer_w = button_width("Fewer settings");
        button({kPage + kInset, cy - kButtonHeight / 2, fewer_w, kButtonHeight}, "Fewer settings",
            std::nullopt, std::nullopt);
        targets_.back().all_settings = false;
        canvas_.text(bold_, kTuningPages[debug_page_].name, kPage + kInset + fewer_w + 24, cy, kBody, kText);
        const int pages = static_cast<int>(kTuningPages.size());
        const Rect next{right - kButtonWidth, cy - kButtonHeight / 2, kButtonWidth, kButtonHeight},
            previous{
                next.x - kControlGap - kButtonWidth, cy - kButtonHeight / 2, kButtonWidth, kButtonHeight};
        canvas_.text(regular_, std::to_string(debug_page_ + 1) + " of " + std::to_string(pages),
            previous.x - 20, cy, kDetail, kDim, Align::Right);
        const bool first = debug_page_ == 0, end = debug_page_ == pages - 1;
        button(previous, "Previous", std::nullopt, std::nullopt, first ? Look::Off : Look::Plain);
        if (!first) targets_.back().debug_page = debug_page_ - 1;
        button(next, "Next", std::nullopt, std::nullopt, end ? Look::Off : Look::Plain);
        if (!end) targets_.back().debug_page = debug_page_ + 1;
    }
    debug_footer(view, {kPage, kTop + 472 + kGroupGap, kPageWidth, kBottom - kTop - 472 - kGroupGap});
}

// The 6 readings, 3 a side, then the test buttons in rows across the page.
void Panel::debug_status(const DebugView& view) {
    const auto& rows = view.status;
    for (std::size_t i = 0; i < rows.size() && i < 6; ++i) {
        const auto& row = rows[i];
        const float col = (kPageWidth - kRowGap) / 2;
        const Rect rect{
            kPage + (i < 3 ? 0 : col + kRowGap), kTop + (i % 3) * (kRowHeight + kRowGap), col, kRowHeight};
        field(rect, kSurface);
        const float x = rect.x + 24, right = rect.x + rect.w - 24, cy = rect.y + rect.h / 2;
        // The value takes what the label and detail leave, so "Failed after 140 ms" fits.
        const float words = std::max(canvas_.measure(bold_, row.label, kBody),
            row.detail.empty() ? 0.0f : canvas_.measure(regular_, row.detail, kDetail));
        const std::string value = canvas_.fit(regular_, row.value, kBody, right - x - 16 - words);
        const float room = right - canvas_.measure(regular_, value, kBody) - 16 - x;
        canvas_.text(regular_, value, right, cy, kBody, row.bad ? kError : kDim, Align::Right);
        canvas_.text(bold_, canvas_.fit(bold_, row.label, kBody, room), x, row.detail.empty() ? cy : cy - 15,
            kBody, kText);
        if (!row.detail.empty())
            canvas_.text(
                regular_, canvas_.fit(regular_, row.detail, kDetail, room), x, cy + 19, kDetail, kDim);
    }
    struct Test {
        const char* label;
        PanelCommand command;
    };
    const std::array<std::pair<const char*, std::array<Test, 2>>, 2> tests{
        {{"Test feedback", {{{"Buzz", PanelCommand::TestBuzz}, {"Click", PanelCommand::TestClick}}}},
            {"Test actions", {{{"Passthrough", PanelCommand::RoomView}, {"Style", PanelCommand::Style}}}}}};
    // Every test button has the widest label's width, so the two rows line up.
    float w = 0;
    for (const auto& row : tests)
        for (const auto& test : row.second) w = std::max(w, button_width(test.label));
    for (std::size_t i = 0; i < tests.size(); ++i) {
        const Rect rect{kPage,
            kTop + 3 * (kRowHeight + kRowGap) + kGroupGap - kRowGap + i * (kRowHeight + kRowGap), kPageWidth,
            kRowHeight};
        field(rect, kSurface);
        row_text(rect, tests[i].first, "", false, kText);
        float x = rect.x + rect.w - kInset;
        for (int b = 1; b >= 0; --b) {
            const auto& test = tests[i].second[b];
            x -= w;
            button({x, rect.y + (kRowHeight - kButtonHeight) / 2, w, kButtonHeight}, test.label,
                PanelClick{test.command}, std::nullopt);
            x -= kControlGap;
        }
    }
}

} // namespace knockthru
