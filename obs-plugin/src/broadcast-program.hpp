#pragma once
#include <cstdint>

namespace BroadcastProgram {
enum Mode { Overview = 0, Auto = 1, Weather = 2, News = 3, Ranking = 4, Bulletins = 5, Station = 6, GiftEvent = 7 };
struct Slot { Mode mode; Mode next; int remaining; };
constexpr Slot slotAt(std::int64_t seconds)
{
    const int phase = static_cast<int>((seconds % 120 + 120) % 120);
    if (phase < 30) return {Weather, News, 30 - phase};
    if (phase < 90) return {News, Ranking, 90 - phase};
    return {Ranking, Weather, 120 - phase};
}
// Fixed JST broadcast clock. Every quarter hour begins with news.
struct Daypart { const char *name; int endHour; };
constexpr Daypart daypartAt(std::int64_t unixSeconds)
{
    const int hour = static_cast<int>(((unixSeconds % 86400 + 32400 + 86400) % 86400) / 3600);
    if (hour < 4) return {"MIDNIGHT NEWS24", 4};
    if (hour < 6) return {"EARLY MORNING", 6};
    if (hour < 9) return {"MORNING LIVE", 9};
    if (hour < 12) return {"NEWS & WEATHER", 12};
    if (hour < 15) return {"AFTERNOON LIVE", 15};
    if (hour < 18) return {"EVENING NEWS", 18};
    if (hour < 21) return {"PRIME NEWS", 21};
    return {"NIGHT LIVE", 24};
}
constexpr Slot stationSlotAt(std::int64_t unixSeconds)
{
    const int phase = static_cast<int>((unixSeconds % 900 + 900) % 900);
    if (phase < 360) return {News, Weather, 360 - phase};
    if (phase < 600) return {Weather, Ranking, 600 - phase};
    if (phase < 780) return {Ranking, Bulletins, 780 - phase};
    return {Bulletins, News, 900 - phase};
}
// Shared Web/OBS quarter-hour clock. Unix seconds, exactly aligned to JST quarter hours.
struct ScheduledSlot { Mode mode; std::int64_t from; std::int64_t to; };
constexpr ScheduledSlot scheduledSlotAt(std::int64_t seconds)
{
    const auto phase=(seconds%900+900)%900;
    const auto base=seconds-phase;
    if (phase<360) return {News,base,base+360};
    if (phase<600) return {Weather,base+360,base+600};
    if (phase<780) return {Ranking,base+600,base+780};
    return {Bulletins,base+780,base+900};
}
constexpr int headlineIndex(std::int64_t seconds, int count)
{
    if (count <= 0) return -1;
    const auto n = seconds >= 0 ? seconds / 12 : 0;
    return static_cast<int>(n % count);
}
constexpr Mode sanitize(int mode)
{
    return mode >= Overview && mode <= GiftEvent ? static_cast<Mode>(mode) : Overview;
}
}
