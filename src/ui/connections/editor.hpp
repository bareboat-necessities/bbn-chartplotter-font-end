#pragma once
#include "vessel_data/api/preferences.hpp"
#include <deque>
#include <uwd/layout/scroll_view.hpp>

namespace helm {
struct ConnectionEditor {
    enum class Page {
        readings,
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
        depth
    };
    Page page{};
    struct Location {
        Page page;
        float offset;
        int focus;
        size_t receiver;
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
    bool automatic{};
    std::string readingLabel, distance;
    std::optional<size_t> proposal;
    signalk_mini::ReceiverId transducer;
    int reference{};
    bool calibrating{}, preferring{};
    vessel::Q quantity{vessel::Q::Count};
    vessel::Clock::time_point now{};
    void visit(Page next, int row = -1) {
        message.clear();
        history.push_back({page, list ? list->offset() : 0, row, index});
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
