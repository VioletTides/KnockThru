#include "panel.hpp"
#include "panel_style.hpp"

#include <cmath>
#include <utility>

namespace knockthru {

using namespace panel_style;

// Back and Next along the bottom, with Skip. The first step has Skip and Start, the last Back and Done.
// `next` is Next's look: Off only where the tour cannot go on, Plain while a step waits for something
// optional. Skip always works, after a confirm card.
void Panel::tour_buttons(bool first, bool last, Look next) {
    const float y = kFooterY, h = kActionHeight, w = kActionWidth;
    const Rect go{kWidth - kMargin - w, y, w, h};
    if (first) {
        button({kMargin, y, w, h}, "Skip", std::nullopt, Screen::SkipTour);
        button(go, "Start", PanelClick{PanelCommand::TourNext}, std::nullopt, Look::Primary);
        return;
    }
    button({kMargin, y, w, h}, "Back", PanelClick{PanelCommand::TourBack}, std::nullopt);
    if (last) {
        button(go, "Done", PanelClick{PanelCommand::TourSkip}, std::nullopt, Look::Primary);
        return;
    }
    button({go.x - kControlGap - w, y, w, h}, "Skip", std::nullopt, Screen::SkipTour);
    button(go, "Next", PanelClick{PanelCommand::TourNext}, std::nullopt, next);
}

// The double and triple knock steps: the knock on a loop at the left, and at the
// right what to do and whether it worked. Knocks here really switch.
void Panel::tour_knock_step(const PanelState& state, const TourView& tour) {
    const bool triple = tour.step == TourView::Step::Triple;
    canvas_.text(bold_, triple ? "Knock thrice" : "Knock twice", kMargin, kHeaderY, kTitle, kText);
    const Rect box = kSceneBox;
    // The scene shows each knock left on in turn, one per loop: the kinds, then a finger on the headset.
    const auto headset = static_cast<int>(KnockKind::Headset);
    std::vector<std::pair<KnockKind, bool>> shown; // the kind, and whether a finger knocks
    for (int k = 0; k < 3; ++k)
        if (state.enabled[k]) shown.push_back({static_cast<KnockKind>(k), false});
    if (state.finger) shown.push_back({KnockKind::Headset, true});
    if (shown.empty())
        shown = {{KnockKind::Together, false}, {KnockKind::Surface, false}, {KnockKind::Headset, false}};
    const double loop = 2.6;
    const auto [kind, finger] = shown[static_cast<std::size_t>(now_ / loop) % shown.size()];
    knock_card(kind, box, static_cast<float>(std::fmod(now_, loop)), triple ? 3 : 2, finger);

    const float x = box.x + box.w + 48, w = kWidth - kMargin - x;
    float y = 190;
    const auto title = triple ? "Knock thrice to switch between translucent and opaque"
                              : "Knock twice to switch passthrough";
    y = paragraph(bold_, title, x, y, kHeading, kHeadingLeading, w, 2, kText);
    y += 4;
    // Lists only the kinds left on, since the others do nothing.
    static constexpr const char* kPhrases[3] = {
        "controllers together", "a controller on a surface like your leg", "a controller on the headset"};
    std::vector<std::string> ways;
    for (int k = 0; k < 2; ++k)
        if (state.enabled[k]) ways.push_back(kPhrases[k]);
    if (state.enabled[headset] && state.finger)
        ways.push_back("a controller or finger on the headset");
    else if (state.enabled[headset])
        ways.push_back(kPhrases[headset]);
    else if (state.finger)
        ways.push_back("a finger on the headset");
    // "a", "a or b", "a, b, or c"
    std::string list;
    for (std::size_t i = 0; i < ways.size(); ++i) {
        const bool last = i + 1 == ways.size();
        if (i > 0 && !last) list += ", ";
        if (i > 0 && last) list += ways.size() == 2 ? " or " : ", or ";
        list += ways[i];
    }
    const std::string how = ways.size() > 1 ? "Any of these work: " + list : "Use " + list;
    paragraph(regular_, how, x, y, kBody, kBodyLeading, w, 3, kDim);

    const Rect status{x, 408, w, 220};
    const double heard_t = triple ? tour.triple_t : tour.double_t;
    const float cy = status.y + status.h / 2;
    if (!triple && !state.room_view_error.empty()) {
        canvas_.rounded_rect(status, kRadius, kSurface);
        canvas_.text(bold_, "Passthrough unavailable", status.x + kInset, status.y + 64, kHeading, kError);
        paragraph(regular_, state.room_view_error, status.x + kInset, status.y + 118, kDetail, kDetailLeading,
            status.w - 2 * kInset, 2, kDim);
    } else if (heard_t < 0) {
        listening(status);
    } else {
        canvas_.rounded_rect(status, kRadius, kActive);
        const float cx = status.x + kInset + 34;
        check_mark(cx, cy, 34, anim::ease_out_back(static_cast<float>(now_ - heard_t) / 0.3f));
        std::string title, detail;
        if (triple) {
            title = "Style switched";
            if (state.opaque) title = *state.opaque ? "Style is opaque" : "Style is translucent";
            // A triple knock while passthrough is off sets the style it opens in.
            detail = state.room_view == false ? "Passthrough is off: it opens in this style"
                                              : "Knock thrice again to switch back";
        } else {
            const bool on = state.room_view.value_or(false);
            title = on ? "Passthrough is on" : "Passthrough is off";
            if (state.busy) title = "Switching";
            detail = std::string("Knock twice again to turn it ") + (on ? "off" : "on");
        }
        canvas_.text(bold_, canvas_.fit(bold_, title, kHeading, status.w - 140), cx + 34 + kInset, cy - 22,
            kHeading, kText);
        canvas_.text(regular_, canvas_.fit(regular_, detail, kDetail, status.w - 140), cx + 34 + kInset,
            cy + 24, kDetail, kText);
    }
}

// The first-run tour: welcome, the knock kinds, calibration, the double knock, the triple knock, and done.
void Panel::tour_screen(const PanelState& state, const TourView& tour) {
    using Step = TourView::Step;
    steps(static_cast<int>(tour.step) + 1, 6);
    const float cx = kWidth / 2.0f;
    switch (tour.step) {
    case Step::Welcome: {
        canvas_.draw(icon(152, wears_santa_hat(state.logo, state.santa_day)), (kWidth - 152) / 2, 150);
        canvas_.text(bold_, "Welcome to KnockThru", cx, 370, kHero, kText, Align::Center);
        canvas_.text(regular_, "Knock to switch passthrough, without the side button", cx, 440, kBody, kDim,
            Align::Center);
        tour_buttons(true, false, Look::Primary);
        break;
    }
    case Step::Double:
    case Step::Triple:
        // Next lights up once the knock is heard, but works before then, so a knock that will not register
        // never traps anyone in the tour.
        tour_knock_step(state, tour);
        tour_buttons(false, false,
            (tour.step == Step::Double ? tour.double_t : tour.triple_t) >= 0 ? Look::Primary : Look::Plain);
        break;
    case Step::Kinds: {
        canvas_.text(bold_, "Pick your knocks", kMargin, kHeaderY, kTitle, kText);
        // A field per way, as on Knocks, with how to do it under its name. The whole field is its switch.
        for (int way = 0; way < kWays; ++way) {
            const Rect rect{kMargin, 128 + way * 128.0f, kWidth - 2 * kMargin, 120};
            const auto [kind, finger] = CalibrationTarget::of_way(way);
            field(rect, hovered(rect) ? kSurfaceHover : kSurface);
            knock_scene(kind, {rect.x + 24, rect.y + 18, 140, 84}, 0, 2, finger);
            row_text(rect, kWayNames[way], kWayHow[way], true, kText, 236);
            switch_control(rect.x + rect.w - 24, rect.y + rect.h / 2, state.way_on(way), true, 1);
            targets_.push_back(
                {rect, finger ? PanelClick{PanelCommand::Finger} : PanelClick{PanelCommand::Kind, kind}});
        }
        const bool any_way = state.enabled[0] || state.enabled[1] || state.enabled[2] || state.finger;
        if (!any_way && !state.message_is_error) footer_note("Turn on at least one knock to continue");
        tour_buttons(false, false, any_way ? Look::Primary : Look::Off);
        break;
    }
    case Step::Calibrate: {
        // The defaults catch most knocks, so calibrating is optional and Next always works.
        canvas_.text(bold_, "Calibrate for soft knocks", kMargin, kHeaderY, kTitle, kText);
        calibrate_cards(state, tour);
        tour_buttons(false, false, Look::Primary);
        break;
    }
    case Step::Done:
        check_mark(cx, 230, 56, 1);
        canvas_.text(bold_, "You're set", cx, 340, kHero, kText, Align::Center);
        canvas_.text(regular_, "Replay this tour any time from General", cx, 410, kBody, kDim, Align::Center);
        tour_buttons(false, true, Look::Primary);
        break;
    }
    if (state.message_is_error) footer_note(state.message);
}

// A red note between Back and Skip, the gap every step leaves along the bottom.
void Panel::footer_note(const std::string& text) {
    const float right = kWidth - kMargin - 2 * kActionWidth - kControlGap - kInset;
    note(text, kError, kMargin + kActionWidth + kInset, right, kFooterNoteY);
}

} // namespace knockthru
