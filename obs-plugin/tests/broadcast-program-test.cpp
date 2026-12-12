#include "broadcast-program.hpp"
#include <iostream>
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
    return 0;
}
