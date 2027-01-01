/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "placement.hpp"
#include <deque>
#include <uwd/layout/scroll_view.hpp>

namespace helm {
struct ConnectionEditor {
    enum class Page {
        instruments,
        devices,
        check,
        details,
        add,
        network,
        form,
        ports,
        baud,
        protocol,
        menu,
        confirm,
        advanced,
        sources,
        depth,
        antennas,
        antenna
    };
    Page page{};
    struct Location {
        Page page;
        float offset;
        int focus;
        size_t receiver;
        vessel::Device device;
    };
    std::vector<Location> history;
    float offset{};
    int focus{-1};
    uwd::ScrollView* list{};
    vessel::Preferences draft, pending;
    void begin(size_t);
    size_t index{}; // GPSD, Signal K, then local inputs
    bool changed{}, testing{}, removing{}, activating{}, reconnect{};
    std::string message, port, host, gpsPort;
    bool automatic{}, suggestName{};
    std::string distance;
    unsigned proposal{}; // Stable connection ID, zero for automatic.
    signalk_mini::ReceiverId transducer;
    int reference{};
    Placement placement;
    struct Receivers {
        vessel::GnssReceiver active, gpsd;
        bool operator==(const Receivers&) const = default;
    } listed;
    bool calibrating{}, preferring{};
    vessel::Device device{vessel::Device::none};
    vessel::Clock::time_point now{};
    void visit(Page next, int row = -1) {
        message.clear();
        history.push_back({page, list ? list->offset() : 0, row, index, device});
        page = next;
        offset = 0;
        focus = -1;
        changed = true;
    }
    bool back() {
        if (history.empty()) return false;
        auto last = history.back();
        history.pop_back();
        page = last.page;
        offset = last.offset;
        focus = last.focus;
        index = last.receiver;
        device = last.device;
        changed = true;
        testing = false;
        message.clear();
        return true;
    }
};

struct ReceiverEvents {
    std::deque<vessel::Event> recent;
    uint64_t omitted{};
    void append(const vessel::Update& update) {
        if (update.traffic.reset) *this = {};
        omitted += update.missed;
        for (const auto& item : update.events) {
            if (recent.size() == 256) {
                recent.pop_front();
                ++omitted;
            }
            recent.push_back(item);
        }
    }
};
} // namespace helm
