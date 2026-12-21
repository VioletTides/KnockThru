#include "knock_actions.hpp"

namespace knockthru {

const char* to_string(KnockAction action) {
    switch (action) {
    case KnockAction::Passthrough: return "passthrough";
    case KnockAction::Style: return "style";
    case KnockAction::PerfGraph: return "perf_graph";
    case KnockAction::Dashboard: return "dashboard";
    case KnockAction::Recenter: return "recenter";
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

KnockAction KnockActions::get(int way, int count) const {
    return (count == 2 || count == 3) && way >= 0 && way < kWays ? table_[way][count - 2] : KnockAction::None;
}

void KnockActions::set(int way, int count, KnockAction action) {
    if ((count == 2 || count == 3) && way >= 0 && way < kWays) table_[way][count - 2] = action;
}

KnockAction KnockActions::get(KnockKind kind, int count, bool finger) const {
    return get(way_of(kind, finger), count);
}

void KnockActions::set(KnockKind kind, int count, KnockAction action, bool finger) {
    set(way_of(kind, finger), count, action);
}

void KnockActions::set_all(int count, KnockAction action) {
    for (int way = 0; way < kWays; ++way) set(way, count, action);
}

std::optional<KnockAction> KnockActions::shared(int count) const {
    const auto first = get(0, count);
    for (int way = 1; way < kWays; ++way)
        if (get(way, count) != first) return std::nullopt;
    return first;
}

bool KnockActions::is_default() const { return *this == KnockActions{}; }

} // namespace knockthru
