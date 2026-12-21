#include "panel.hpp"
#include "panel_style.hpp"

#include <cmath>
#include <initializer_list>

namespace knockthru {

using namespace panel_style;

namespace {

// The names the action lists show.
std::string action_name(KnockAction action, const PanelState& state) {
    switch (action) {
    case KnockAction::Passthrough: return "Passthrough on or off";
    case KnockAction::Style: return "Translucent or opaque";
    case KnockAction::PerfGraph: return "Performance graph";
    case KnockAction::Dashboard: return "Dashboard";
    case KnockAction::Recenter: return "Recenter";
    case KnockAction::Peek: return "Peek for " + std::to_string(state.peek_seconds) + " s";
    case KnockAction::None: return "Do nothing";
    }
    return "";
}

} // namespace

// A sidebar icon on a 32 px grid, drawn with 2.5 px strokes that have round ends and joins. `behind` is the
// fill under it, which the hollow parts show.
void Panel::glyph(Screen page, float x, float cy, Color color, Color behind) {
    constexpr float w = 2.5f;
    const float top = cy - 16;
    const auto stroke = [&](std::initializer_list<Point> grid) {
        std::vector<Point> points;
        for (const auto& p : grid) points.push_back({x + p.x, top + p.y});
        for (std::size_t i = 0; i + 1 < points.size(); ++i) draw_.line(points[i], points[i + 1], w, color);
        for (const auto& p : points) draw_.circle(p.x, p.y, w / 2, color);
    };
    // An arc of radius r around (ax, ay) from angle -a to a, with round ends.
    const auto arc = [&](float ax, float ay, float r, float a) {
        draw_.arc(x + ax, top + ay, r - w / 2, r + w / 2, -a, a, color);
        for (const float end : {-a, a})
            draw_.circle(x + ax + r * std::cos(end), top + ay - r * std::sin(end), w / 2, color);
    };
    // A hollow circle or square: the outline in `color`, the inside in `behind`.
    const auto ring = [&](float rx, float ry, float r) {
        draw_.circle(x + rx, top + ry, r + w / 2, color);
        draw_.circle(x + rx, top + ry, r - w / 2, behind);
    };
    const auto square = [&](float sx, float sy) {
        draw_.rounded_rect({x + sx - w / 2, top + sy - w / 2, 9 + w, 9 + w}, 1 + w / 2, color);
        draw_.rounded_rect({x + sx + w / 2, top + sy + w / 2, 9 - w, 9 - w}, 0.5f, behind);
    };
    switch (page) {
    case Screen::Home:
        stroke({{5, 15}, {16, 6}, {27, 15}});
        stroke({{8, 13}, {8, 26}, {14, 26}, {14, 19}, {18, 19}, {18, 26}, {24, 26}, {24, 13}});
        break;
    case Screen::Knocks:
        ring(11, 16, 3);
        arc(11.71f, 16, 8, 0.848f);
        arc(12.69f, 16, 13, 0.876f);
        break;
    case Screen::Actions:
        for (const float sx : {5.0f, 18.0f})
            for (const float sy : {5.0f, 18.0f}) square(sx, sy);
        break;
    case Screen::General:
        for (const float y : {9.0f, 16.0f, 23.0f}) stroke({{5, y}, {27, y}});
        ring(11, 9, 3);
        ring(21, 16, 3);
        ring(14, 23, 3);
        break;
    case Screen::Updates:
        stroke({{16, 5}, {16, 20}});
        stroke({{9, 13}, {16, 20}, {23, 13}});
        stroke({{6, 27}, {26, 27}});
        break;
    default: stroke({{4, 17}, {10, 17}, {13, 9}, {18, 24}, {21, 17}, {28, 17}}); break;
    }
}

// The icon and name, then the pages in groups split by lines. The open page is lit, and Updates has a
// yellow dot while an update waits for its install or its restart.
void Panel::sidebar(const PanelState& state, Screen open) {
    // The lockup sits on the header line, its name lined up with the item names below.
    draw_.draw(icon(56, wears_santa_hat(state.logo, state.santa_day)), 40, static_cast<int>(kHeaderY - 28));
    draw_.text(bold_, "KnockThru", 108, kHeaderY, kHeading, kText);
    struct Item {
        const char* name;
        Screen page;
    };
    const std::optional<Item> items[] = {Item{"Home", Screen::Home}, std::nullopt,
        Item{"Knocks", Screen::Knocks}, Item{"Actions", Screen::Actions}, std::nullopt,
        Item{"General", Screen::General}, Item{"Updates", Screen::Updates}, std::nullopt,
        Item{"Advanced", Screen::Debug}};
    const bool waiting = state.update.status == UpdateView::Status::Available
        || state.update.status == UpdateView::Status::Installed;
    float y = kTop;
    for (const auto& item : items) {
        if (!item) {
            draw_.rounded_rect({56, y + 8, 184, 1.5f}, 0, kDivider);
            y += 16;
            continue;
        }
        // Items touch, so each one's fill is its whole press area.
        const Rect rect{40, y, 216, 76};
        const bool on = item->page == open;
        Color behind = kBackground;
        if (on)
            behind = kActive;
        else if (hovered(rect))
            behind = kSurfaceHover;
        if (behind != kBackground) draw_.rounded_rect(rect, kControlRadius, behind);
        const Color ink = on ? kText : kDim;
        glyph(item->page, 60, y + 38, ink, behind);
        draw_.text(bold_, item->name, 108, y + 38, kBody, ink);
        if (item->page == Screen::Updates && waiting) draw_.circle(232, y + 38, 9, kUpdate);
        Screen go_to = item->page;
        if (go_to == Screen::Debug && !on && !state.advanced_warning_off) go_to = Screen::AdvancedWarning;
        targets_.push_back({rect, std::nullopt, go_to});
        y += 76;
    }
    draw_.rounded_rect({276, 40, 1.5f, 690}, 0, kDivider);
}

// A sidebar page's title, on the header line beside the lockup.
void Panel::page_title(const std::string& title) {
    draw_.text(bold_, title, kPage, kHeaderY, kTitle, kText);
    title_end_ = kPage + draw_.measure(bold_, title, kTitle);
}

// A note of up to two lines from `x` to `right`, centred on `cy`.
void Panel::note(const std::string& text, Color color, float x, float right, float cy) {
    const auto lines = draw_.wrap(regular_, text, kDetail, right - x, 2);
    paragraph(regular_, text, x, cy - kDetailLeading / 2 * (lines.size() - 1), kDetail, kDetailLeading,
        right - x, 2, color);
}

// A note on the header line, between the page title and `right`.
void Panel::header_note(const std::string& text, Color color, std::optional<float> right) {
    note(text, color, title_end_ + 32, right.value_or(kPage + kPageWidth), kHeaderY);
}

void Panel::passthrough_tile(Rect rect, const PanelState& state) {
    const bool on = state.room_view.value_or(false);
    const bool broken = !state.room_view_error.empty();
    const bool hover = !state.busy && hovered(rect);
    draw_.rounded_rect(
        rect, kRadius, on ? (hover ? kAccentFillHover : kAccentFill) : (hover ? kRaisedHover : kRaised));
    const float x = rect.x + kInset, w = rect.w - 2 * kInset;
    draw_.text(bold_, "Passthrough", x, rect.y + 48, kHeading, kText);
    std::string value = on ? "On" : "Off";
    if (state.busy)
        value = "Switching";
    else if (broken)
        value = "Unavailable";
    else if (!state.room_view)
        value = "Checking";
    if (broken) {
        draw_.text(bold_, draw_.fit(bold_, value, kLarge, w), x, rect.y + 130, kLarge, kText);
        paragraph(
            regular_, state.room_view_error, x, rect.y + rect.h - 100, kDetail, kDetailLeading, w, 2, kText);
    } else {
        draw_.text(bold_, draw_.fit(bold_, value, kDisplay, w), x, rect.y + rect.h / 2 + 4, kDisplay, kText);
        // What a press does, once the state is known and not changing.
        if (state.room_view && !state.busy)
            draw_.text(regular_, on ? "Press to turn off" : "Press to turn on", x, rect.y + rect.h - 48,
                kDetail, on ? kText : kDim);
    }
    // While passthrough switches, the app ignores a press, so the tile takes none.
    if (!state.busy) targets_.push_back({rect, PanelClick{PanelCommand::RoomView}, std::nullopt});
}

// The Style card: its title, then one row per style with what it does. The chosen row has the selection fill
// and a check, like a list item.
void Panel::style_control(Rect rect, const PanelState& state) {
    field(rect, kSurface);
    draw_.text(bold_, "Style", rect.x + kInset, rect.y + 48, kHeading, kText);
    const char* names[2] = {"Translucent", "Opaque"};
    const char* details[2] = {"The room shows through your game", "You see only the room"};
    const float row_h = (rect.h - 96 - 8 - kRowGap) / 2;
    for (int i = 0; i < 2; ++i) {
        const Rect row{rect.x + 8, rect.y + 96 + i * (row_h + kRowGap), rect.w - 16, row_h};
        const bool on = state.opaque && *state.opaque == (i == 1);
        if (on)
            draw_.rounded_rect(row, kControlRadius, kActive);
        else if (state.opaque && hovered(row))
            draw_.rounded_rect(row, kControlRadius, kSurfaceHover);
        const float cy = row.y + row.h / 2, w = row.w - 16 - 64;
        draw_.text(bold_, names[i], row.x + kInset - 8, cy - 15, kBody, state.opaque ? kText : kDim);
        draw_.text(regular_, draw_.fit(regular_, details[i], kDetail, w), row.x + kInset - 8, cy + 19,
            kDetail, kDim);
        if (on) check_mark(row.x + row.w - 36, cy, 20, 1);
        if (state.opaque && !on) targets_.push_back({row, PanelClick{PanelCommand::Style}, std::nullopt});
    }
}

void Panel::home_page(const PanelState& state) {
    page_title("Home");
    // Two cards over two rows, down to the bottom margin.
    const float rows = kBottom - 2 * kRowHeight - kRowGap, card_h = rows - kGroupGap - kTop;
    const float card_w = (kPageWidth - kGroupGap) / 2;
    passthrough_tile({kPage, kTop, card_w, card_h}, state);
    style_control({kPage + card_w + kGroupGap, kTop, card_w, card_h}, state);
    // The KnockThru row is lit only while knocks can act: KnockThru on and at least one way on. On with
    // every way off, the row says why nothing happens.
    const bool any_way = state.any_way_on();
    field_switch({kPage, rows, kPageWidth, kRowHeight}, PanelClick{PanelCommand::Pause}, !state.paused,
        "KnockThru", !state.paused && !any_way ? "No knocks are on" : "",
        !state.paused && any_way ? kActive : kSurface);
    // The game row works while KnockThru is off, so a game can be set apart before turning knocks back on.
    const Rect game{kPage, rows + kRowHeight + kRowGap, kPageWidth, kRowHeight};
    if (state.app_key.empty()) {
        // Nothing to switch without a game, so the row is text only.
        field(game, kSurface);
        row_text(game, "No game running", "", kDim);
    } else
        field_switch(game, PanelClick{PanelCommand::BlockApp}, !state.app_blocked,
            "Knocks in " + state.game_name(), state.app_blocked ? "Off for this game only" : "", kSurface);
    // The tiles already show what worked, so Home only shows errors.
    if (state.message_is_error) page_message(state);
}

// A field per way: its picture, its name, where its strength comes from, a Calibrate button, and its switch.
void Panel::knocks_page(const PanelState& state) {
    page_title("Knocks");
    const float h = (kBottom - kTop - 3 * kRowGap) / 4;
    const bool enabled = !state.paused;
    for (int way = 0; way < kWays; ++way) {
        const Rect rect{kPage, kTop + way * (h + kRowGap), kPageWidth, h};
        const auto target = CalibrationTarget::of_way(way);
        const Rect calibrate{rect.x + rect.w - kInset - 80 - kInset - kButtonWidth,
            rect.y + (rect.h - kButtonHeight) / 2, kButtonWidth, kButtonHeight};
        field(rect, enabled && hovered(rect) && !hovered(calibrate) ? kSurfaceHover : kSurface);
        knock_scene(target.kind, {rect.x + kInset, rect.y + (h - 96) / 2, 160, 96}, 0, 2, target.finger);
        const char* strength = "Default";
        if (state.calibrated[way])
            strength = "Calibrated";
        else if (state.tuned[way])
            strength = "Manually tuned";
        row_text(rect, kWayNames[way], strength, enabled ? kText : kDim, 216);
        // The button's target goes first, so a press on it does not reach the row's switch.
        button(calibrate, "Calibrate", std::nullopt, Screen::Learn);
        targets_.back().learn = target;
        switch_control(rect.x + rect.w - 24, rect.y + rect.h / 2, state.way_on(way), enabled);
        if (enabled)
            targets_.push_back({rect,
                way < 3 ? PanelClick{PanelCommand::Kind, target.kind} : PanelClick{PanelCommand::Finger}});
    }
    // While KnockThru is off the switches go grey, so the page says why. An error takes the line first.
    if (state.message_is_error)
        page_message(state);
    else if (state.paused)
        header_note("KnockThru is off. Turn it on in Home", kDim);
}

// What each action row does on a knock twice and on a knock thrice. A press on a cell opens its list. Every
// knock sets all rows at once, and says Mixed while they differ.
void Panel::actions_page(const PanelState& state) {
    page_title("Actions");
    const float cells[2] = {kPage + kPageWidth - kInset - 2 * kPickerWidth - kControlGap,
        kPage + kPageWidth - kInset - kPickerWidth};
    for (std::size_t c = 0; c < kKnockCounts.size(); ++c) {
        const int count = kKnockCounts[c];
        const float x = cells[c] + 18, cy = kTop + 18;
        for (int i = 0; i < count; ++i) draw_.circle(x + 6 + i * 18, cy, 6, kText);
        draw_.text(bold_, std::string("Knock ") + count_word(count), x + count * 18 + 8, cy, kBody, kText);
    }
    const auto row = [&](int action_row, float y) {
        const int way = action_row < 0 ? -1 : way_of_row(action_row);
        const bool on = way < 0 || state.way_on(way);
        field({kPage, y, kPageWidth, kRowHeight}, kSurface);
        // A surface row names its hand. A way that is off is dim, and says where to turn it on.
        const bool hand = action_row == kLeftHandRow || action_row == kRightHandRow;
        std::string detail = hand ? kHandNames[action_row - kLeftHandRow] : "";
        if (!on) detail = hand ? detail + ", off in Knocks" : "Off in Knocks";
        const std::string name = way < 0 ? "Every knock" : kWayNames[way];
        row_text({kPage, y, kPageWidth, kRowHeight}, name, detail, on ? kText : kDim);
        for (std::size_t c = 0; c < kKnockCounts.size(); ++c) {
            const int count = kKnockCounts[c];
            const auto action = action_row < 0 ? state.knock_actions.shared(count)
                                               : std::optional(state.knock_actions.get(action_row, count));
            const Rect cell{cells[c], y + (kRowHeight - kButtonHeight) / 2, kPickerWidth, kButtonHeight};
            picker(cell, action ? action_name(*action, state) : "Mixed", !action || !on);
            targets_.push_back({cell, std::nullopt, Screen::ActionList});
            targets_.back().cell = std::make_pair(action_row, count);
        }
    };
    // Every knock, then a group gap, then the action rows, ending at kBottom.
    const float rows_height = kActionRows * kRowHeight + (kActionRows - 1) * kRowGap;
    const float first = kBottom - rows_height - kGroupGap - kRowHeight;
    row(-1, first);
    for (int action_row = 0; action_row < kActionRows; ++action_row)
        row(action_row, first + kRowHeight + kGroupGap + action_row * (kRowHeight + kRowGap));
    if (state.message_is_error) page_message(state);
}

// The list an Actions cell opens. A press sets that cell's way, or every way, and closes the list.
void Panel::action_list(const PanelState& state) {
    const auto current = list_row_ < 0 ? state.knock_actions.shared(list_count_)
                                       : std::optional(state.knock_actions.get(list_row_, list_count_));
    std::vector<std::string> names;
    std::optional<int> selected, fallback;
    for (std::size_t i = 0; i < kKnockActionList.size(); ++i) {
        const auto action = kKnockActionList[i];
        names.push_back(action_name(action, state));
        if (current == action) selected = static_cast<int>(i);
        if (action == KnockActions::default_for(list_count_)) fallback = static_cast<int>(i);
    }
    // The title names the row the list opened from.
    std::string row_name = "Every knock";
    if (list_row_ == kLeftHandRow || list_row_ == kRightHandRow)
        row_name = kHandTitles[list_row_ - kLeftHandRow];
    else if (list_row_ >= 0)
        row_name = kWayNames[way_of_row(list_row_)];
    const std::string title = row_name + (list_row_ < 0 ? ", " : ", knock ") + count_word(list_count_);
    const auto items = list_card(title, names, selected, fallback, Screen::Actions);
    for (std::size_t i = 0; i < items.size(); ++i) {
        PanelClick click{PanelCommand::SetKnockAction};
        click.row = list_row_;
        click.count = list_count_;
        click.action = kKnockActionList[i];
        targets_.push_back({items[i], click, Screen::Actions});
    }
}

// The logo choices, each with the icon it gives.
void Panel::logo_list(const PanelState& state) {
    std::vector<std::string> names, details;
    std::optional<int> selected;
    for (std::size_t i = 0; i < kLogoList.size(); ++i) {
        names.push_back(logo_name(kLogoList[i]));
        details.push_back(logo_detail(kLogoList[i]));
        if (kLogoList[i] == state.logo) selected = static_cast<int>(i);
    }
    const auto items = list_card("Logo", names, selected, 0, Screen::General, 88, details);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto logo = kLogoList[i];
        draw_.draw(icon(44, wears_santa_hat(logo, state.santa_day)), static_cast<int>(items[i].x + 20),
            static_cast<int>(items[i].y + items[i].h / 2 - 22));
        PanelClick click{PanelCommand::SetLogo};
        click.logo = logo;
        targets_.push_back({items[i], click, Screen::General});
    }
}

void Panel::general_page(const PanelState& state) {
    page_title("General");
    const float pitch = kRowHeight + kRowGap, group = kRowHeight + kGroupGap;
    float y = kTop;
    field_switch({kPage, y, kPageWidth, kRowHeight}, PanelClick{PanelCommand::Sounds}, state.sounds, "Sounds",
        "", kSurface);
    // The whole Logo row opens the list, like a cell on Actions.
    const Rect logo{kPage, y += pitch, kPageWidth, kRowHeight};
    field(logo, hovered(logo) ? kSurfaceHover : kSurface);
    row_text(logo, "Logo", "", kText);
    picker({logo.x + logo.w - kInset - kPickerWidth, logo.y + (logo.h - kButtonHeight) / 2, kPickerWidth,
               kButtonHeight},
        logo_name(state.logo), false);
    targets_.push_back({logo, std::nullopt, Screen::LogoList});
    field_button({kPage, y += group, kPageWidth, kRowHeight}, "Guided tour", "Replay",
        PanelClick{PanelCommand::StartTour}, std::nullopt);
    field_button({kPage, y += pitch, kPageWidth, kRowHeight}, "Something wrong?", "Report",
        PanelClick{PanelCommand::ShowReport}, Screen::Report);
    field_button({kPage, y += group, kPageWidth, kRowHeight}, "Factory reset", "Reset", std::nullopt,
        Screen::Reset, Look::Danger);
    if (state.message_is_error) page_message(state);
}

// The version and the update button in every state, then What's new.
void Panel::updates_page(const PanelState& state) {
    using Status = UpdateView::Status;
    const auto& update = state.update;
    std::string status = "Version " + state.version, label = "Check for updates";
    Look look = Look::Plain;
    std::optional<PanelClick> click = PanelClick{PanelCommand::CheckUpdate};
    switch (update.status) {
    case Status::Idle: break;
    case Status::Checking:
        label = "Checking";
        look = Look::Off;
        break;
    case Status::Current: status = "Version " + state.version + " is the latest"; break;
    case Status::Available:
        status = "Version " + update.latest + " is ready";
        label = "Install";
        look = Look::Primary;
        click = PanelClick{PanelCommand::InstallUpdate};
        break;
    case Status::Installing:
        status = "Version " + update.latest;
        label = "Installing " + std::to_string(std::lround(state.update_progress * 100)) + "%";
        break;
    case Status::Installed:
        status = "Version " + update.latest + " is installed";
        label = "Restart";
        look = Look::Primary; // the filled bar turns into the blue Restart button
        click = PanelClick{PanelCommand::RestartForUpdate};
        break;
    case Status::Restarting:
        status = "Version " + update.latest + " is installed";
        label = "Restarting";
        look = Look::Off;
        break;
    case Status::Updated: status = "Updated to version " + state.version; break;
    case Status::Failed:
        status = update.latest.empty() ? "Check failed" : "Install failed";
        label = "Try again";
        // A failed install retries the install, a failed check checks again.
        if (!update.latest.empty()) click = PanelClick{PanelCommand::InstallUpdate};
        break;
    }
    // The row keeps its height. A failure with a reason puts the reason under the title, in red.
    const std::string reason =
        update.status == Status::Failed && !update.error.empty() ? update.error : std::string();
    page_title("Updates");
    const float cy = kTop + kRowHeight / 2;
    field({kPage, kTop, kPageWidth, kRowHeight}, kSurface);
    const Rect rect{
        kPage + kPageWidth - kInset - kActionWidth, cy - kButtonHeight / 2, kActionWidth, kButtonHeight};
    // The yellow dot matches the one beside Updates in the sidebar.
    float x = kPage + kInset;
    if (update.status == Status::Available || update.status == Status::Installed) {
        draw_.circle(x + 9, cy, 9, kUpdate);
        x += 18 + 16;
    }
    const float text_w = rect.x - kInset - x;
    draw_.text(bold_, draw_.fit(bold_, status, kBody, text_w), x, reason.empty() ? cy : cy - 15, kBody,
        update.status == Status::Failed ? kError : kText);
    if (!reason.empty())
        draw_.text(regular_, draw_.fit(regular_, reason, kDetail, text_w), x, cy + 19, kDetail, kError);
    if (update.status == Status::Installing)
        progress_button(rect, label, state.update_progress);
    else
        button(rect, label, click, std::nullopt, look);
    whats_new(state);
}

} // namespace knockthru
