/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <curl/curl.h>
#include <string>

namespace helm::vessel {
// CONNECT_ONLY must stay on its multi handle through all reads.
class Tcp {
    CURLM* multi = curl_multi_init();
    bool connected{};

  public:
    CURL* easy = curl_easy_init();
    Tcp() = default;
    Tcp(const Tcp&) = delete;
    ~Tcp() {
        if (multi && easy) curl_multi_remove_handle(multi, easy);
        if (multi) curl_multi_cleanup(multi);
        if (easy) curl_easy_cleanup(easy);
    }
    bool open(std::string endpoint) {
        if (!easy || !multi || endpoint.empty() || endpoint.size() > 300 ||
            endpoint.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-_[]") != std::string::npos)
            return false;
        auto url = "http://" + endpoint;
        curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
        curl_easy_setopt(easy, CURLOPT_PROXY, "");
        curl_easy_setopt(easy, CURLOPT_CONNECT_ONLY, 1L);
        curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT_MS, 1200L);
        return curl_multi_add_handle(multi, easy) == CURLM_OK;
    }
    CURLcode poll() {
        if (connected) return CURLE_OK;
        int running = 0, left = 0;
        if (curl_multi_perform(multi, &running) != CURLM_OK) return CURLE_COULDNT_CONNECT;
        if (running) return CURLE_AGAIN;
        auto msg = curl_multi_info_read(multi, &left);
        if (!msg || msg->msg != CURLMSG_DONE) return CURLE_COULDNT_CONNECT;
        connected = msg->data.result == CURLE_OK;
        return msg->data.result;
    }
};
} // namespace helm::vessel
