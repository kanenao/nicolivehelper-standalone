#pragma once
#include <QtGlobal>
namespace CruisePolicy {
constexpr qint64 stayMs = 60000;
constexpr qint64 voteMs = 20000;
constexpr qint64 tieMs = 10000;
enum Decision { Extend, Next, Retry };
constexpr Decision decide(int yes, int no, bool retried) {
    if (yes == 0 && no == 0) return Next;
    if (yes > no) return Extend;
    if (no > yes) return Next;
    return retried ? Next : Retry;
}
constexpr bool pollDue(qint64 elapsed) { return elapsed >= stayMs-voteMs; }
constexpr int nextIndex(int current, int count) { return count > 0 ? (current+1)%count : -1; }
}
