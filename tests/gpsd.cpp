#include "chart/vessel.hpp"
#include "vessel_data/core/model.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace helm::gpsd;
using namespace std::chrono;
#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) throw std::runtime_error(#condition);                                              \
    } while (false)

void decode() {
    auto d = std::make_unique<helm::vessel::Model>();
    Utc utc = sys_days{2026y / December / 30} + 12h;
    auto now = Clock::now();
    auto read = [&](std::string_view message) {
        helm::vessel::Time time{now, utc};
        if (!d->read(message, time)) return std::optional<Report>{};
        return std::optional{adapt(d->snapshot(time), now)};
    };
    CHECK(!read("bad json") && !read(R"({"class":"SKY"})"));
    CHECK(read(R"({"class":"TPV","mode":1,"lat":42,"lon":-71})")->status == Status::noFix);
    CHECK(read(R"({"class":"TPV","mode":3,"lat":91,"lon":-71})")->status == Status::noFix);
    CHECK(read(R"({"class":"TPV","mode":3,"lat":42,"lon":"X"})")->status == Status::noFix);
    CHECK(read(R"({"class":"TPV","mode":3,"lat":42,"lon":0,"time":"2026-12-30T11:59:54Z"})")->status ==
          Status::stale);
    CHECK(read(R"({"class":"TPV","mode":3,"lat":42,"lon":0,"time":"2026-12-30T12:00:10Z"})")->status ==
          Status::noFix);
    d = std::make_unique<helm::vessel::Model>();
    auto r =
        read(R"({"class":"TPV","mode":2,"time":"2026-12-30T11:59:59.500Z","lat":42,"lon":-71,"eph":2.5})");
    CHECK(r && r->status == Status::valid && r->fix.position->latitude == 42);
    CHECK(r->fix.horizontalAccuracyMeters == 2.5 && !r->fix.speedOverGroundKnots);
    CHECK(!read(R"({"class":"TPV","mode":3,"time":"2026-12-30T11:59:59Z","lat":30,"lon":0})"));
    auto more =
        read(R"({"class":"TPV","mode":2,"time":"2026-12-30T11:59:59.500Z","track":280,"speed":1.852})");
    CHECK(more && more->fix.position == r->fix.position && more->expires == r->expires);
    CHECK(std::abs(*more->fix.speedOverGroundKnots - 3.6) < 1e-6);
    CHECK(more->fix.courseOverGroundTrue == 280 && !more->fix.headingTrue);
    CHECK(!more->expire(now + 4499ms) && more->expire(now + 4500ms));
    CHECK(!more->fix.position && !more->fix.speedOverGroundKnots && more->status == Status::stale);
    CHECK(read(R"({"class":"TPV","mode":1})")->status == Status::noFix);
    CHECK(!read(R"({"class":"TPV","mode":2,"time":"2026-12-30T11:59:59.500Z","lat":42,"lon":-71})"));
    r = read(R"({"class":"TPV","mode":3,"lat":0,"lon":0,"speed":-1,"track":380})");
    CHECK(r && r->fix.position && !r->fix.speedOverGroundKnots && !r->fix.courseOverGroundTrue);
}

int main() try {
    decode();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
}
