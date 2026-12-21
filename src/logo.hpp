#pragma once

#include <array>
#include <optional>
#include <string>

namespace knockthru {

// Which logo the panel and the dashboard bar show. Automatic, the default, wears the Santa hat from
// December 20 to January 1 and is plain the rest of the year.
enum class Logo { Automatic, Plain, SantaHat };
constexpr std::array<Logo, 3> kLogoList{Logo::Automatic, Logo::Plain, Logo::SantaHat};

// The name in config.json: auto, plain, or santa_hat.
inline const char* to_string(Logo logo) {
    switch (logo) {
    case Logo::Automatic: return "auto";
    case Logo::Plain: return "plain";
    case Logo::SantaHat: return "santa_hat";
    }
    return "auto";
}

inline std::optional<Logo> parse_logo(const std::string& name) {
    for (const auto logo : kLogoList)
        if (name == to_string(logo)) return logo;
    return std::nullopt;
}

// The UI name, for the Logo list in General.
inline const char* logo_name(Logo logo) {
    switch (logo) {
    case Logo::Automatic: return "Automatic";
    case Logo::Plain: return "Plain";
    case Logo::SantaHat: return "Santa hat";
    }
    return "Automatic";
}

// The dim line under a name in the Logo list, or nothing. Automatic's stays general, since it can follow
// more than one time of year.
inline const char* logo_detail(Logo logo) { return logo == Logo::Automatic ? "Changes with the date" : ""; }

// `santa_day` comes from santa_hat_day.
inline bool wears_santa_hat(Logo logo, bool santa_day) {
    return logo == Logo::SantaHat || (logo == Logo::Automatic && santa_day);
}

} // namespace knockthru
