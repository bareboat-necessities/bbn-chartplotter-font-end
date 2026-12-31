#include "gpsd.hpp"
#include "network/discovery.hpp"
#include <curl/curl.h>
#include <memory>
#include <utility>

namespace helm::gpsd {
using namespace std::chrono_literals;

Client::Client(std::string endpoint, std::function<void()> callback)
    : wake(std::move(callback)), worker([this, endpoint](std::stop_token stop) { run(stop, endpoint); }) {}

void Client::publish(Report report) {
    bool notify;
    {
        std::lock_guard lock(mutex);
        notify = !pending;
        pending = std::move(report);
    }
    if (notify) wake();
}

std::optional<Report> Client::take() {
    std::lock_guard lock(mutex);
    return std::exchange(pending, {});
}

void Client::run(std::stop_token stop, const std::string &endpoint) {
    static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (init != CURLE_OK || endpoint == "off") return publish({Status::disabled});
    auto cancelled = [&] { return stop.stop_requested(); };
    while (!cancelled()) {
        bool connected = watch(stop, endpoint.empty() ? "127.0.0.1:2947" : endpoint);
        if (!connected && endpoint.empty() && !cancelled()) {
            auto candidates = network::discover("_gpsd._tcp", cancelled);
            if (candidates.size() == 1 && !cancelled())
                watch(stop, candidates.front());
            else if (candidates.size() > 1)
                publish({Status::ambiguous});
            else
                publish({Status::searching});
        } else if (!connected)
            publish({Status::disconnected});
        for (int i = 0; i < 30 && !cancelled(); ++i)
            std::this_thread::sleep_for(100ms);
    }
}

bool Client::watch(std::stop_token stop, const std::string &endpoint) {
    if (endpoint.empty() || endpoint.size() > 300 ||
        endpoint.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-_[]") !=
            std::string::npos)
        return false;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> socket(curl_easy_init(), curl_easy_cleanup);
    auto h = socket.get();
    if (!h) return false;
    // CONNECT_ONLY opens a raw TCP socket. Never send vessel traffic to an HTTP proxy.
    auto url = "http://" + endpoint;
    if (endpoint.find(':') == std::string::npos) url += ":2947";
    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_PROXY, "");
    curl_easy_setopt(h, CURLOPT_CONNECT_ONLY, 1L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, 1200L);
    if (curl_easy_perform(h) != CURLE_OK) return false;
    constexpr std::string_view request = "?WATCH={\"enable\":true,\"json\":true};\n";
    size_t sent = 0;
    if (curl_easy_send(h, request.data(), request.size(), &sent) != CURLE_OK || sent != request.size())
        return false;
    Decoder decoder;
    std::string buffer;
    bool received = false;
    auto deadline = Clock::now() + 10s;
    while (!stop.stop_requested() && Clock::now() < deadline) {
        char data[4096];
        size_t size = 0;
        auto result = curl_easy_recv(h, data, sizeof(data), &size);
        if (result == CURLE_AGAIN) {
            std::this_thread::sleep_for(50ms);
            continue;
        }
        if (result != CURLE_OK || !size) break;
        buffer.append(data, size);
        for (;;) {
            auto end = buffer.find('\n');
            if (end == std::string::npos) break;
            if (auto update = decoder.read(std::string_view(buffer).substr(0, end),
                                           std::chrono::system_clock::now(), Clock::now())) {
                received = true;
                deadline = Clock::now() + 15s;
                update->source = endpoint;
                publish(std::move(*update));
            }
            buffer.erase(0, end + 1);
        }
        if (buffer.size() > 16384) break;
    }
    if (received) publish({Status::disconnected});
    return received;
}
} // namespace helm::gpsd
