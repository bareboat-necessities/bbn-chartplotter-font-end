/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "journal.hpp"
#include "vessel_data/events/mailbox.hpp"
#include <nlohmann/json.hpp>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace helm::vessel {
using namespace std::chrono;
using Json = nlohmann::json;
namespace {
// A full resync may carry 4096 targets with safety text and provenance.
constexpr size_t maxLine = 8u << 20;
template<typename T>
Json optionalValue(std::optional<T> v) {
    return v ? Json(*v) : Json(nullptr);
}
template<typename T>
void optionalField(const Json& v, std::optional<T>& out) {
    if (!v.is_null()) out = v.get<T>();
}
Json encode(const Details& d) {
    return Json::array({int(d.kind), d.callSign, d.destination, d.safety, optionalValue(d.imo),
        optionalValue(d.shipType), optionalValue(d.status), optionalValue(d.aidType),
        optionalValue(d.highAccuracy), optionalValue(d.raim), optionalValue(d.turnDegMin),
        optionalValue(d.lengthM), optionalValue(d.beamM), d.speedUs, d.courseUs, d.headingUs,
        d.statusUs, d.turnUs, d.safetyUs, d.seenUs, d.positionSource, d.nameSource, d.safetySource,
        d.safetyDestination, d.remoteMask, d.remoteSources, int(d.evidence.state), d.evidence.timeUs});
}
Json number(std::optional<double> value) {
    return value ? Json(*value) : Json(nullptr);
}
std::optional<double> number(const Json& n) {
    if (n.is_null()) return {};
    return n.get<double>();
}
void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid voyage frame");
}
void decode(const Json& a, Details& d) {
    require(a.is_array() && (a.size() == 26 || a.size() == 28));
    auto kind = a.at(0).get<int>();
    require(kind >= 0 && kind <= int(Kind::epirb));
    d.kind = Kind(kind);
    a.at(1).get_to(d.callSign);
    a.at(2).get_to(d.destination);
    a.at(3).get_to(d.safety);
    require(d.callSign.size() < 32 && d.destination.size() < 128 && d.safety.size() < 384);
    optionalField(a.at(4), d.imo);
    optionalField(a.at(5), d.shipType);
    optionalField(a.at(6), d.status);
    optionalField(a.at(7), d.aidType);
    optionalField(a.at(8), d.highAccuracy);
    optionalField(a.at(9), d.raim);
    optionalField(a.at(10), d.turnDegMin);
    optionalField(a.at(11), d.lengthM);
    optionalField(a.at(12), d.beamM);
    a.at(13).get_to(d.speedUs);
    a.at(14).get_to(d.courseUs);
    a.at(15).get_to(d.headingUs);
    a.at(16).get_to(d.statusUs);
    a.at(17).get_to(d.turnUs);
    a.at(18).get_to(d.safetyUs);
    a.at(19).get_to(d.seenUs);
    a.at(20).get_to(d.positionSource);
    a.at(21).get_to(d.nameSource);
    a.at(22).get_to(d.safetySource);
    a.at(23).get_to(d.safetyDestination);
    a.at(24).get_to(d.remoteMask);
    require(a.at(25).is_array() && a.at(25).size() <= 16);
    a.at(25).get_to(d.remoteSources);
    if (a.size() == 28) {
        const auto state = a.at(26).get<int>();
        require(state >= 0 && state <= int(Beacon::active) && a.at(27).is_number_unsigned());
        d.evidence = {Beacon(state), a.at(27).get<uint64_t>()};
    }
}
} // namespace
Recorder::Recorder(const std::filesystem::path& path, uint64_t limit) : remaining(std::min(maxFile, limit)) {
#ifdef _WIN32
    file.reset(_wfopen(path.c_str(), L"wbx"));
#else
    file.reset(std::fopen(path.c_str(), "wbx"));
#endif
    // Closing after rollback must not flush buffered bytes back to the file.
    if (file && std::setvbuf(file.get(), nullptr, _IONBF, 0) != 0) file.reset();
}

// Called only by the writer, after it releases the handoff lock. Readers
// never modify the frame or its event and traffic logs.
bool Recorder::append(const Mailbox& box, Time time, Write write) try {
    if (!file) return false;
    if (!start) start = time.monotonic;
    const auto& frame = *box.current;
    const auto& data = frame.data;
    auto samples = Json::array(), changes = Json::array(), notices = Json::array();
    for (size_t i = 0; i < data.selected.size(); ++i) {
        const auto& m = data.selected[i];
        if (m.valid)
            samples.push_back({i, m.value, m.longitude_deg, m.received_us, m.utc_us, m.revision, m.source,
                               m.independent, m.peer});
    }
    if (box.cursor - events > box.events.size()) events = box.cursor - box.events.size();
    while (events < box.cursor) {
        auto& e = box.events[events++ % box.events.size()];
        notices.push_back({e.sequence, e.time_us, int(e.kind), e.source, int(e.quantity), e.mmsi, e.peer});
    }
    auto traffic = box.traffic.since(targets);
    for (const auto& change : traffic.changes) {
        auto item = Json::array({change.mmsi});
        if (auto& t = change.target) {
            item.push_back(t->name);
            item.push_back(t->remote);
            item.push_back(t->stale);
            item.push_back(t->dynamicUs);
            item.push_back(t->staticUs);
            item.push_back(number(t->speedKn));
            item.push_back(number(t->courseDeg));
            item.push_back(number(t->headingDeg));
            if (auto& p = t->position) item.push_back({p->latitude, p->longitude, p->timeUs});
            else item.push_back(nullptr);
            item.push_back(encode(t->details));
        }
        changes.push_back(std::move(item));
    }
    Json line = {{"v", 1},
                 {"offset", duration_cast<microseconds>(time.monotonic - *start).count()},
                 {"utc", duration_cast<microseconds>(time.utc.time_since_epoch()).count()},
                 {"tick", data.now_us},
                 {"status", int(frame.status)},
                 {"endpoint", frame.endpoint},
                 {"device", frame.device},
                 {"depthOffsetCm", frame.depthOffsetCm()},
                 {"selected", std::move(samples)},
                 {"events", std::move(notices)},
                 {"reset", traffic.reset},
                 {"ais", std::move(changes)}};
    if (frame.preferredHeading) line["preferredHeading"] = frame.preferredHeading;
    auto bytes = line.dump(-1, ' ', false, Json::error_handler_t::replace);
    bytes += '\n';
    if (bytes.size() > remaining || bytes.size() > maxLine) return false;
    if (write(bytes.data(), 1, bytes.size(), file.get()) != bytes.size() || std::fflush(file.get()) != 0) {
        // Best effort on the open handle. Replay also ignores a torn final line.
#ifdef _WIN32
        _chsize_s(_fileno(file.get()), static_cast<__int64>(committed));
#else
        const int result = ::ftruncate(::fileno(file.get()), static_cast<off_t>(committed));
        (void)result;
#endif
        file.reset();
        return false;
    }
    remaining -= bytes.size();
    committed += bytes.size();
    return true;
} catch (const std::exception&) {
    return false;
}

std::optional<Frame> readFrame(std::istream& in) {
    std::string line;
    for (;;) {
        int c = in.get();
        if (in.eof() && !in.bad()) return {};
        require(c >= 0 && line.size() < maxLine);
        if (c == '\n') break;
        line.push_back(static_cast<char>(c));
    }
    auto j = Json::parse(line, [](int depth, auto, auto&) {
        require(depth < 8);
        return true;
    });
    require(j.at("v") == 1);
    Frame f;
    auto& view = f.view;
    view.mode = Mode::replay;
    f.offset = microseconds(j.at("offset").get<int64_t>());
    auto utc = j.at("utc").get<int64_t>();
    require(f.offset >= 0us && f.offset <= hours(24 * 366) && utc >= 0 && utc <= 4102444800000000ll);
    f.time = {Clock::now(), Utc::time_point{microseconds(utc)}};
    view.utc = f.time.utc;
    if (j.contains("preferredHeading")) {
        view.preferredHeading = j.at("preferredHeading").get<unsigned>();
        require(view.preferredHeading >= 11 && view.preferredHeading <= 200);
    }
    view.data.now_us = j.at("tick").get<uint64_t>();
    auto status = j.at("status").get<int>();
    require(status >= 0 && status <= int(Status::disabled));
    view.status = Status(status);
    j.at("endpoint").get_to(view.endpoint);
    j.at("device").get_to(view.device);
    require(view.device.size() <= 128 && view.endpoint.size() <= 300);
    require(j.at("selected").is_array() && j.at("selected").size() <= view.data.selected.size());
    for (auto& a : j.at("selected")) {
        auto i = a.at(0).get<size_t>();
        auto& m = view.data.selected.at(i);
        require(!m.valid);
        m = {a.at(1).get<double>(),
             a.at(2).get<double>(),
             a.at(3).get<uint64_t>(),
             a.at(4).get<int64_t>(),
             a.at(5).get<uint64_t>(),
             a.at(6).get<signalk_mini::SourceId>(),
             true,
             a.at(7).get<bool>(),
             a.at(8).get<uint64_t>()};
        require(std::abs(m.value) < 1e9 && m.utc_us >= -1 && m.utc_us <= 4102444800000000ll &&
                m.received_us <= view.data.now_us && m.age_us(view.data.now_us) <= 86400000000ull);
        if (i == signalk_mini::index_of(Q::Position))
            require(std::abs(m.value) <= 90 && std::abs(m.longitude_deg) <= 180);
    }
    auto correction = j.value("depthOffsetCm", 0);
    require(correction >= -1000 && correction <= 1000);
    if (correction && view.data[Q::DepthTransducerM].valid)
        view.connections.push_back(
            {.id = view.data[Q::DepthTransducerM].source, .depthOffsetCm = correction});
    require((view.status == Status::valid) == view.data[Q::Position].valid);
    require(j.at("events").is_array() && j.at("events").size() <= Selection::EventLimit);
    for (auto& a : j.at("events")) {
        int kind = a.at(2).get<int>(), q = a.at(4).get<int>();
        require(kind >= 0 && kind <= int(signalk_mini::NavigationEventKind::Ais) && q >= 0 &&
                q < int(Q::Count));
        f.events.push_back({a.at(0).get<uint64_t>(), a.at(1).get<uint64_t>(),
                            signalk_mini::NavigationEventKind(kind), a.at(3).get<signalk_mini::SourceId>(),
                            Q(q), a.at(5).get<int32_t>(), a.at(6).get<uint64_t>()});
    }
    j.at("reset").get_to(f.traffic.reset);
    require(j.at("ais").is_array() && j.at("ais").size() <= 4096);
    for (auto& a : j.at("ais")) {
        auto id = a.at(0).get<int32_t>();
        require(id > 0 && id < 1000000000);
        if (a.size() == 1) {
            f.traffic.changes.push_back({id, {}});
            continue;
        }
        auto t = std::make_shared<Target>();
        t->mmsi = id;
        a.at(1).get_to(t->name);
        require(t->name.size() < 128);
        a.at(2).get_to(t->remote);
        a.at(3).get_to(t->stale);
        a.at(4).get_to(t->dynamicUs);
        a.at(5).get_to(t->staticUs);
        t->speedKn = number(a.at(6));
        t->courseDeg = number(a.at(7));
        t->headingDeg = number(a.at(8));
        if (a.size() > 10) decode(a.at(10), t->details);
        if (a.size() > 9 && !a.at(9).is_null()) {
            auto& p = a.at(9);
            t->position = TrackPoint{p.at(0).get<double>(), p.at(1).get<double>(), p.at(2).get<uint64_t>()};
            require(std::abs(t->position->latitude) <= 90 && std::abs(t->position->longitude) <= 180);
        }
        f.traffic.changes.push_back({id, t});
    }
    return f;
}
} // namespace helm::vessel
