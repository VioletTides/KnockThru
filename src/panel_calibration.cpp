#include "panel.hpp"
#include "panel_style.hpp"
#include "calibrator.hpp"
#include "sprite_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace knockthru {

using namespace panel_style;

namespace {

constexpr Color kTable{120, 92, 70};

std::string target_title(CalibrationTarget target) { return kWayNames[target.card()]; }

float head_radius(float height) { return 0.2964f * height; } // measured on the controller sprites

// Draws a sprite with its anchor at (x, y), `height` pixels tall, turned
// counterclockwise by `angle` degrees. It takes the cel shading baked nearest
// that angle, so the light stays at the upper left as the sprite swings.
void draw_sprite(DrawList& canvas, const sprites::Sprite& sprite, float x, float y, float height, float angle) {
    const float a = angle * anim::kPi / 180, c = std::cos(a), s = std::sin(a);
    const sprites::Shading* shading = nullptr;
    for (const auto& baked : sprite.shadings)
        if (!shading || std::abs(baked.angle - angle) < std::abs(shading->angle - angle)) shading = &baked;
    const auto place = [&](const sprites::Rings& source) {
        std::vector<std::vector<Point>> rings;
        for (const auto& ring : source) {
            auto& out = rings.emplace_back();
            for (std::size_t i = 0; i + 1 < ring.size(); i += 2) {
                const float px = ring[i] * height, py = ring[i + 1] * height;
                out.push_back({x + px * c + py * s, y - px * s + py * c});
            }
        }
        return rings;
    };
    const auto fill = [&](const sprites::Rings& source, Color color) {
        if (!source.empty()) canvas.polygon(place(source), color);
    };
    fill(sprite.body, kText);
    if (shading) fill(shading->shade, kShade), fill(shading->highlight, kHighlight);
    fill(sprite.accent, kAccent);
    if (shading) fill(shading->accent_shade, kShadeAccent);
}

// Which way impact rays fly: all around the contact, or out to both sides along a
// surface, starting clear of the controller head that rests on it.
enum class Rays { Around, Sideways };

// Impact lines that fly outward from (x, y) and fade. `played` runs from 0 to 1.
void burst(
    DrawList& canvas, float x, float y, std::optional<float> played, float scale, Rays rays = Rays::Around) {
    if (!played) return;
    const float spread = anim::ease_out(*played), fade = 1 - anim::ease_in_out(*played);
    // Degrees clockwise from the right, as screen y points down.
    constexpr float kAround[] = {22.5f, 67.5f, 112.5f, 157.5f, 202.5f, 247.5f, 292.5f, 337.5f};
    constexpr float kSideways[] = {192, 214, 326, 348};
    const bool around = rays == Rays::Around;
    const float start = around ? 20 : 34;
    const float* directions = around ? kAround : kSideways;
    for (int k = 0, count = around ? 8 : 4; k < count; ++k) {
        const float a = directions[k] * anim::kPi / 180, dx = std::cos(a), dy = std::sin(a);
        const float inner = (start + 14 * spread) * scale, outer = inner + (8 - 2 * spread) * scale;
        // A short ray with round ends, shaped like the rays in images/logo.svg. A single polygon keeps the
        // faded color from doubling where separate end circles would overlap the bar.
        const float half = 3.2f * scale;
        std::vector<Point> ray;
        for (const float end : {outer, inner}) {
            const float cx = x + dx * end, cy = y + dy * end,
                        turn = end == outer ? -anim::kPi / 2 : anim::kPi / 2;
            for (int i = 0; i <= 8; ++i) {
                const float b = a + turn + i * anim::kPi / 8;
                ray.push_back({cx + std::cos(b) * half, cy + std::sin(b) * half});
            }
        }
        canvas.polygon({ray}, faded(kAccent, fade));
    }
}

// Two short arcs beside a controller head while it buzzes, one pulse per buzz, on
// the head's left (`side` -1) or right (1). They grow outward and fade.
void buzz_arcs(DrawList& canvas, float x, float y, float radius, int side, float t, float action, int count,
    float scale) {
    for (int i = 0; i < count; ++i) {
        const float local = (t - action - i * 0.18f) / 0.16f;
        if (local < 0 || local >= 1) continue;
        const float grow = 6 * anim::ease_out(local) * scale, mid = side < 0 ? anim::kPi : 0;
        const Color color = faded(kAccent, 1 - anim::ease_in_out(local));
        for (const float extra : {10.0f, 20.0f}) {
            const float r = radius + extra * scale + grow;
            canvas.arc(x, y, r - 1.5f * scale, r + 1.5f * scale, mid - 0.45f, mid + 0.45f, color);
        }
    }
}

// One dot per knock, centred on `cx`. Each fills as its knock lands, and all fade
// out over the loop's last 0.4 s, so the loop starts where it ends.
void knock_pips(DrawList& canvas, float cx, float y, float t, int knocks) {
    const float shown = 1 - anim::ease_in_out((t - anim::kKnockLoop + 0.4f) / 0.4f);
    for (int i = 0; i < knocks; ++i) {
        const float x = cx + (i - (knocks - 1) / 2.0f) * 20, landed = t - anim::knock_time(i);
        canvas.arc(x, y, 4.5f, 6.5f, 0, 2 * anim::kPi, kHairline);
        const float r = landed >= 0 ? 5.5f * anim::ease_out_back(landed / 0.2f) : 0;
        if (r > 0.1f) canvas.circle(x, y, r, faded(kAccent, shown));
    }
}

// How far above a card's name the knock dots sit.
constexpr float kPipsAbove = 36;

} // namespace

// One knock kind on the shared knock timeline, fit into `box`. The layout is on
// a 340 by 240 grid, the same as the README's knock kind cards. `finger` swaps the
// controller in the headset scene for a hand.
void Panel::knock_scene(KnockKind kind, Rect box, float t, int knocks, bool finger) {
    const float s = std::min(box.w / 340, box.h / 240);
    const float ox = box.x + (box.w - 340 * s) / 2, oy = box.y + (box.h - 240 * s) / 2;
    const auto X = [&](float x) { return ox + x * s; };
    const auto Y = [&](float y) { return oy + y * s; };
    const float gap = anim::knock_motion(t, knocks);
    const auto played = anim::impact(t, knocks);
    // A counted calibration knock buzzes at once. An action buzzes after the 0.4 s wait: once after a double,
    // twice after a triple.
    const float action = anim::knock_time(knocks - 1) + (knocks == 1 ? 0.05f : 0.4f);
    const int buzzes = std::max(1, knocks - 1);
    const float shake = anim::buzz(t, action, buzzes) * s;
    // Arcs pulse beside each controller head that buzzes. A finger feels no buzz.
    const auto arcs = [&](float x, float y, float h, int side) {
        buzz_arcs(draw_, X(x), Y(y), head_radius(h) * s, side, t, action, buzzes, s);
    };
    if (kind == KnockKind::Together) {
        const float h = 150, cx = 170, cy = 105;
        const float offset = head_radius(h) * 0.95f + 30 * gap, tilt = 30 + 10 * gap;
        burst(draw_, X(cx), Y(cy), played, s);
        draw_sprite(draw_, sprites::kControllerLeft, X(cx - offset) + shake, Y(cy), h * s, -tilt);
        draw_sprite(draw_, sprites::kControllerRight, X(cx + offset) - shake, Y(cy), h * s, tilt);
        arcs(cx - offset, cy, h, -1);
        arcs(cx + offset, cy, h, 1);
    } else if (kind == KnockKind::Surface) {
        const float h = 150, cx = 170, table_y = 200, head_y = table_y - head_radius(h) * 0.95f - 45 * gap;
        draw_sprite(draw_, sprites::kControllerRight, X(cx) + shake, Y(head_y), h * s, 135 - 12 * gap);
        draw_.rounded_rect({X(cx - 130), Y(table_y), 260 * s, 16 * s}, 3 * s, kTable);
        burst(draw_, X(cx), Y(table_y), played, s, Rays::Sideways); // over the table
        arcs(cx, head_y, h, -1);
        arcs(cx, head_y, h, 1);
    } else {
        const float h = 130, cx = 170, cy = 120, hw = 160, hx = cx + 70, edge = hx - hw / 2;
        // A finger knocks higher up the headset's edge, so the hand sits where the controller does.
        const float kx = finger ? edge + 6 : edge, ky = finger ? cy - 22 : cy;
        burst(draw_, X(kx), Y(ky), played, s);
        draw_sprite(draw_, sprites::kHeadset, X(hx), Y(cy), hw / sprites::kHeadset.aspect * s, 0);
        if (finger) {
            // The finger points up at the headset's edge and pulls back along itself, so the knock is a
            // poke. A finger feels no buzz, so the hand does not shake. At height 88 the hand is a
            // little smaller than the controller.
            const float tilt = 20, a = tilt * anim::kPi / 180;
            draw_sprite(draw_, sprites::kHand, X(kx + 1 - 30 * gap * std::cos(a)),
                Y(ky + 30 * gap * std::sin(a)), 88 * s, tilt + 4 * gap);
        } else {
            const float head_x = edge - head_radius(h) * 0.95f - 30 * gap;
            draw_sprite(draw_, sprites::kControllerLeft, X(head_x) + shake, Y(cy), h * s, -30 - 8 * gap);
            arcs(head_x, cy, h, -1);
        }
    }
}

// A card with the knock kind's scene above its name.
// Titled with `title`, or the way's name when it is empty.
void Panel::knock_card(KnockKind kind, Rect box, float t, int knocks, bool finger, std::string title) {
    draw_.rounded_rect(box, kRadius, kSurface);
    knock_scene(kind, {box.x + 20, box.y + 40, box.w - 40, 340}, t, knocks, finger);
    if (title.empty()) title = kWayNames[way_of(kind, finger)];
    const float cx = box.x + box.w / 2, title_y = box.y + box.h - 60;
    if (knocks > 1) knock_pips(draw_, cx, title_y - kPipsAbove, t, knocks);
    draw_.text(bold_, title, cx, title_y, kBody, kText, Align::Center);
}

// The status card while a knock is awaited: a pulsing dot and "Listening".
void Panel::listening(Rect status) {
    draw_.rounded_rect(status, kRadius, kSurface);
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(clock()) * 2 * anim::kPi / 1.4f);
    const float cy = status.y + status.h / 2;
    draw_.circle(status.x + kInset + 34, cy, 14 + 6 * pulse, faded(kAccent, 0.5f + 0.5f * pulse));
    draw_.text(bold_, "Listening", status.x + 2 * kInset + 68, cy, kHeading, kText);
}

// The tour's Calibrate cards, each knocking twice on a loop. The two headset ways share the third column, a
// half card each. A press opens Learn. A way that is off is faded and takes no press.
void Panel::calibrate_cards(const PanelState& state, const TourView& tour) {
    const float t = static_cast<float>(std::fmod(clock(), anim::kKnockLoop));
    // One title size for all four cards, the largest up to 26 that fits the longest name.
    float size = 26;
    for (const char* name : kWayNames)
        while (size > 20 && draw_.measure(bold_, name, size) > 352 - 24) size -= 1;
    const float top = kTop, h = 504, half = (h - 24) / 2;
    const Rect cards[kWays] = {{kMargin, top, 352, h}, {kMargin + 384, top, 352, h},
        {kMargin + 768, top, 352, half}, {kMargin + 768, top + half + 24, 352, half}};
    for (int way = 0; way < kWays; ++way) {
        const Rect r = cards[way];
        const auto target = CalibrationTarget::of_way(way);
        const bool on = state.way_on(way);
        const bool done = on && tour.calibrated[way];
        draw_.rounded_rect(r, kRadius, on && hovered(r) ? kSurfaceHover : kSurface);
        knock_scene(target.kind, {r.x + 16, r.y + 16, r.w - 32, r.h - 100}, t, 2, target.finger);
        knock_pips(draw_, r.x + r.w / 2, r.y + r.h - 60 - kPipsAbove, t, 2);
        if (!on) draw_.rounded_rect(r, kRadius, faded(kSurface, 0.7f));
        const float cx = r.x + r.w / 2;
        draw_.text(bold_, kWayNames[way], cx, r.y + r.h - 60, size, on ? kText : kDim, Align::Center);
        draw_.text(regular_,
            !on ? "Off"
                : done ? "Calibrated"
                       : "Press to calibrate",
            cx, r.y + r.h - 24, 24, done ? kAccent : kDim, Align::Center);
        if (done) check_mark(r.x + r.w - 40, r.y + 40, 22, 1);
        if (on) targets_.push_back({r, std::nullopt, Screen::Learn, target});
    }
}

// The top of a calibration step: a Back or Cancel button when `label` is set, the title, and the step bars.
// Opened from the tour, the bars stay on the tour's Calibrate step, so two step counts never meet.
void Panel::calibration_header(const std::string& label, std::optional<PanelClick> click,
    std::optional<Screen> go_to, const std::string& title, int step, bool tour) {
    float x = kMargin;
    if (!label.empty()) {
        const float w = button_width(label);
        button({kMargin, kHeaderY - kButtonHeight / 2, w, kButtonHeight}, label, click, go_to);
        x += w + 32;
    }
    draw_.text(bold_, title, x, kHeaderY, kTitle, kText);
    if (tour)
        steps(static_cast<int>(TourView::Step::Calibrate) + 1, 6);
    else
        steps(step, 3);
}

// Step 1: how to knock for calibration, one knock at a time. Back returns to the tour when it opened this.
void Panel::learn_screen(const PanelState& state) {
    calibration_header("Back", std::nullopt, state.tour ? Screen::Home : Screen::Knocks, target_title(learn_),
        1, state.tour.has_value());
    const Rect box = kSceneBox;
    draw_.rounded_rect(box, kRadius, kSurface);
    knock_scene(learn_.kind, {box.x + 20, box.y + 50, box.w - 40, 400},
        static_cast<float>(std::fmod(clock(), 2.0)), 1, learn_.finger);

    const float x = box.x + box.w + 48, w = kWidth - kMargin - x;
    draw_.text(bold_, "Wait for the ring, then knock once", x, 190, kHeading, kText);
    float y = 250;
    // A finger feels no buzz from the controllers.
    for (const std::string& line :
        {std::string(kWayHow[learn_.card()]), std::string("Hold still while the ring fills"),
            std::string(learn_.finger ? "Do it 10 times" : "Do it 10 times, one buzz per knock"),
            std::string("Knock as hard as you normally would")}) {
        y = paragraph(regular_, line, x, y, kBody, kBodyLeading, w, 2, kDim);
        y += 14;
    }
    button({kWidth - kMargin - kActionWidth, kFooterY, kActionWidth, kActionHeight}, "Start",
        PanelClick{PanelCommand::Calibrate, learn_.kind, learn_.finger}, std::nullopt, Look::Primary);
    if (state.message_is_error)
        note(state.message, kError, x, kWidth - kMargin - kActionWidth - kInset, kFooterNoteY);
}

// Step 2: counts single knocks, with each one's strength.
void Panel::record_screen(const PanelState& state, const CalibrationView& view) {
    calibration_header("Cancel", PanelClick{PanelCommand::CancelCalibration, view.kind}, std::nullopt,
        "Recording", 2, state.tour.has_value());
    const Rect box = kSceneBox;
    knock_card(view.kind, box, static_cast<float>(std::fmod(clock(), 2.0)), 1, view.finger,
        target_title({view.kind, view.finger}));
    draw_.text(regular_, "Wait for the ring, then knock once", box.x + box.w / 2, box.y + box.h - 28, kDetail,
        kDim, Align::Center);

    const float x = box.x + box.w + 48;
    const int count = static_cast<int>(view.peaks.size());
    draw_.text(bold_, std::to_string(count) + " of " + std::to_string(view.wanted), x, 190, kDisplay, kText);
    draw_.text(regular_, std::to_string(view.seconds_left) + " s left", kWidth - kMargin, 190, kBody, kDim,
        Align::Right);

    // One bar per knock above its dot, by how fast the controller moved into it. A full bar is 2 m/s, a
    // little faster than the hardest recorded knocks. A finger knock has no approach, so its bar is its
    // peak, full at 20 m/s^2, about the hardest recorded finger knocks.
    const float since = static_cast<float>(clock() - view.counted_t);
    const float base = 470, tallest = 180, spacing = 64, r = 18;
    for (int i = 0; i < view.wanted; ++i) {
        const float cx = x + r + i * spacing;
        const bool latest = i == count - 1;
        if (i < count) {
            const float grow = latest ? anim::ease_out(since / 0.35f) : 1;
            const auto& values = view.finger ? view.peaks : view.speeds;
            const double value = i < static_cast<int>(values.size()) ? values[i] : 0;
            const double full = view.finger ? 20 : 2;
            const float h = std::max(8.0f, static_cast<float>(std::min(1.0, value / full)) * tallest * grow);
            draw_.rounded_rect({cx - 14, base - h, 28, h}, 8, kAccent);
            const float pop = latest ? anim::ease_out_back(since / 0.25f) : 1;
            draw_.circle(cx, base + 44, r * pop, kAccent);
            if (latest && since < 0.5f) {
                const float p = since / 0.5f;
                const float ring = r + 22 * anim::ease_out(p);
                draw_.arc(cx, base + 44, ring - 3, ring, 0, 7, faded(kAccent, 1 - p));
            }
        } else {
            draw_.rounded_rect({cx - 14, base - 8, 28, 8}, 4, kRaised);
            draw_.arc(cx, base + 44, r - 3, r, 0, 7, kRaisedHover);
        }
    }

    // Pacing: a ring fills while knocks cannot count yet. First for the get-ready
    // time after Start, then for a second after each counted knock.
    const bool getting_ready = count == 0;
    const float cy = 610,
                ready = getting_ready
        ? anim::clamp(static_cast<float>((clock() - view.started_t) / Calibrator::kGetReady))
        : anim::clamp(static_cast<float>((clock() - view.knocked_t) / Calibrator::kPace));
    draw_.arc(x + 26, cy, 20, 28, 0, 7, kRaised);
    if (ready < 1)
        draw_.arc(x + 26, cy, 20, 28, anim::kPi / 2 - ready * 2 * anim::kPi, anim::kPi / 2, kAccent);
    else
        draw_.circle(x + 26, cy, 28, kAccent);
    draw_.text(bold_,
        ready >= 1          ? "Knock"
            : getting_ready ? "Get ready"
                            : "Wait",
        x + 74, cy, kHeading, kText);

    // A knock that did not count gets a hint for a few seconds: too soon, too
    // light, or another way. The newest one shows. Hints coach rather than report a fault, so they are white.
    const double latest = std::max({view.too_soon_t, view.too_light_t, view.ignored ? view.ignored_t : -1.0});
    const float hint = static_cast<float>(clock() - latest);
    if (latest >= 0 && hint < 3) {
        const float shown =
            std::min(anim::ease_out(hint / 0.25f), 1 - anim::ease_in_out((hint - 2.5f) / 0.5f));
        const auto text = latest == view.too_soon_t ? std::string("Too soon: wait for the ring")
            : latest == view.too_light_t
            ? std::string("Too light: knock a little harder")
            : std::string("That looked like ") + kWayPhrases[way_of(*view.ignored, view.ignored_finger)];
        draw_.text(regular_, text, x, 670 + 8 * (1 - shown), kBody, faded(kText, shown));
    } else if (state.message_is_error) {
        message(state, 670);
    }
}

// The Try it screen without its status card and buttons, which differ before and after a save.
void Panel::try_layout(CalibrationTarget target, bool saved, bool tour) {
    // Once saved, Done is the only way out, so the header drops Cancel.
    calibration_header(saved ? "" : "Cancel", PanelClick{PanelCommand::CancelCalibration, target.kind},
        std::nullopt, "Try it", 3, tour);
    knock_card(target.kind, kSceneBox, static_cast<float>(std::fmod(clock(), anim::kKnockLoop)), 2, target.finger,
        target_title(target));
    const float x = kSceneBox.x + kSceneBox.w + 48;
    // Once saved, the heading and the Saved card come from saved_screen.
    if (saved) return;
    draw_.text(bold_, "Knock twice", x, 190, kHeading, kText);
    draw_.text(regular_, "Knock the way you normally would", x, 240, kBody, kDim);
    draw_.text(regular_, "Passthrough stays as it is", x, 280, kBody, kDim);
}

// Step 3: a double knock at the new thresholds, without switching passthrough.
void Panel::try_screen(const PanelState& state, const CalibrationView& view) {
    const CalibrationTarget target{view.kind, view.finger};
    try_layout(target, false, state.tour.has_value());
    const float x = kSceneBox.x + kSceneBox.w + 48;
    const Rect status{x, 368, kWidth - kMargin - x, 240};
    const float since = static_cast<float>(clock() - view.trial_t);
    // A failed save shows its reason under its title. Other errors, like a failed update check, wait for
    // Knocks.
    if (state.message_is_error && state.message.rfind("Calibration not saved: ", 0) == 0) {
        const auto split = state.message.find(": ");
        const std::string title = state.message.substr(0, split);
        const std::string detail = split == std::string::npos ? "" : state.message.substr(split + 2);
        draw_.rounded_rect(status, kRadius, kSurface);
        draw_.text(bold_, draw_.fit(bold_, title, kHeading, status.w - 2 * kInset), status.x + kInset,
            status.y + 70, kHeading, kError);
        paragraph(regular_, detail, status.x + kInset, status.y + 116, kDetail, kDetailLeading,
            status.w - 2 * kInset, 3, kDim);
    } else if (!view.trial_passed) {
        listening(status);
    } else if (*view.trial_passed) {
        draw_.rounded_rect(status, kRadius, kActive);
        const float cx = status.x + kInset + 34, cy = status.y + status.h / 2;
        check_mark(cx, cy, 34, anim::ease_out_back(since / 0.3f));
        draw_.text(bold_, "That worked", cx + 34 + kInset, cy - 22, kHeading, kText);
        draw_.text(regular_, "Save to keep this calibration", cx + 34 + kInset, cy + 24, kDetail, kText);
    } else {
        draw_.rounded_rect(status, kRadius, kSurface);
        const float shake = anim::buzz(since, 0, 2) * 2;
        draw_.text(bold_, "Not quite", status.x + kInset + shake, status.y + 70, kHeading, kError);
        float y = status.y + 124;
        y = paragraph(regular_, "Heard " + view.trial_heard, status.x + kInset, y, kDetail, kDetailLeading,
            status.w - 2 * kInset, 2, kDim);
        paragraph(regular_, "Try again or record again", status.x + kInset, y, kDetail, kDetailLeading,
            status.w - 2 * kInset, 2, kDim);
    }

    button({kMargin, kFooterY, kActionWidth, kActionHeight}, "Record again",
        PanelClick{PanelCommand::Calibrate, view.kind, view.finger}, std::nullopt);
    const bool passed = view.trial_passed.value_or(false);
    const Rect save{kWidth - kMargin - kActionWidth, kFooterY, kActionWidth, kActionHeight};
    button(save, "Save calibration", PanelClick{PanelCommand::SaveCalibration, view.kind}, std::nullopt,
        passed ? Look::Primary : Look::Off);
    // Save stays off until a knock twice passes.
    if (!passed)
        draw_.text(regular_, "Knock twice to save", save.x - kInset, save.y + save.h / 2, kDetail, kDim,
            Align::Right);
}

// Try it after a save: the same screen with a Saved card, and Done back to Knocks. A way that is off, or
// KnockThru off, would leave the new calibration unused, so the card says so.
void Panel::saved_screen(const PanelState& state) {
    try_layout(saved_, true, false);
    const float x = kSceneBox.x + kSceneBox.w + 48;
    const Rect status{x, 368, kWidth - kMargin - x, 240};
    const int way = saved_.card();
    const bool on = state.way_on(way);
    // KnockThru off comes first, since Home is the only place to fix it.
    std::string heading = "Knocks work as usual again";
    std::string note = "KnockThru now listens for knocks like the ones you tried";
    if (state.paused) {
        heading = "KnockThru is off";
        note = "Turn it on from Home to use knocks";
    } else if (!on) {
        heading = std::string(kWayNames[way]) + " is off";
        note = "Turn it on to use this calibration";
    }
    draw_.text(bold_, heading, x, 190, kHeading, kText);
    draw_.rounded_rect(status, kRadius, kActive);
    const float cx = status.x + kInset + 34, cy = status.y + status.h / 2;
    check_mark(cx, cy, 34, 1);
    draw_.text(bold_, "Saved", cx + 34 + kInset, cy - 22, kHeading, kText);
    paragraph(regular_, note, cx + 34 + kInset, cy + 24, kDetail, kDetailLeading, status.w - 140, 2, kText);
    const Rect done{kWidth - kMargin - kActionWidth, kFooterY, kActionWidth, kActionHeight};
    button(done, "Done", std::nullopt, Screen::Knocks, Look::Primary);
    // While KnockThru is off, Home is the fix, so Turn on (which turns on only the way) stays hidden.
    if (!state.paused && !on)
        button({done.x - kControlGap - kActionWidth, kFooterY, kActionWidth, kActionHeight}, "Turn on",
            PanelClick{PanelCommand::TurnOnKind, saved_.kind, saved_.finger}, std::nullopt);
}

} // namespace knockthru
