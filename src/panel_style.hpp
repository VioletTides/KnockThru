#pragma once

// Colors, sizes, and drawing helpers that the panel_*.cpp files share.
// Only the panel's own files include this.

#include "animation.hpp"
#include "canvas.hpp"

#include <cmath>
#include <cstdint>

namespace knockthru::panel_style {

inline constexpr Color kBackground{18, 20, 24, 248};
inline constexpr Color kSurface{28, 31, 37};
inline constexpr Color kSurfaceHover{36, 40, 47};
inline constexpr Color kRaised{44, 48, 57};
inline constexpr Color kRaisedHover{54, 59, 69};
inline constexpr Color kHairline{46, 50, 58};
// Divider lines draw at half alpha, so they stay faint on the page and on cards alike.
inline constexpr Color kDivider{kHairline.r, kHairline.g, kHairline.b, 128};
inline constexpr Color kStepperGap{
    kSurface.r, kSurface.g, kSurface.b, 128}; // between a stepper's ends and value
inline constexpr Color kText{236, 238, 241};
inline constexpr Color kDim{150, 156, 168};
inline constexpr Color kAccent{58, 145, 232};
// Cel shading on the sprites and the logo, as in scripts/cad_sprites.py.
inline constexpr Color kShade{178, 188, 206};
inline constexpr Color kShadeAccent{36, 104, 184};
inline constexpr Color kHighlight{255, 255, 255};
// Fills that carry white text: Primary buttons and the passthrough tile while on. kAccent under white text
// measures 2.8:1, and this fill measures 4.6:1 (4.1:1 on hover, for the large bold labels).
inline constexpr Color kAccentFill{36, 108, 190};
inline constexpr Color kAccentFillHover{40, 116, 200};
// Steam's alert yellow, from the mark on its Settings icon when a system update is ready.
inline constexpr Color kUpdate{255, 200, 44};
inline constexpr Color kKnobOff{196, 200, 208};
inline constexpr Color kError{240, 110, 100};
inline constexpr Color kErrorHover{248, 132, 122};
inline constexpr Color kOnError{40, 14, 12};
// Selection: the lit sidebar item, list item, segment, and Style row, and the KnockThru row while knocks act.
// It is a tint of the accent, so the passthrough tile keeps the full accent.
inline constexpr Color kActive{34, 62, 94};
inline constexpr Color kActiveHover{40, 72, 108};
// The headset trace on the debug graph, apart from the blue left trace, the yellow right trace, and errors.
inline constexpr Color kHeadsetTrace{185, 140, 255};

// Corners: containers (fields, cards, overlays) 16, controls inside them (buttons, pickers, list items,
// sidebar items, steppers) 12, small tags 8. A control's corner stays smaller than its container's. Switches
// are pills.
inline constexpr float kRadius = 16;
inline constexpr float kControlRadius = 12;
inline constexpr float kTagRadius = 8;
inline constexpr float kMargin = 40;

// Every screen's title is centred on kHeaderY, and its content starts at kTop.
inline constexpr float kHeaderY = 68, kTop = 128;
// Content runs to the bottom margin. Messages go on the header line, beside the page title.
inline constexpr float kBottom = 730;
inline constexpr float kPickerWidth = 262, kButtonWidth = 170;
inline constexpr float kControlGap = 12; // between controls side by side
// Buttons in rows and headers are kButtonHeight tall. Buttons along the bottom of a screen or card are
// kActionHeight tall and at least kActionWidth wide.
inline constexpr float kButtonHeight = 60, kActionHeight = 72, kActionWidth = 240;
// The top of the buttons along the bottom of a full screen, and the centre line of a note between them.
inline constexpr float kFooterY = 656, kFooterNoteY = kFooterY + kActionHeight / 2;
// The sidebar's pages fill the column right of it.
inline constexpr float kPage = 296, kPageWidth = 864;
// Rows in a group sit kRowGap apart, and groups kGroupGap apart. Content inside a field is inset kInset.
inline constexpr float kRowGap = 8, kGroupGap = 24, kInset = 24;
// Content inside a card that floats over the screen (dialogs, the report card), from its edge.
inline constexpr float kCardPad = 48;
// A row with a title and an optional detail line.
inline constexpr float kRowHeight = 84;
// The knock scene on the tour and calibration screens. Every step keeps it in the same place, and the footer
// buttons sit below it.
inline constexpr Rect kSceneBox{kMargin, kTop, 420, 500};

// Text sizes, in Canvas pixel heights. Semibold for titles, headings, row titles, and buttons.
inline constexpr float kDisplay = 96; // the passthrough state, the recording count
inline constexpr float kLarge = 56; // a result: the Live verdict, Unavailable on the passthrough tile
inline constexpr float kHero = 48; // a centred welcome or finish
inline constexpr float kTitle = 38; // screen and dialog titles
inline constexpr float kHeading = 32; // section headings, tile titles, status cards, the wordmark
inline constexpr float kBody = 28; // row titles, buttons, the sidebar, paragraphs
inline constexpr float kDetail = 24; // detail lines, values, captions, errors
// Line spacing for text that wraps, by size.
inline constexpr float kHeadingLeading = 44, kBodyLeading = 40, kDetailLeading = 32;

// The 4 ways to knock, in CalibrationTarget::card() and way_of order, and how to do each once.
inline constexpr const char* kWayNames[4] = {
    "Controllers together", "Controller on a surface", "Controller on the headset", "Finger on the headset"};
inline constexpr const char* kWayHow[4] = {"Knock the controllers together",
    "Knock one controller on a surface, like your leg", "Knock on the side of the headset with a controller",
    "Knock on the side with a finger or knuckle"};
// The two surface rows on Actions, left first: the hand under the row's name, and the row in a list title,
// where the way's name and the hand together do not fit.
inline constexpr const char* kHandNames[2] = {"Left hand", "Right hand"};
inline constexpr const char* kHandTitles[2] = {"Left hand on a surface", "Right hand on a surface"};
// Each way's name to use inside a sentence, as in "That looked like a controller on a surface".
inline constexpr const char* kWayPhrases[4] = {"controllers together", "a controller on a surface",
    "a controller on the headset", "a finger on the headset"};

inline Color faded(Color color, float alpha) {
    return {color.r, color.g, color.b, static_cast<std::uint8_t>(std::lround(color.a * anim::clamp(alpha)))};
}

} // namespace knockthru::panel_style
