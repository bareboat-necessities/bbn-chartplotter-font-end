#include "watch.hpp"
#include "network/discovery.hpp"
#include <curl/curl.h>
#include <gpsd.hpp>

namespace helm::vessel {
using namespace std::chrono_literals;
namespace {
struct Socket {
    CURL* easy = curl_easy_init();
    CURLM* multi = curl_multi_init();
    ~Socket() {
        if (multi && easy) curl_multi_remove_handle(multi, easy);
        if (multi) curl_multi_cleanup(multi);
        if (easy) curl_easy_cleanup(easy);
    }
    bool connect(std::stop_token stop, const std::string& endpoint) {
        if (!easy || !multi || endpoint.empty() || endpoint.size() > 300 ||
            endpoint.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-_[]") != std::string::npos)
            return false;
        auto url = "http://" + endpoint;
        if (endpoint.find(':') == std::string::npos) url += ":2947";
        curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
        curl_easy_setopt(easy, CURLOPT_PROXY, "");
        curl_easy_setopt(easy, CURLOPT_CONNECT_ONLY, 1L);
        curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, 1200L);
        if (curl_multi_add_handle(multi, easy) != CURLM_OK) return false;
        int running;
        while (!stop.stop_requested() && curl_multi_perform(multi, &running) == CURLM_OK) {
            if (!running) {
                int left;
                auto msg = curl_multi_info_read(multi, &left);
                return msg && msg->msg == CURLMSG_DONE && msg->data.result == CURLE_OK;
            }
            if (curl_multi_poll(multi, nullptr, 0, 40, nullptr) != CURLM_OK) break;
        }
        return false;
    }
};

bool watch(std::stop_token stop, Model& model, const Options& options, const Publish& publish,
           const std::string& endpoint) {
    Socket socket;
    char request[256];
    if (!gpsd::make_watch_command(request, sizeof(request), options.device.c_str()) ||
        !socket.connect(stop, endpoint))
        return false;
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
            if (received) publish(options.clock());
            std::this_thread::sleep_for(40ms);
            continue;
        }
        if (result != CURLE_OK || !n) break;
        if (writing) {
            pending.remove_prefix(n);
            continue;
        }
        buffer.append(data, n);
        size_t start = 0;
        for (;;) {
            auto end = buffer.find('\n', start);
            if (end == std::string::npos) break;
            auto time = options.clock();
            if (model.read(std::string_view(buffer).substr(start, end - start), time)) {
                model.endpoint = endpoint;
                received = true;
                deadline = Clock::now() + 15s;
                publish(time);
            }
            start = end + 1;
        }
        buffer.erase(0, start);
        if (buffer.size() > gpsd::DefaultMaxRecordLength) break;
        if (received) publish(options.clock());
    }
    // Even an incomplete TPV can identify a device for this WATCH.
    auto time = options.clock();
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

void watchGpsd(std::stop_token stop, Model& model, const Options& options, const Publish& publish) {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        model.status = Status::disabled;
        publish(options.clock());
        return;
    }
    auto cancelled = [&] { return stop.stop_requested(); };
    while (!cancelled()) {
        model.status = connectGpsd(
            options.endpoint,
            [&](const std::string& endpoint) {
                return !cancelled() && watch(stop, model, options, publish, endpoint);
            },
            [&] {
                if (cancelled()) return std::vector<std::string>{};
                return network::discover("_gpsd._tcp", cancelled);
            });
        publish(options.clock());
        for (int i = 0; i < 75 && !cancelled(); ++i)
            std::this_thread::sleep_for(40ms);
    }
    curl_global_cleanup();
}
} // namespace helm::vessel
