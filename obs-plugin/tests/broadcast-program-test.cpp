#include "broadcast-program.hpp"
#include <iostream>
#include <string_view>
using namespace BroadcastProgram;
int main()
{
    if (slotAt(0).mode != Weather || slotAt(29).remaining != 1 ||
        slotAt(30).mode != News || slotAt(89).next != Ranking ||
        slotAt(90).mode != Ranking || slotAt(119).remaining != 1 ||
        slotAt(120).mode != Weather || slotAt(86400).mode != Weather ||
        slotAt(-1).mode != Ranking || headlineIndex(0, 0) != -1 ||
        headlineIndex(12, 5) != 1 || headlineIndex(60, 5) != 0 ||
        sanitize(99) != Overview) {
        std::cerr << "Broadcast cycle test failed\n";
        return 1;
    }
    if (stationSlotAt(0).mode != News || stationSlotAt(359).remaining != 1 ||
        stationSlotAt(360).mode != Weather || stationSlotAt(600).mode != Ranking ||
        stationSlotAt(780).mode != Bulletins || stationSlotAt(899).next != News ||
        stationSlotAt(900).mode != News || stationSlotAt(-1).remaining != 1 ||
        sanitize(6) != Station ||
        std::string_view(daypartAt(-32400).name) != "MIDNIGHT NEWS24" ||
        std::string_view(daypartAt(-10800).name) != "MORNING LIVE" ||
        std::string_view(daypartAt(43200).name) != "NIGHT LIVE") {
        std::cerr << "Station clock test failed\n";
        return 1;
    }
    for (std::int64_t second = 0; second < 7 * 86400; ++second) {
        const Slot slot = stationSlotAt(second);
        if (slot.remaining < 1 || slot.remaining > 360 ||
            stationSlotAt(second + slot.remaining).mode != slot.next ||
            stationSlotAt(second + 86400).mode != slot.mode) {
            std::cerr << "Seven-day station clock test failed\n";
            return 1;
        }
    }
    if (BroadcastProgram::scheduledSlotAt(0).from != 0 || BroadcastProgram::scheduledSlotAt(359).to != 360 ||
        BroadcastProgram::scheduledSlotAt(360).mode != BroadcastProgram::Weather ||
        BroadcastProgram::scheduledSlotAt(600).mode != BroadcastProgram::Ranking ||
        BroadcastProgram::scheduledSlotAt(780).mode != BroadcastProgram::Bulletins ||
        BroadcastProgram::scheduledSlotAt(900).from != 900) return 1;
    return 0;
}
