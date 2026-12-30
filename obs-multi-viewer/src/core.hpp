#pragma once
#include <string>
#include <regex>
#include <algorithm>
#include <array>

namespace knv {
inline std::string program_url(const std::string& input) {
    static const std::regex r(R"(^[ \t]*(?:(?:https://live\.nicovideo\.jp/watch/|https://live2\.nicovideo\.jp/watch/))?(lv[0-9]{5,15})(?:\?[^\s#]*)?[ \t]*$)");
    std::smatch m;
    if (!std::regex_match(input,m,r)) return {};
    return "https://live.nicovideo.jp/watch/" + m[1].str();
}
inline unsigned retry_delay(unsigned failures) {
    return std::min(60u, 2u << std::min(failures,5u));
}
struct Cell { float x,y,w,h; };
inline Cell grid_cell(unsigned slot,unsigned w,unsigned h) {
    slot=std::min(slot,3u);
    return {float(slot%2)*w/2.0f,float(slot/2)*h/2.0f,w/2.0f,h/2.0f};
}
inline float volume(int v) { return std::clamp(v,0,100)/100.f; }
}
