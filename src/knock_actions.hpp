#pragma once

#include "knock_detector.hpp"

#include <array>
#include <optional>
#include <string>

namespace knockthru {

// Peek turns passthrough on for `peek_seconds`, then off again.
enum class KnockAction { Passthrough, Style, PerfGraph, Dashboard, Recenter, Peek, None };
constexpr std::array<KnockAction, 7> kKnockActionList{KnockAction::Passthrough, KnockAction::Style,
    KnockAction::PerfGraph, KnockAction::Dashboard, KnockAction::Recenter, KnockAction::Peek,
    KnockAction::None};

// The knock counts a person can give an action to: twice and thrice.
constexpr std::array<int, 2> kKnockCounts{2, 3};

// The name in config.json: passthrough, style, perf_graph, dashboard, recenter, peek, or none.
const char* to_string(KnockAction action);
std::optional<KnockAction> parse_knock_action(const std::string& name);

// "twice" for 2 and "thrice" for 3, for the panel. The detector reports no other count.
const char* count_word(int count);

// The 4 ways to knock: the 3 kinds, then a finger on the headset.
constexpr int kWays = 4;
inline int way_of(KnockKind kind, bool finger) { return finger ? 3 : static_cast<int>(kind); }

// The 5 rows of actions: the ways in order, with a row for each hand on a surface.
constexpr int kActionRows = 5, kLeftHandRow = 1, kRightHandRow = 2;
// `source` is the knock's Device as int, which tells the hands apart on a surface.
inline int action_row(KnockKind kind, bool finger, int source = -1) {
    const int way = way_of(kind, finger);
    if (way > 1) return way + 1;
    return way == 1 && source == static_cast<int>(Device::Right) ? kRightHandRow : way;
}
inline int way_of_row(int row) { return row < 2 ? row : row - 1; }
// The name in config.json.
constexpr std::array<const char*, kActionRows> kActionRowNames{
    "together", "surface_left", "surface_right", "headset", "finger"};

// The action for each way and count. Defaults: twice switches passthrough, thrice switches the style.
class KnockActions {
public:
    // `count` is one of kKnockCounts.
    static KnockAction default_for(int count);

    // A count outside kKnockCounts gives None. `finger` means a finger on the headset, of kind Headset.
    // `source` is as in action_row.
    KnockAction get(KnockKind kind, int count, bool finger = false, int source = -1) const;
    // Sets both hands for a surface knock.
    void set(KnockKind kind, int count, KnockAction action, bool finger = false);
    // `row` is from action_row.
    KnockAction get(int row, int count) const;
    void set(int row, int count, KnockAction action);
    void set_all(int count, KnockAction action);
    // The action every way shares for `count`, or nothing when they differ.
    std::optional<KnockAction> shared(int count) const;
    bool is_default() const;

    bool operator==(const KnockActions& other) const { return table_ == other.table_; }

private:
    using Row = std::array<KnockAction, 2>; // for twice and thrice
    static constexpr Row kDefaults{KnockAction::Passthrough, KnockAction::Style};
    std::array<Row, kActionRows> table_ = {
        kDefaults, kDefaults, kDefaults, kDefaults, kDefaults}; // by action_row
};

} // namespace knockthru
