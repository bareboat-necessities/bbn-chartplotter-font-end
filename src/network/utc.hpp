/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <string>

namespace helm::network {
inline std::int64_t timestamp(const std::string &text) {
    using namespace std::chrono;
    int y, m, d, h, min, s, used = 0;
    if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &m, &d, &h, &min, &s, &used) != 6) return 0;
    year_month_day date{year(y), month(unsigned(m)), day(unsigned(d))};
    if (!date.ok() || y < 1970 || h < 0 || h > 23 || min < 0 || min > 59 || s < 0 || s > 59) return 0;
    auto suffix = text.substr(used);
    int ms = 0;
    if (suffix.starts_with('.')) {
        size_t i = 1;
        for (; i < suffix.size() && std::isdigit(static_cast<unsigned char>(suffix[i])); ++i)
            if (i <= 3) ms += (suffix[i] - '0') * (i == 1 ? 100 : i == 2 ? 10 : 1);
        if (i == 1) return 0;
        suffix.erase(0, i);
    }
    if (suffix != "Z" && suffix != "+00:00") return 0;
    return duration_cast<milliseconds>(sys_days(date).time_since_epoch() + hours(h) + minutes(min) + seconds(s))
               .count() +
           ms;
}
} // namespace helm::network
