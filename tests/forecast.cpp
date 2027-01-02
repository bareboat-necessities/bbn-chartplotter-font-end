#include "weather/forecast.hpp"
#include <chart_api/chart/engine.hpp>
#include <chart_api/chart/console.hpp>
#include <fstream>
#include <format>
#include <stdexcept>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
namespace api = chart_api::chart;
namespace fs = std::filesystem;
int main(int argc, char** argv) {
    using namespace std::chrono;
    CHECK(argc == 2);
    api::initializeRuntime();
    const auto dir = fs::temp_directory_path() / std::format("helm-forecast-{}", steady_clock::now().time_since_epoch().count());
    fs::create_directories(dir);
    struct Cleanup { fs::path path; ~Cleanup() { fs::remove_all(path); } } cleanup{dir};
    const fs::path fixtures = argv[1];
    fs::copy_file(fixtures / "steps.grib1", dir / "steps.grib1");
    fs::copy_file(fixtures / "gfs.grib2", dir / "gfs.grib2");
    std::ofstream(dir / "broken.grib2.part") << "GRIB";
    helm::forecast::Panel panel;
    panel.list(dir);
    CHECK(panel.files.size() == 2);
    auto now = sys_days{2026y / January / 1} + 4h;
    auto& request = panel.request;
    request.center = {42, -71};
    auto url = request.url(now);
    CHECK(url.find("gfs.20251231%2F18") != std::string::npos && url.find("leftlon=-76.0000") != std::string::npos && url.find("f012") != std::string::npos);
    request.nam = true;
    request.field = api::WeatherField::temperature;
    CHECK(request.url(now).find("nam.t18z.awphys12") != std::string::npos && request.url(now).find("var_TMP") != std::string::npos);
    auto engine = api::Engine::create().value();
    CHECK(engine->start());
    auto& w = engine->weather();
    CHECK(w.open(dir / "steps.grib1") && w.wait());
    CHECK(w.state().times.size() == 3);
    w.last();
    CHECK(w.wait() && w.state().valid == w.state().times.back());
    CHECK(w.open(dir / "gfs.grib2") && w.wait());
    auto last = w.state().inventory;
    CHECK(last && w.state().field == api::WeatherField::wind);
    CHECK(w.open(dir / "broken.grib2.part") && !w.wait());
    CHECK(w.state().inventory == last);

    auto waitFor = [](auto predicate) {
        const auto end = steady_clock::now() + 5s;
        while (!predicate()) {
            CHECK(steady_clock::now() < end);
            std::this_thread::sleep_for(5ms);
        }
    };
    auto verifyFailure = [&](helm::forecast::Download& task, std::string_view reason) {
        waitFor([&] { return task.ready(); });
        CHECK(task.error() == reason && task.bytes() == 4);
        auto part = task.file;
        part += ".part";
        CHECK(!fs::exists(part) && !fs::exists(task.file));
        CHECK(w.state().inventory == last);
    };
    helm::forecast::Download interrupted(request, dir,
        [](std::stop_token, const std::string&, const fs::path& file, std::atomic<size_t>& bytes) {
            std::ofstream(file, std::ios::binary) << "GRIB";
            bytes = 4;
            throw std::runtime_error("Connection lost");
        });
    verifyFailure(interrupted, "Connection lost");
    helm::forecast::Download cancelled(request, dir,
        [](std::stop_token stop, const std::string&, const fs::path& file, std::atomic<size_t>& bytes) {
            std::ofstream(file, std::ios::binary) << "GRIB";
            bytes = 4;
            while (!stop.stop_requested()) std::this_thread::sleep_for(5ms);
        });
    waitFor([&] { return cancelled.bytes() == 4; });
    cancelled.cancel();
    verifyFailure(cancelled, "Download cancelled");
}
