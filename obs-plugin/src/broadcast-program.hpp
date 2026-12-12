#pragma once
#include <cstdint>

namespace BroadcastProgram {
enum Mode { Overview = 0, Auto = 1, Weather = 2, News = 3, Ranking = 4, Bulletins = 5 };
struct Slot { Mode mode; Mode next; int remaining; };
constexpr Slot slotAt(std::int64_t seconds)
{
    const int phase = static_cast<int>((seconds % 120 + 120) % 120);
    if (phase < 30) return {Weather, News, 30 - phase};
    if (phase < 90) return {News, Ranking, 90 - phase};
    return {Ranking, Weather, 120 - phase};
}
constexpr int headlineIndex(std::int64_t seconds, int count)
{
    if (count <= 0) return -1;
    const auto n = seconds >= 0 ? seconds / 12 : 0;
    return static_cast<int>(n % count);
}
constexpr Mode sanitize(int mode)
{
    return mode >= Overview && mode <= Bulletins ? static_cast<Mode>(mode) : Overview;
}
}
