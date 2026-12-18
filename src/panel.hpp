#pragma once

#include "canvas.hpp"
#include "debug_view.hpp"
#include "knock_actions.hpp"
#include "knock_detector.hpp"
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
    int card() const { return finger ? 3 : static_cast<int>(kind); } // the kinds, then finger knocks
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
};

// The tour's knock steps really switch passthrough and style.
struct TourView {
    enum class Step { Welcome, Kinds, Calibrate, Double, Triple, Done };
    Step step = Step::Welcome;
    std::array<bool, 4> calibrated{}; // by CalibrationTarget::card(), before or during this tour
    double double_t = -1;
    double triple_t = -1;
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
};

// After an update, the new process shows success and the old one shows a failure.
struct UpdateNotice {
    bool failed = false;
    std::string text;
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
    std::string app_key, app_name; // the running game, empty when none
    // The name of the app in front, or its key when SteamVR gives no name.
    std::string game_name() const { return app_name.empty() ? app_key : app_name; }
    bool app_blocked = false;
    const DebugView* debug = nullptr; // what Advanced in Settings shows
    bool advanced_warning_off = false; // Advanced opens without its warning
    std::optional<CalibrationView> calibration;
    std::optional<TourView> tour;
    std::optional<CalibrationTarget> calibration_saved;
    std::string version;
    UpdateView update;
    float update_progress = 0;
    std::optional<UpdateNotice> update_notice; // covers every screen until OK
    std::vector<VersionNotes> whats_new; // since the version before an update, newest first
    std::string report_url; // the QR code's link
    bool report_full = false; // report_url is the headset's page, not the bare GitHub form
    std::string report_saved;
    std::string report_error;
    int recording_left = -1; // seconds
    int recording_knocks = 0;
    bool recorded = false;
    std::string message;
    bool message_is_error = false;
    bool santa_hat = false; // the logo wears a hat, from santa_hat_day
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
    SetKnockAction, // sets every kind at once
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
    KnockAction action = KnockAction::None;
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
    // True while Advanced is on screen, which stays so when the dashboard closes.
    bool debug_open() const { return screen_ == Screen::Debug || screen_ == Screen::RestoreDefaults; }
    // True during the 0.3 s rise of a new view, which wants every display frame.
    bool transitioning() const { return transitioning_; }

    // Hits the controls from the last render, row 0 at the top. Screen changes happen here.
    std::optional<PanelClick> click(float x, float y);

    // Fills a square canvas. The bar styles leave wider gaps, for the bar's small size.
    static void draw_icon(Canvas& canvas, IconStyle style = IconStyle::Tile, bool santa_hat = false);

    // The first version on each What's new page.
    std::vector<std::size_t> whats_new_pages(const std::vector<VersionNotes>& versions);
    // Empty when every note fits in two lines and every version fits on one page, else what does not fit.
    std::string whats_new_overflow(const std::vector<VersionNotes>& versions);

private:
    // What is on screen. Record, Try, and Tour mark the calibration phases and the tour for
    // transitions, and screen_ never holds them.
    enum class Screen {
        Main,
        Settings,
        Reset,
        Report,
        Pick,
        Learn,
        SkipTour,
        Record,
        Try,
        Tour,
        Actions,
        AdvancedWarning,
        Debug,
        RestoreDefaults,
        WhatsNew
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
    };

    Font bold_, regular_;
    Canvas canvas_, scratch_, background_;
    Screen screen_ = Screen::Main;
    CalibrationTarget learn_;
    DebugTab debug_tab_ = DebugTab::Live;
    bool debug_all_ = false; // the Tuning tab shows every detector number
    bool dont_remind_ = false; // the switch on the Advanced warning
    int whats_new_page_ = 0;
    bool saved_dismissed_ = false;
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
    std::map<int, Canvas> icons_;
    bool santa_hat_ = false; // what icons_ holds

    const Canvas& icon(int size);
    bool hovered(Rect rect) const;
    float paragraph(Font& font, const std::string& text, float x, float y, float size, float leading,
        float width, int max_lines, Color color);
    void back_header(const std::string& title, Screen back_to);
    void main_screen(const PanelState& state);
    bool calibrate_cards(const PanelState& state, float card_h, const TourView* tour);
    void pick_screen(const PanelState& state);
    void learn_screen(const PanelState& state);
    void record_screen(const PanelState& state, const CalibrationView& view);
    void try_screen(const PanelState& state, const CalibrationView& view);
    void tour_screen(const PanelState& state, const TourView& tour);
    void tour_knock_step(const PanelState& state, const TourView& tour);
    void tour_buttons(bool first, bool last, bool complete);
    Rect confirm_card(const std::string& title, const std::string& text, const std::string& cancel,
        Screen cancel_to, const std::string& confirm, std::optional<PanelClick> confirm_click,
        Screen confirm_to, bool danger, bool cancel_primary = false, float height = 390, int max_lines = 3);
    void steps(int current, int total);
    void check_mark(float cx, float cy, float radius, float pop, std::optional<Color> fill = std::nullopt);
    void knock_scene(KnockKind kind, Rect box, float t, int knocks, bool finger = false);
    void knock_card(
        KnockKind kind, Rect box, float t, int knocks, bool finger = false, std::string title = {});
    void listening(Rect status);
    void scrim();
    void settings_screen(const PanelState& state);
    void actions_screen(const PanelState& state);
    void action_list(Rect rect, const PanelState& state, int count);
    void update_control(const PanelState& state);
    void report_card(const PanelState& state);
    void advanced_warning();
    void update_card(const PanelState& state);
    std::vector<std::string> note_lines(const std::string& note, float width);
    float notes_height(const VersionNotes& version, float width);
    float bullets(const std::vector<std::string>& notes, float x, float y, float width);
    void whats_new_screen(const PanelState& state);
    void alert_mark(float cx, float cy, float scale, Color color);
    void progress_button(Rect rect, const std::string& label, float progress);
    void knocks_row(Rect rect, const PanelState& state);
    void passthrough_tile(Rect rect, const PanelState& state);
    void style_control(Rect rect, const PanelState& state);
    void switch_row(Rect rect, std::optional<PanelClick> click, bool on, const std::string& title,
        const std::string& detail, bool enabled, bool divider, bool small = false);
    float headset_group(Rect title, float row_h, const PanelState& state, bool details, bool enabled);
    void button_row(Rect rect, const std::string& title, const std::string& label,
        std::optional<PanelClick> click, std::optional<Screen> go_to, bool danger, bool divider = true);
    void button(Rect rect, const std::string& label, std::optional<PanelClick> click,
        std::optional<Screen> go_to, Look look = Look::Plain, float size = 28);
    std::vector<Rect> segments(Rect track, const std::vector<std::string>& names, std::optional<int> selected,
        float size, Color raised);
    float pill_width(const std::string& label, float padding);
    void debug_screen(const PanelState& state);
    void debug_live(const DebugView& view, Rect area);
    void debug_tuning(const DebugView& view, Rect area);
    void debug_stepper(Rect rect, const Tunable& tunable, int index);
    void debug_footer(const DebugView& view, Rect rect);
    void debug_status(const DebugView& view, Rect area);
    void debug_graph(Rect rect, const DebugView& view);
    void set_dots(float x, float cy, float radius, int filled);
    void list_card(Rect rect, int rows, float row_height = 80, float heading = 0);
    void list_row(
        Rect rect, const std::string& label, const std::string& detail, float reserve, bool hover_fill);
    void value_row(Rect rect, const std::string& label, const std::string& detail, const std::string& value,
        Color color);
    void feed_rows(Rect rect, const std::vector<FeedEntry>& entries);
    void switch_control(float right, float cy, bool on, bool enabled, float scale);
    void message(const PanelState& state, float y);
};

} // namespace knockthru
