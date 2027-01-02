#include "forecast.hpp"
#include <curl/curl.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <memory>

namespace helm::forecast {
namespace fs = std::filesystem;
using namespace std::chrono;
std::string Request::url(api::UtcTime now) const {
    // Use a completed six-hour run, allowing for production latency.
    auto cycle = floor<duration<long long, std::ratio<21600>>>(now - std::chrono::hours(6));
    auto date = std::format("{:%Y%m%d}", cycle);
    auto hh = std::format("{:%H}", cycle);
    auto path = nam ? std::format("filter_nam.pl?dir=%2Fnam.{}&file=nam.t{}z.awphys{:02}.tm00.grib2", date, hh, hours)
                    : std::format("filter_gfs_0p25.pl?dir=%2Fgfs.{}%2F{}%2Fatmos&file=gfs.t{}z.pgrb2.0p25.f{:03}",
                                  date, hh, hh, hours);
    auto fields = field == api::WeatherField::wind ? "&lev_10_m_above_ground=on&var_UGRD=on&var_VGRD=on"
                                                  : "&lev_2_m_above_ground=on&var_TMP=on";
    double half = width / 2.;
    if (std::abs(center.longitude) + half > 180 || std::abs(center.latitude) + half > 90)
        throw std::invalid_argument("Move area away from poles or date line");
    return std::format("https://nomads.ncep.noaa.gov/cgi-bin/{}{}&subregion=&leftlon={:.4f}&rightlon={:.4f}&toplat={:.4f}&bottomlat={:.4f}",
                       path, fields, center.longitude-half, center.longitude+half, center.latitude+half, center.latitude-half);
}

namespace {
struct Transfer {
    std::stop_token stop;
    std::atomic<size_t>& bytes;
    std::ofstream output;
    static size_t write(char* ptr, size_t size, size_t count, void* context) {
        auto& t = *static_cast<Transfer*>(context);
        auto n = size * count;
        if (t.stop.stop_requested() || n > 32 * 1024 * 1024 - t.bytes.load()) return 0;
        if (!t.output.write(ptr, n)) return 0;
        t.bytes += n;
        return n;
    }
    static int progress(void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
        return static_cast<Transfer*>(context)->stop.stop_requested();
    }
};
void fetchNoaa(std::stop_token stop, const std::string& url, const fs::path& temp, std::atomic<size_t>& bytes) {
    Transfer transfer{stop, bytes, std::ofstream(temp, std::ios::binary)};
    static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(init == CURLE_OK ? curl_easy_init() : nullptr,
                                                          curl_easy_cleanup);
    if (!curl || !transfer.output) throw std::runtime_error("Cannot start download");
    auto c = curl.get();
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 90L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, Transfer::write);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &transfer);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, Transfer::progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &transfer);
    auto result = curl_easy_perform(c);
    transfer.output.close();
    if (result != CURLE_OK || !transfer.output) throw std::runtime_error("Download failed");
}
}
Download::Download(const Request& request, fs::path dir, Fetch fetch)
    : file(dir / std::format("forecast-{}.grib2", system_clock::now().time_since_epoch().count())),
      worker([this, request, fetch](std::stop_token stop) {
        auto temp = file;
        temp += ".part";
        try {
            auto url = request.url(system_clock::now());
            fs::create_directories(file.parent_path());
            (fetch ? fetch : fetchNoaa)(stop, url, temp, received);
            if (stop.stop_requested()) throw std::runtime_error("Download cancelled");
            auto inventory = api::Weather::inspect(temp);
            if (!inventory || inventory.value()->messages.empty()) throw std::runtime_error("Invalid forecast");
            if (!stop.stop_requested()) fs::rename(temp, file);
        } catch (const std::exception& e) {
            failure = e.what();
        }
        if (stop.stop_requested()) failure = "Download cancelled";
        std::error_code ec;
        fs::remove(temp, ec);
        done = true;
    }) {}

void Panel::list(const fs::path& dir) {
    files.clear();
    fileIndex = 0;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end && files.size() < 256; it.increment(ec)) {
        auto ext = it->path().extension();
        if (it->is_regular_file(ec) && (ext == ".grib" || ext == ".grb" || ext == ".grib1" || ext == ".grib2" ||
                                        ext == ".grb1" || ext == ".grb2")) files.push_back(it->path());
    }
    std::ranges::sort(files, std::greater{});
}
}
