/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "journal.hpp"
#include "vessel_data/events/mailbox.hpp"
#include <fstream>
#include <cmath>
#include <algorithm>

namespace helm::vessel {
using namespace std::chrono;

Playback Service::playback() const {
    if (!mailbox) return {};
    std::lock_guard lock(mailbox->mutex);
    return mailbox->state;
}
void Service::pause(bool paused) {
    if (!mailbox) return;
    std::lock_guard lock(mailbox->mutex);
    mailbox->state.paused = paused;
    mailbox->control.notify_all();
}
bool Service::speed(double rate) {
    if (!mailbox || !(rate >= 0.25 && rate <= 16)) return false;
    std::lock_guard lock(mailbox->mutex);
    mailbox->state.speed = rate;
    mailbox->control.notify_all();
    return true;
}
void Service::seek(microseconds position) {
    if (!mailbox) return;
    std::lock_guard lock(mailbox->mutex);
    mailbox->seek = std::max(0us, position);
    mailbox->control.notify_all();
}

namespace {
void reset(Mailbox& box) {
    ++box.epoch;
    box.cursor = 0;
    box.traffic = {};
    for (auto& series : box.history)
        series = {};
    box.current.reset();
}
void apply(TrafficLog& log, const TrafficUpdate& update) {
    if (update.reset) log = {};
    for (auto& change : update.changes) {
        auto t = change.target;
        if (t && !log.live.contains(t->mmsi) && log.live.size() >= 4096)
            throw std::runtime_error("Too many AIS targets");
        if (t && t->position) {
            auto copy = std::make_shared<Target>(*t);
            auto previous = log.live.find(t->mmsi);
            if (previous != log.live.end() && previous->second->remote == t->remote &&
                previous->second->details.positionSource == t->details.positionSource &&
                !previous->second->stale)
                copy->trail = previous->second->trail;
            if (copy->trail.empty() || t->position->timeUs > copy->trail.back().timeUs) {
                if (copy->trail.size() >= 64) copy->trail.erase(copy->trail.begin());
                copy->trail.push_back(*t->position);
            }
            t = copy;
        }
        log.apply({change.mmsi, t});
    }
}
} // namespace

void play(std::stop_token stop, Mailbox& box, const Options& options, const std::function<void()>& wake) try {
    const auto& path = options.replay;
    if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) > maxFile)
        throw std::runtime_error("Invalid recording");
    std::ifstream input(path, std::ios::binary);
    auto load = [&](microseconds minimum) {
        auto value = readFrame(input);
        if (value && value->offset < minimum) throw std::runtime_error("Nonmonotonic voyage");
        return value;
    };
    std::optional<Frame> next;
    auto last = Clock::now();
    bool initial = true;
    while (!stop.stop_requested()) {
        std::unique_lock lock(box.mutex);
        auto& state = box.state;
        auto now = Clock::now();
        if (!state.paused && !state.ended)
            state.position += duration_cast<microseconds>((now - last) * state.speed);
        last = now;
        if (initial || box.seek) {
            auto destination = box.seek.value_or(0us);
            box.seek.reset();
            lock.unlock();
            input.clear();
            input.seekg(0);
            auto current = load(0us);
            if (!current || current->offset != 0us) throw std::runtime_error("Missing initial frame");
            TrafficLog traffic;
            for (;;) {
                if (stop.stop_requested()) return;
                apply(traffic, current->traffic);
                next = load(current->offset);
                if (!next || next->offset > destination) break;
                current = std::move(next);
            }
            lock.lock();
            reset(box);
            box.traffic = std::move(traffic);
            if (initial)
                for (auto item : current->events) {
                    item.sequence = ++box.cursor;
                    box.event(item);
                }
            initial = false;
            state.position = next ? destination : current->offset;
            state.ended = !next;
            last = Clock::now();
            current->view.captured = last;
            current->view.replayOffset = current->offset;
            current->view.data.event_sequence = box.cursor;
            bool signal = box.commit(std::move(current->view), current->time);
            lock.unlock();
            if (signal && wake) wake();
            continue;
        }
        if (next && next->offset <= state.position) {
            auto offset = next->offset;
            if (next->traffic.reset) {
                ++box.epoch;
                box.cursor = 0;
            }
            apply(box.traffic, next->traffic);
            for (auto item : next->events) {
                item.sequence = ++box.cursor;
                box.event(item);
            }
            next->view.data.event_sequence = box.cursor;
            next->view.captured = now;
            next->view.replayOffset = offset;
            bool signal = box.commit(std::move(next->view), next->time);
            lock.unlock();
            if (signal && wake) wake();
            next = load(offset);
            if (!next) {
                lock.lock();
                state.ended = true;
                state.position = offset;
                lock.unlock();
                if (wake) wake();
            }
            continue;
        }
        if (state.paused || state.ended) {
            box.control.wait(lock, stop, [&] { return box.seek || (!state.paused && !state.ended); });
            last = Clock::now();
        } else {
            box.control.wait_for(lock, stop, 10ms, [&] { return box.seek || state.paused; });
        }
    }
} catch (const std::exception&) {
    {
        std::lock_guard lock(box.mutex);
        reset(box);
        box.state.error = true;
        box.commit({.mode = Mode::replay, .status = Status::disabled}, Time::now());
    }
    if (wake) wake();
}
} // namespace helm::vessel
