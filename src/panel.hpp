#pragma once

#include "canvas.hpp"
#include "debug_view.hpp"
#include "draw_list.hpp"
#include "knock_actions.hpp"
#include "knock_detector.hpp"
#include "logo.hpp"
#include "update.hpp"

#include <array>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace knockthru {

// The app fills these in. Times are seconds on the clock render() gets, and -1 is "not yet".

// What a calibration is for: a knock kind, or with `finger`, finger knocks on the headset.
struct CalibrationTarget {
    KnockKind kind = KnockKind::Together;
    bool finger = false;
    int card() const { return way_of(kind, finger); }
    static CalibrationTarget of_way(int way) {
        return way < 3 ? CalibrationTarget{static_cast<KnockKind>(way)}
                       : CalibrationTarget{KnockKind::Headset, true};
    }
    bool operator==(const CalibrationTarget&) const = default;
};

struct CalibrationView {
    enum class Phase { Recording, Trying };
    KnockKind kind = KnockKind::Together;
    bool finger = false; // finger knocks on the headset, of kind Headset
    Phase phase = Phase::Recording;
    int wanted = 10, seconds_left = 0;
    std::vector<double> peaks, speeds; // counted knocks, oldest first: m/s^2 and m/s
    double started_t = -1;
    double counted_t = -1;
    double knocked_t = -1; // when the counted knock happened. The pacing ring runs from here.
    std::optional<KnockKind> ignored;
    bool ignored_finger = false;
    double ignored_t = -1;
    double too_light_t = -1;
    double too_soon_t = -1;
    std::optional<bool> trial_passed; // unset until the try step hears a sequence
    std::string trial_heard; // shown on a miss
    double trial_t = -1;
    bool operator==(const CalibrationView&) const = default;
};

// The tour's knock steps really switch passthrough and style.
struct TourView {
    enum class Step { Welcome, Kinds, Calibrate, Double, Triple, Done };
    Step step = Step::Welcome;
    std::array<bool, 4> calibrated{}; // by CalibrationTarget::card(), before or during this tour
    double double_t = -1;
    double triple_t = -1;
    bool operator==(const TourView&) const = default;
};

struct UpdateView {
    enum class Status {
        Idle,
        Checking,
        Current,
        Available,
        Installing,
        Installed,
        Restarting,
        Updated,
        Failed
    };
    Status status = Status::Idle;
    std::string latest; // the newest release. For Updated, the version before.
    std::string error;
    bool operator==(const UpdateView&) const = default;
};

// After an update, the new process shows success and the old one shows a failure.
struct UpdateNotice {
    bool failed = false;
    std::string text;
    bool operator==(const UpdateNotice&) const = default;
};

struct PanelState {
    std::optional<bool> room_view; // unset until the first debug port read
    std::string room_view_error;
    std::optional<bool> opaque; // unset without SteamVR
    bool busy = false; // a Room View change is in progress
    bool paused = false;
    bool sounds = true;
    std::array<bool, 3> enabled{true, true, true}; // per KnockKind
    bool finger = false; // finger knocks on the headset
    KnockActions knock_actions;
    int peek_seconds = 10;
    std::string app_key, app_name; // the running game, empty when none
    // The name of the app in front, or its key when SteamVR gives no name.
    std::string game_name() const { return app_name.empty() ? app_key : app_name; }
    bool app_blocked = false;
    const DebugView* debug = nullptr; // what Advanced shows
    bool advanced_warning_off = false; // Advanced opens without its warning
    std::optional<CalibrationView> calibration;
    std::optional<TourView> tour;
    std::optional<CalibrationTarget> calibration_saved;
    std::string version;
    UpdateView update;
    float update_progress = 0;
    std::optional<UpdateNotice> update_notice; // covers every screen until OK
    std::vector<VersionNotes> whats_new; // since the version before an update, newest first
    std::vector<VersionNotes>
        release_notes; // for Updates, newest first: a ready update's versions, then this one's whats-new.md
    std::array<bool, 4> calibrated{}; // by CalibrationTarget::card()
    std::array<bool, 4> tuned{}; // by card: a strength set by hand in config.json, and no calibration
    std::string report_url; // the QR code's link
    bool report_full = false; // report_url is the headset's page, not the bare GitHub form
    std::string report_saved;
    std::string report_error;
    int recording_left = -1; // seconds
    int recording_knocks = 0;
    bool recorded = false;
    std::string message;
    bool message_is_error = false;
    Logo logo = Logo::Automatic; // the choice in General
    bool santa_day = false; // from santa_hat_day. Automatic wears the hat then.

    bool way_on(int way) const { return way < 3 ? enabled[way] : finger; } // way is from way_of
    bool any_way_on() const { return enabled[0] || enabled[1] || enabled[2] || finger; }
    // Compares every field, so Panel can tell when a frame would repeat the last one.
    bool operator==(const PanelState&) const = default;
};

// True from December 20 to January 1, when the logo wears a Santa hat.
bool santa_hat_day(const std::tm& local);

enum class IconStyle {
    Tile, // on a dark rounded tile, for the app icon and the panel header
    BarWhite, // Steam's tint turns it grey
    BarColor,
};

enum class PanelCommand {
    RoomView,
    Style,
    Pause,
    Kind,
    TurnOnKind, // turns a kind on without toggling it off
    Finger, // finger knocks on the headset
    BlockApp,
    Calibrate,
    CancelCalibration,
    SaveCalibration,
    Navigate, // only changes the screen, like Back
    Sounds,
    StartTour,
    TourNext,
    TourBack,
    TourSkip, // also Done on the last step
    FactoryReset,
    CheckUpdate,
    InstallUpdate,
    RestartForUpdate,
    DismissUpdateNotice,
    ShowReport, // starts the page the QR code opens
    CloseReport,
    SaveReport, // to the home folder
    RecordKnocks,
    SetKnockAction, // for one way, or every way when PanelClick::way is -1
    SetLogo,
    TuneDown, // the detector number at PanelClick::tunable, one step
    TuneUp,
    UndoTuning,
    KeepTuning, // saves the tuned numbers
    RestoreDefaults, // every detector number back to its default
    HideAdvancedWarning, // "Don't remind me" was on when Advanced opened
    TestBuzz,
    TestClick,
};

struct PanelClick {
    PanelCommand command;
    KnockKind kind = KnockKind::Together; // for Kind, Calibrate, and TurnOnKind
    bool finger = false; // for Calibrate and TurnOnKind: finger knocks on the headset
    int count = 0; // for SetKnockAction
    int row = -1; // for SetKnockAction: an action_row value, or -1 for every row
    KnockAction action = KnockAction::None;
    Logo logo = Logo::Automatic; // for SetLogo
    int tunable = 0; // for TuneDown and TuneUp
};

// Draws the dashboard tab into an RGBA image.
class Panel {
public:
    static constexpr int kWidth = 1200, kHeight = 770;

    // `fonts` holds NotoSans-SemiBold.ttf and NotoSans-Regular.ttf.
    explicit Panel(const std::filesystem::path& fonts);

    // `hover` is the pointer position in panel pixels.
    const Canvas& render(
        const PanelState& state, std::optional<std::pair<float, float>> hover = std::nullopt, double now = 0);

    bool animating() const { return animating_; }
    // Changes whenever the image does. Cheaper than Canvas::hash, and the same for a repeated frame.
    std::uint64_t frame_hash() const { return frame_hash_; }
    // The rows that changed since the last call, as [top, bottom). Every render in between adds to them.
    std::pair<int, int> take_changed_rows();
    // True while Advanced is on screen, which stays so when the dashboard closes.
    bool debug_open() const { return screen_ == Screen::Debug || screen_ == Screen::RestoreDefaults; }
    // True during the 0.3 s rise of a new view, which wants every display frame.
    bool transitioning() const { return transitioning_; }

    // Hits the controls from the last render, row 0 at the top. Screen changes happen here.
    std::optional<PanelClick> click(float x, float y);

    // Fills a square canvas. The bar styles leave wider gaps, for the bar's small size.
    static void draw_icon(Canvas& canvas, IconStyle style = IconStyle::Tile, bool santa_hat = false);

    // The first version on each What's new page, in Updates.
    std::vector<std::size_t> whats_new_pages(const std::vector<VersionNotes>& versions);
    // Empty when every note fits in two lines and every version fits on one page, else what does not fit.
    std::string whats_new_overflow(const std::vector<VersionNotes>& versions);

private:
    // What is on screen. The first six are the sidebar's pages. The cards after them draw over a page.
    // Learn, SkipTour, and Saved fill the panel. Record, Try, and Tour mark the calibration phases and
    // the tour for transitions, and screen_ never holds them.
    enum class Screen {
        Home,
        Knocks,
        Actions,
        General,
        Updates,
        Debug,
        ActionList,
        LogoList,
        Reset,
        Report,
        AdvancedWarning,
        RestoreDefaults,
        Learn,
        SkipTour,
        Saved,
        Record,
        Try,
        Tour
    };
    enum class DebugTab { Live, Tuning, Status };
    // How a button looks. Danger has a red label, PrimaryDanger is filled red, and Off takes no clicks.
    enum class Look { Plain, Primary, Danger, PrimaryDanger, Off };
    struct Target {
        Rect rect;
        std::optional<PanelClick> click = {};
        std::optional<Screen> go_to = {};
        std::optional<CalibrationTarget> learn = {};
        std::optional<DebugTab> tab = {};
        std::optional<bool> all_settings = {};
        std::optional<bool> dont_remind = {};
        std::optional<int> page = {}; // on What's new
        std::optional<std::pair<int, int>> cell =
            {}; // an Actions cell: the action_row (-1 for every row), the count
        std::optional<int> debug_page = {}; // of All settings
    };

    Font bold_, regular_;
    DrawList draw_; // the frame's drawing, painted onto canvas_
    Canvas canvas_, risen_, background_; // risen_ holds canvas_ partway through its rise
    const Canvas* shown_ = &canvas_; // what the last render returned
    Screen screen_ = Screen::Home;
    Screen warning_from_ = Screen::Home; // the page under the Advanced warning
    CalibrationTarget learn_;
    CalibrationTarget saved_; // what the Saved screen shows
    int list_row_ = -1, list_count_ = 2; // the Actions cell the list sets
    DebugTab debug_tab_ = DebugTab::Live;
    float title_end_ = 0; // where the last page title ends, for header_note
    bool debug_all_ = false; // the Tuning tab shows every detector number
    int debug_page_ = 0; // of All settings
    bool dont_remind_ = false; // the switch on the Advanced warning
    int whats_new_page_ = 0;
    bool was_calibrating_ = false;
    bool was_touring_ = false;
    std::vector<Target> targets_;
    std::optional<std::pair<float, float>> hover_;
    double now_ = 0;
    bool animating_ = false;
    bool transitioning_ = false;
    std::optional<Screen> view_;
    std::optional<TourView::Step> tour_step_;
    double view_t_ = 0;
    std::map<std::pair<int, bool>, Canvas> icons_; // by size and Santa hat
    std::optional<Canvas> vr_view_, room_view_; // behind the tour's knock card, drawn on first use
    // What the last frame depended on. A frame that read no clock, from the same state and hover tests, with
    // no click since, is the same image.
    PanelState drawn_state_;
    std::vector<std::pair<Rect, bool>> hover_tests_; // each hovered() rectangle and its answer
    bool reads_clock_ = true, clicked_ = true;
    std::uint64_t frame_hash_ = 0;
    int changed_top_ = 0, changed_bottom_ = kHeight; // the first render changes every row

    const Canvas& icon(int size, bool santa_hat);
    static Screen page_of(Screen screen, Screen warning_from);
    bool hovered(Rect rect);
    // `now`, noting that this frame moves with the clock and cannot be repeated as it is.
    double clock() {
        reads_clock_ = true;
        return now_;
    }
    bool repeats(const PanelState& state, std::optional<std::pair<float, float>> hover) const;
    float paragraph(Font& font, const std::string& text, float x, float y, float size, float leading,
        float width, int max_lines, Color color);
    void calibration_header(const std::string& label, std::optional<PanelClick> click,
        std::optional<Screen> go_to, const std::string& title, int step, bool tour);
    void sidebar(const PanelState& state, Screen open);
    void glyph(Screen page, float x, float cy, Color color, Color behind);
    void field(Rect rect, Color fill);
    void row_text(
        Rect rect, const std::string& title, const std::string& detail, Color color, float indent = 24);
    void field_switch(Rect rect, PanelClick click, bool on, const std::string& title,
        const std::string& detail, Color fill);
    void field_button(Rect rect, const std::string& title, const std::string& label,
        std::optional<PanelClick> click, std::optional<Screen> go_to, Look look = Look::Plain);
    void picker(Rect rect, const std::string& value, bool dim);
    std::vector<Rect> list_card(const std::string& title, const std::vector<std::string>& items,
        std::optional<int> selected, std::optional<int> fallback, Screen close, float indent = 24,
        const std::vector<std::string>& details = {});
    void home_page(const PanelState& state);
    void knocks_page(const PanelState& state);
    void general_page(const PanelState& state);
    void updates_page(const PanelState& state);
    void page_message(const PanelState& state, std::optional<float> right = std::nullopt);
    void footer_note(const std::string& text);
    void note(const std::string& text, Color color, float x, float right, float cy);
    void header_note(const std::string& text, Color color, std::optional<float> right = std::nullopt);
    void calibrate_cards(const PanelState& state, const TourView& tour);
    void learn_screen(const PanelState& state);
    void saved_screen(const PanelState& state);
    void try_layout(CalibrationTarget target, bool saved, bool tour);
    void record_screen(const PanelState& state, const CalibrationView& view);
    void try_screen(const PanelState& state, const CalibrationView& view);
    void tour_screen(const PanelState& state, const TourView& tour);
    void tour_knock_step(const PanelState& state, const TourView& tour);
    void tour_buttons(bool first, bool last, Look next);
    Rect confirm_card(const std::string& title, const std::string& text, const std::string& cancel,
        Screen cancel_to, const std::string& confirm, std::optional<PanelClick> confirm_click,
        Screen confirm_to, bool danger, bool cancel_primary = false, int max_lines = 3, float extra = 0);
    void steps(int current, int total);
    void check_mark(float cx, float cy, float radius, float pop, std::optional<Color> fill = std::nullopt);
    void knock_scene(KnockKind kind, Rect box, float t, int knocks, bool finger = false, bool solid = false);
    void knock_card(KnockKind kind, Rect box, float t, int knocks, bool finger = false, bool result = false);
    void result_backdrop(Rect box, float t, int knocks);
    void listening(Rect status);
    void scrim();
    void actions_page(const PanelState& state);
    void action_list(const PanelState& state);
    void logo_list(const PanelState& state);
    void report_card(const PanelState& state);
    void advanced_warning();
    void update_card(const PanelState& state);
    std::vector<std::string> note_lines(const std::string& note, float width);
    float notes_height(const VersionNotes& version, float width);
    float bullets(const std::vector<std::string>& notes, float x, float y, float width);
    void whats_new(const PanelState& state);
    void alert_mark(float cx, float cy, float scale, Color color);
    void progress_button(Rect rect, const std::string& label, float progress);
    void passthrough_tile(Rect rect, const PanelState& state);
    void style_control(Rect rect, const PanelState& state);
    void chevron(float x, float cy, bool down);
    void button(Rect rect, const std::string& label, std::optional<PanelClick> click,
        std::optional<Screen> go_to, Look look = Look::Plain);
    float button_width(const std::string& label);
    void page_title(const std::string& title);
    void stepper(float right, float cy, const std::string& value, Color ink, int index);
    std::vector<Rect> segments(
        Rect track, const std::vector<std::string>& names, std::optional<int> selected, float size);
    void debug_screen(const PanelState& state);
    void debug_live(const DebugView& view);
    void debug_tuning(const DebugView& view);
    void tuning_row(Rect rect, const Tunable& tunable, int index, bool divider);
    void debug_footer(const DebugView& view, Rect rect);
    void debug_status(const DebugView& view);
    void debug_graph(Rect rect, const DebugView& view);
    void set_dots(float x, float cy, float radius, int filled);
    void feed_rows(Rect rect, const std::vector<FeedEntry>& entries);
    void switch_control(float right, float cy, bool on, bool enabled);
    void message(const PanelState& state, float y);
};

} // namespace knockthru
