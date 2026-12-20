#include "panel.hpp"
#include "panel_style.hpp"

#include <qrcodegen.hpp>

#include <algorithm>
#include <cmath>

namespace knockthru {

using namespace panel_style;

namespace {

// Draws `text` as a QR code on white with a 4-module quiet zone, in whole pixels per module.
void draw_qr(Canvas& canvas, Rect white, const std::string& text) {
    canvas.rounded_rect(white, kRadius, {255, 255, 255});
    if (text.empty()) return;
    const auto qr = qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int size = qr.getSize(), module = static_cast<int>(white.w) / (size + 8);
    const float origin_x = std::floor(white.x + (white.w - module * size) / 2);
    const float origin_y = std::floor(white.y + (white.h - module * size) / 2);
    // Each run of dark modules in a row is one rectangle, so no seams show between them.
    // Radius 0.5 fills solid. Radius 0 gives every pixel half coverage in rounded_rect.
    for (int my = 0; my < size; ++my) {
        for (int mx = 0; mx < size;) {
            if (!qr.getModule(mx, my)) {
                ++mx;
                continue;
            }
            int end = mx;
            while (end < size && qr.getModule(end, my)) ++end;
            canvas.rounded_rect({origin_x + mx * module, origin_y + my * module,
                                    static_cast<float>((end - mx) * module), static_cast<float>(module)},
                0.5f, {0, 0, 0});
            mx = end;
        }
    }
}

} // namespace

// Clears the targets and dims the screen below a card, so only the card responds.
void Panel::scrim() {
    targets_.clear();
    canvas_.rounded_rect({0, 0, kWidth, kHeight}, 28, {0, 0, 0, 215});
}

// The report card over General. A phone held to a lens scans the QR code and
// opens a page the headset serves, which copies the full report and opens the
// GitHub form. Without a network, the code opens the form directly, and Save to
// headset writes the report to a file for the person to attach.
void Panel::report_card(const PanelState& state) {
    scrim();
    const Rect card{80, 60, kWidth - 160, 650};
    canvas_.rounded_rect(card, kRadius, kSurface);
    const float box = 380, x = card.x + kCardPad, text_w = card.w - 2 * kCardPad - box - 40;
    canvas_.text(bold_, "Report a problem", x, card.y + 72, kTitle, kText);

    // Each step has a dim detail line when it needs one: online, how to scan, and offline, why to save.
    struct Step {
        const char* text;
        const char* detail;
    };
    const auto steps = state.report_full
        ? std::array<Step, 3>{Step{"Scan this code with your phone",
                                  "Hold it up to a lens, on the Frame's Wi-Fi"},
              Step{"Press Copy report and open GitHub", ""},
              Step{"Paste, say what went wrong, and press Create", ""}}
        : std::array<Step, 3>{Step{"Scan this code with your phone", ""},
              Step{"Sign in to GitHub and say what went wrong", ""},
              Step{"Attach the saved report, then press Create",
                  "The Frame is offline: save the report below"}};
    float y = card.y + 150;
    for (int i = 0; i < 3; ++i) {
        canvas_.circle(x + 22, y, 22, kAccentFill);
        canvas_.text(bold_, std::to_string(i + 1), x + 22, y, kDetail, kText, Align::Center);
        y = paragraph(regular_, steps[i].text, x + 64, y, kBody, kBodyLeading, text_w - 64, 2, kText);
        if (*steps[i].detail)
            y = paragraph(
                regular_, steps[i].detail, x + 64, y - 6, kDetail, kDetailLeading, text_w - 64, 2, kDim);
        y += 36;
    }

    // Knock problems need the motion itself, so the report can carry a recording.
    const Rect record{x, card.y + 420, kActionWidth, kButtonHeight};
    const bool recording = state.recording_left >= 0;
    std::string record_label = state.recorded ? "Record again" : "Record knocks";
    if (recording) record_label = "Recording " + std::to_string(state.recording_left) + " s";
    button(record, record_label, PanelClick{PanelCommand::RecordKnocks}, std::nullopt,
        recording ? Look::Off : Look::Plain);
    std::string record_note = "Knocks missed or wrong? Record 20 s";
    if (recording)
        record_note =
            "Knock the way that goes wrong. Heard " + std::to_string(state.recording_knocks) + " so far";
    else if (state.recorded)
        record_note = state.report_full ? "Recording added to the report file your phone gets"
                                        : "Recording saved as knockthru-knocks.csv.gz";
    // Both notes start at the same x, right of the button they explain.
    const float note_x = x + kActionWidth + kInset;
    note(record_note, kDim, note_x, x + text_w, record.y + record.h / 2);

    draw_qr(canvas_, {card.x + card.w - kCardPad - box, card.y + kCardPad, box, box}, state.report_url);

    // Without a phone, the file is the way to get the full report into an issue.
    const float by = card.y + card.h - kCardPad - kActionHeight;
    const bool saved = !state.report_saved.empty();
    // Offline, the hint above already points here.
    std::string save_note = state.report_full ? "No phone? Save it and attach it to an issue" : "";
    if (saved) save_note = "Saved as knockthru-report.txt in your home folder";
    if (!state.report_error.empty()) save_note = "Not saved: " + state.report_error;
    const Rect done{card.x + card.w - kCardPad - kActionWidth, by, kActionWidth, kActionHeight};
    if (!save_note.empty())
        note(save_note, state.report_error.empty() ? kDim : kError, note_x, done.x - kInset,
            by + kActionHeight / 2);
    const Rect save{x, by, kActionWidth, kActionHeight};
    if (saved) {
        // A disabled button that says why: the check mark and its label are drawn here, centered together.
        canvas_.rounded_rect(save, kControlRadius, kSurfaceHover);
        const float r = 16, gap = 14, label_w = canvas_.measure(bold_, "Saved", kBody);
        const float left = save.x + (save.w - (2 * r + gap + label_w)) / 2, cy = save.y + save.h / 2;
        check_mark(left + r, cy, r, 1, kDim);
        canvas_.text(bold_, "Saved", left + 2 * r + gap, cy, kBody, kDim);
    } else {
        button(save, "Save to headset", PanelClick{PanelCommand::SaveReport}, std::nullopt);
    }
    button(done, "Done", PanelClick{PanelCommand::CloseReport}, Screen::General, Look::Primary);
}

// A confirm card over the screen below it, centred at y 385. It grows with its text, like update_card, plus
// `extra` for rows a caller adds above the buttons. Only its two buttons respond. Returns the card, so a
// caller can add to it.
Rect Panel::confirm_card(const std::string& title, const std::string& text, const std::string& cancel,
    Screen cancel_to, const std::string& confirm, std::optional<PanelClick> confirm_click, Screen confirm_to,
    bool danger, bool cancel_primary, int max_lines, float extra) {
    scrim();
    const float w = kWidth - 440;
    const auto lines = canvas_.wrap(regular_, text, kBody, w - 2 * kCardPad, max_lines);
    const float h = 290 + kBodyLeading * static_cast<float>(lines.size()) + extra;
    const Rect card{220, 385 - h / 2, w, h};
    canvas_.rounded_rect(card, kRadius, kSurface);
    canvas_.text(bold_, title, card.x + kCardPad, card.y + 72, kTitle, kText);
    paragraph(regular_, text, card.x + kCardPad, card.y + 140, kBody, kBodyLeading, card.w - 2 * kCardPad,
        max_lines, kText);
    const float by = card.y + card.h - kCardPad - kActionHeight;
    Look cancel_look = Look::Plain, confirm_look = danger ? Look::PrimaryDanger : Look::Primary;
    if (cancel_primary) {
        cancel_look = Look::Primary;
        confirm_look = danger ? Look::Danger : Look::Plain;
    }
    button(
        {card.x + kCardPad, by, kActionWidth, kActionHeight}, cancel, std::nullopt, cancel_to, cancel_look);
    button({card.x + card.w - kCardPad - kActionWidth, by, kActionWidth, kActionHeight}, confirm,
        confirm_click, confirm_to, confirm_look);
    return card;
}

// The warning before Advanced opens. Its switch stops it from showing again once Open is pressed.
void Panel::advanced_warning() {
    const auto open = dont_remind_ ? std::optional<PanelClick>(PanelClick{PanelCommand::HideAdvancedWarning})
                                   : std::nullopt;
    const Rect card = confirm_card("Advanced settings",
        "These change how KnockThru hears knocks. Wrong values can stop knocks from working. Restore "
        "defaults in Tuning puts them back. Use them at your own risk.",
        "Cancel", warning_from_, "Open", open, Screen::Debug, false, true, 4, kGroupGap + kActionHeight);
    const float cy = card.y + card.h - kCardPad - kActionHeight - 50 - kActionHeight / 2;
    const Rect remind{card.x + kInset, cy - kActionHeight / 2, card.w - 2 * kInset, kActionHeight};
    if (hovered(remind)) canvas_.rounded_rect(remind, kControlRadius, kSurfaceHover);
    canvas_.text(bold_, "Don't remind me", card.x + kCardPad, cy, kBody, kText);
    switch_control(card.x + card.w - kCardPad, cy, dont_remind_, true, 1);
    targets_.push_back({remind});
    targets_.back().dont_remind = !dont_remind_;
}

namespace {

// Notes on the update card and on Updates.
constexpr float kNoteSize = 28, kNoteLeading = 40, kNoteIndent = 36;
// A version on Updates: its number, its notes, then a gap.
constexpr float kVersionHead = 40, kVersionGap = 16;
// The notes field on Updates, and the width of its notes. Above it, the What's new heading row is as tall as
// a button, kGroupGap under the status row and kRowGap over the notes it belongs to.
constexpr float kListTop = kTop + kRowHeight + kGroupGap + kButtonHeight + kRowGap,
                kListHeight = kBottom - kListTop, kListPad = 16;
constexpr float kListNoteWidth = kPageWidth - 88;

} // namespace

std::vector<std::string> Panel::note_lines(const std::string& note, float width) {
    return canvas_.wrap(regular_, note, kNoteSize, width, 99);
}

float Panel::notes_height(const VersionNotes& version, float width) {
    float lines = 0;
    for (const auto& note : version.notes) lines += note_lines(note, width).size();
    return lines * kNoteLeading;
}

// A dot and up to two lines for each note, from the first line's middle at `y`. Returns the y after them.
float Panel::bullets(const std::vector<std::string>& notes, float x, float y, float width) {
    for (const auto& note : notes) {
        canvas_.circle(x + 8, y, 4, kText);
        y = paragraph(regular_, note, x + kNoteIndent, y, kNoteSize, kNoteLeading, width, 2, kText);
    }
    return y;
}

std::vector<std::size_t> Panel::whats_new_pages(const std::vector<VersionNotes>& versions) {
    const float room = kListHeight - 2 * kListPad;
    std::vector<std::size_t> starts;
    float used = room;
    for (std::size_t i = 0; i < versions.size(); ++i) {
        const float h = kVersionHead + notes_height(versions[i], kListNoteWidth) + kVersionGap;
        if (used + h > room) {
            starts.push_back(i);
            used = 0;
        }
        used += h;
    }
    return starts;
}

std::string Panel::whats_new_overflow(const std::vector<VersionNotes>& versions) {
    for (const auto& version : versions) {
        for (const auto& note : version.notes) {
            const auto lines = note_lines(note, kListNoteWidth);
            const bool wide = std::any_of(lines.begin(), lines.end(), [&](const auto& line) {
                return canvas_.measure(regular_, line, kNoteSize) > kListNoteWidth;
            });
            if (lines.size() > 2 || wide)
                return version.version + " has a note longer than two lines: " + note;
        }
        if (kVersionHead + notes_height(version, kListNoteWidth) + kVersionGap > kListHeight - 2 * kListPad)
            return version.version + " does not fit on one page";
    }
    return "";
}

// The update result over the screen below it. After an update, one version whose notes fit shows them
// here, and anything more gets a What's new button.
void Panel::update_card(const PanelState& state) {
    const auto& notice = *state.update_notice;
    scrim();
    const float w = kWidth - 440, note_width = w - 2 * kCardPad - kNoteIndent;
    const auto lines = canvas_.wrap(regular_, notice.text, kBody, w - 2 * kCardPad, 3);
    const auto& versions = notice.failed ? std::vector<VersionNotes>{} : state.whats_new;
    bool inline_notes = versions.size() == 1;
    float note_count = 0;
    if (inline_notes) {
        for (const auto& note : versions[0].notes) {
            const auto n = note_lines(note, note_width).size();
            inline_notes = inline_notes && n <= 2;
            note_count += n;
        }
        inline_notes = inline_notes && note_count <= 5;
    }
    // The card grows with the text, from one to three lines, and with the notes.
    const float notes_h = inline_notes ? 16 + kNoteLeading * note_count : 0;
    const float h = 290 + kBodyLeading * static_cast<float>(lines.size()) + notes_h;
    const Rect card{220, (kHeight - h) / 2, w, h};
    canvas_.rounded_rect(card, kRadius, kSurface);
    const float cx = card.x + kCardPad + 30, cy = card.y + 78;
    if (notice.failed) {
        canvas_.circle(cx, cy, 30, kError);
        alert_mark(cx, cy, 1.6f, kOnError);
    } else {
        check_mark(cx, cy, 30, 1);
    }
    canvas_.text(bold_, notice.failed ? "Update failed" : "KnockThru updated", cx + 52, cy, kTitle, kText);
    float y = card.y + 156;
    for (const auto& line : lines) {
        canvas_.text(regular_, line, card.x + kCardPad, y, kBody, kText);
        y += kBodyLeading;
    }
    if (inline_notes) bullets(versions[0].notes, card.x + kCardPad, y + 16, note_width);
    const float by = card.y + card.h - kCardPad - kActionHeight;
    const PanelClick dismiss{PanelCommand::DismissUpdateNotice};
    button({card.x + card.w - kCardPad - kActionWidth, by, kActionWidth, kActionHeight}, "OK", dismiss,
        std::nullopt, Look::Primary);
    if (!versions.empty() && !inline_notes)
        button({card.x + card.w - kCardPad - 2 * kActionWidth - kControlGap, by, kActionWidth, kActionHeight},
            "What's new", dismiss, Screen::Updates);
}

// Every version's notes on Updates, a page at a time, newest first.
void Panel::whats_new(const PanelState& state) {
    const auto& versions = state.release_notes;
    if (versions.empty()) return;
    const auto starts = whats_new_pages(versions);
    const int pages = static_cast<int>(starts.size());
    whats_new_page_ = std::clamp(whats_new_page_, 0, pages - 1);
    const float heading_y = kListTop - kRowGap - kButtonHeight / 2;
    canvas_.text(bold_, "What's new", kPage, heading_y, kHeading, kText);
    if (pages > 1) {
        const float right = kPage + kPageWidth;
        const Rect older{right - kButtonWidth, heading_y - kButtonHeight / 2, kButtonWidth, kButtonHeight},
            newer{older.x - kControlGap - kButtonWidth, older.y, kButtonWidth, kButtonHeight};
        const bool first = whats_new_page_ == 0, last = whats_new_page_ == pages - 1;
        button(newer, "Newer", std::nullopt, std::nullopt, first ? Look::Off : Look::Plain);
        if (!first) targets_.back().page = whats_new_page_ - 1;
        button(older, "Older", std::nullopt, std::nullopt, last ? Look::Off : Look::Plain);
        if (!last) targets_.back().page = whats_new_page_ + 1;
        canvas_.text(regular_, std::to_string(whats_new_page_ + 1) + " of " + std::to_string(pages),
            newer.x - kInset, heading_y, kDetail, kDim, Align::Right);
    }
    const std::size_t begin = starts[whats_new_page_];
    const std::size_t end = whats_new_page_ + 1 < pages ? starts[whats_new_page_ + 1] : versions.size();
    const float top = kListTop, x = kPage + kInset;
    float bottom = top + kListPad;
    for (std::size_t i = begin; i < end; ++i)
        bottom += kVersionHead + notes_height(versions[i], kListNoteWidth) + kVersionGap;
    field({kPage, top, kPageWidth, bottom + kListPad - kVersionGap - top}, kSurface);
    float y = top + kListPad;
    for (std::size_t i = begin; i < end; ++i) {
        if (i != begin)
            canvas_.rounded_rect({x, y - kVersionGap / 2, kPageWidth - 2 * kInset, 1.5f}, 0, kHairline);
        canvas_.text(bold_, versions[i].version, x, y + 18, kBody, kText);
        // A tag beside a version newer than this one, and beside this one when a newer version is listed.
        const float tag_x = x + canvas_.measure(bold_, versions[i].version, kBody) + 16;
        if (compare_versions(versions[i].version, state.version) > 0) {
            const bool installed = state.update.status == UpdateView::Status::Installed
                || state.update.status == UpdateView::Status::Restarting;
            canvas_.text(regular_, installed ? "Needs a restart" : "Not installed yet", tag_x, y + 18,
                kDetail, kUpdate);
        } else if (versions[i].version == state.version
            && compare_versions(versions[0].version, state.version) > 0)
            canvas_.text(regular_, "Installed", tag_x, y + 18, kDetail, kDim);
        y = bullets(versions[i].notes, x, y + kVersionHead + kNoteLeading / 2, kListNoteWidth)
            - kNoteLeading / 2 + kVersionGap;
    }
}

} // namespace knockthru
