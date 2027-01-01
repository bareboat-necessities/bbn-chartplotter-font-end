/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "watch.hpp"
#include "network/discovery.hpp"
#include "../tcp.hpp"
#include <future>
#include <gpsd.hpp>

namespace helm::vessel {
using namespace std::chrono_literals;
namespace {
bool watch(std::stop_token stop, Model& model, const Options& options, const Publish& publish,
           const std::string& endpoint, const std::function<void()>& tick) {
    auto& health = model.connections.front();
    Tcp socket;
    char request[256];
    if (!gpsd::make_watch_command(request, sizeof(request), options.device.c_str()) ||
        !socket.open(endpoint.find(':') == std::string::npos ? endpoint + ":2947" : endpoint))
        return false;
    while (!stop.stop_requested()) {
        auto rc = socket.poll();
        if (rc == CURLE_OK) break;
        if (rc != CURLE_AGAIN) {
            ++health.errors;
            return false;
        }
        tick();
        std::this_thread::sleep_for(20ms);
    }
    // A new WATCH has a live socket but no fix from this daemon yet.
    model.status = Status::searching;
    health.connected = true;
    health.lastInputUs = health.lastAcceptedUs = 0;
    std::string_view pending(request);
    std::string buffer;
    bool received = false;
    auto deadline = Clock::now() + 10s;
    while (!stop.stop_requested() && Clock::now() < deadline) {
        char data[4096];
        size_t n = 0;
        bool writing = !pending.empty();
        auto result = writing ? curl_easy_send(socket.easy, pending.data(), pending.size(), &n)
                              : curl_easy_recv(socket.easy, data, sizeof(data), &n);
        if (result == CURLE_AGAIN) {
            tick();
            std::this_thread::sleep_for(40ms);
            continue;
        }
        if (result != CURLE_OK || !n) break;
        if (writing) {
            pending.remove_prefix(n);
            continue;
        }
        health.bytes += n;
        health.lastInputUs = micros(options.clock());
        buffer.append(data, n);
        size_t start = 0;
        for (;;) {
            auto end = buffer.find('\n', start);
            if (end == std::string::npos) break;
            auto time = options.clock();
            if (model.read(std::string_view(buffer).substr(start, end - start), time)) {
                ++health.messages;
                health.lastAcceptedUs = micros(time);
                model.endpoint = endpoint;
                received = true;
                deadline = Clock::now() + 15s;
                publish(time);
            }
            start = end + 1;
        }
        buffer.erase(0, start);
        if (buffer.size() > gpsd::DefaultMaxRecordLength) break;
        tick();
    }
    // Even an incomplete TPV can identify a device for this WATCH.
    auto time = options.clock();
    health.connected = false;
    model.disconnect(time);
    if (received) publish(time);
    return received;
}
} // namespace

Status connectGpsd(const std::string& endpoint, const Attempt& attempt, const Discover& discover) {
    if (endpoint == "off") return Status::disabled;
    if (attempt(endpoint.empty() ? "127.0.0.1:2947" : endpoint) || !endpoint.empty())
        return Status::disconnected;
    auto candidates = discover();
    if (candidates.empty()) return Status::searching;
    if (candidates.size() > 1) return Status::ambiguous;
    attempt(candidates.front());
    return Status::disconnected;
}

void watchGpsd(std::stop_token stop, Model& model, const Options& options, const Publish& publish,
               const std::function<void()>& tick) {
    auto cancelled = [&] { return stop.stop_requested(); };
    while (!cancelled()) {
        model.status = connectGpsd(
            options.endpoint,
            [&](const std::string& endpoint) {
                return !cancelled() && watch(stop, model, options, publish, endpoint, tick);
            },
            [&] {
                if (cancelled()) return std::vector<std::string>{};
                auto answers = std::async(std::launch::async,
                                          [&] { return network::discover("_gpsd._tcp", cancelled); });
                while (answers.wait_for(20ms) != std::future_status::ready && !cancelled())
                    tick();
                return answers.get();
            });
        publish(options.clock());
        for (int i = 0; i < 75 && !cancelled(); ++i) {
            tick();
            std::this_thread::sleep_for(40ms);
        }
    }
}
} // namespace helm::vessel
