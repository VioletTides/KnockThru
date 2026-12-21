#include "knock_actions.hpp"

namespace knockthru {

const char* to_string(KnockAction action) {
    switch (action) {
    case KnockAction::Passthrough: return "passthrough";
    case KnockAction::Style: return "style";
    case KnockAction::PerfGraph: return "perf_graph";
    case KnockAction::Dashboard: return "dashboard";
    case KnockAction::Recenter: return "recenter";
    case KnockAction::Peek: return "peek";
    case KnockAction::None: return "none";
    }
    return "none";
}

std::optional<KnockAction> parse_knock_action(const std::string& name) {
    for (const auto action : kKnockActionList)
        if (name == to_string(action)) return action;
    return std::nullopt;
}

const char* count_word(int count) { return count == 2 ? "twice" : "thrice"; }

KnockAction KnockActions::default_for(int count) { return kDefaults[count - 2]; }

KnockAction KnockActions::get(int row, int count) const {
    return (count == 2 || count == 3) && row >= 0 && row < kActionRows ? table_[row][count - 2]
                                                                       : KnockAction::None;
}

void KnockActions::set(int row, int count, KnockAction action) {
    if ((count == 2 || count == 3) && row >= 0 && row < kActionRows) table_[row][count - 2] = action;
}

KnockAction KnockActions::get(KnockKind kind, int count, bool finger, int source) const {
    return get(action_row(kind, finger, source), count);
}

void KnockActions::set(KnockKind kind, int count, KnockAction action, bool finger) {
    for (int row = 0; row < kActionRows; ++row)
        if (way_of_row(row) == way_of(kind, finger)) set(row, count, action);
}

void KnockActions::set_all(int count, KnockAction action) {
    for (int row = 0; row < kActionRows; ++row) set(row, count, action);
}

std::optional<KnockAction> KnockActions::shared(int count) const {
    const auto first = get(0, count);
    for (int row = 1; row < kActionRows; ++row)
        if (get(row, count) != first) return std::nullopt;
    return first;
}

bool KnockActions::is_default() const { return *this == KnockActions{}; }

} // namespace knockthru
