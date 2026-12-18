// Icon tests: the Santa hat's dates, and the hat's fit and gap in the bar icon.
#include "check.hpp"
#include "panel.hpp"

#include <cstdint>
#include <iostream>

using namespace knockthru;

namespace {

std::tm day(int month, int mday) {
    std::tm local{};
    local.tm_mon = month - 1;
    local.tm_mday = mday;
    return local;
}

std::uint8_t alpha(const Canvas& canvas, int x, int y) {
    return canvas.pixels()[(y * canvas.width() + x) * 4 + 3];
}

} // namespace

int main() {
    std::cout << "santa hat days\n";
    check(!santa_hat_day(day(12, 19)), "no hat on December 19");
    check(santa_hat_day(day(12, 20)), "a hat on December 20");
    check(santa_hat_day(day(12, 31)), "a hat on December 31");
    check(santa_hat_day(day(1, 1)), "a hat on January 1");
    check(!santa_hat_day(day(1, 2)), "no hat on January 2");

    std::cout << "bar icon\n";
    Canvas icon(256, 256);
    Panel::draw_icon(icon, IconStyle::BarWhite, true);
    bool edges_clear = true;
    for (int i = 0; i < 256; ++i)
        edges_clear = edges_clear && !alpha(icon, i, 0) && !alpha(icon, 0, i) && !alpha(icon, i, 255)
            && !alpha(icon, 255, i);
    check(edges_clear, "the hat fits inside the icon");
    // Grid point (14.5, 21.3) is on the head, in the gap inside the brim.
    check(alpha(icon, 60, 78) == 0, "the gap between brim and head is clear");
    Panel::draw_icon(icon, IconStyle::BarWhite);
    check(alpha(icon, 38, 73) == 255, "the same spot is head without the hat");
    return failures ? 1 : 0;
}
