#pragma once
#include <chart_api/chart/weather.hpp>
#include <atomic>
#include <thread>

namespace helm {
namespace forecast {
namespace api = chart_api::chart;
struct Request {
    api::GeoPosition center;
    int width = 10, hours = 12;
    bool nam{};
    api::WeatherField field = api::WeatherField::wind;
    std::string url(api::UtcTime now) const;
};
class Download {
    std::atomic<bool> done{};
    std::atomic<size_t> received{};
    std::string failure;
public:
    const std::filesystem::path file;
private:
    std::jthread worker;
public:
    using Fetch = void (*)(std::stop_token, const std::string&, const std::filesystem::path&, std::atomic<size_t>&);
    Download(const Request&, std::filesystem::path directory, Fetch = nullptr);
    void cancel() { worker.request_stop(); }
    size_t bytes() const { return received; }
    bool ready() const { return done.load(); }
    std::string error() const { return ready() ? failure : std::string{}; }
};
struct Panel {
    Request request;
    std::unique_ptr<Download> download;
    std::string message;
    std::vector<std::filesystem::path> files;
    std::filesystem::path candidate;
    size_t fileIndex{};
    bool changed{}, loading{}, playing{};
    void list(const std::filesystem::path&);
};
}
}
