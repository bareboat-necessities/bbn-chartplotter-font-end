/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "vessel_data/api/service.hpp"
#include <cmath>
#include <numbers>

namespace helm::vessel {
using namespace std::chrono;
namespace {
constexpr double radians = std::numbers::pi / 180.;
constexpr int order = 12;
struct Coefficient {
    int n, m;
    double g, h, dg, dh;
};
constexpr Coefficient coefficients[]{
#include "wmm2025.inc"
};
static_assert(std::size(coefficients) == order * (order + 3) / 2);
} // namespace

std::optional<double> declination(double latitude, double longitude, Utc::time_point utc) {
    if (!(std::abs(latitude) < 90 && std::abs(longitude) <= 180) ||
        utc < sys_days{year{2025} / January / 1} || utc >= sys_days{year{2030} / January / 1})
        return {};
    auto day = floor<days>(utc);
    auto y = year_month_day{day}.year();
    auto start = sys_days{y / January / 1};
    const double years =
        int(y) - 2025 +
        duration<double>(utc - start).count() /
            duration<double>(sys_days{(y + std::chrono::years{1}) / January / 1} - start).count();

    // WGS84 geodetic to geocentric latitude and radius, in kilometres.
    constexpr double a = 6378.137, b = 6356.752314245, reference = 6371.2;
    const double phi = latitude * radians, lambda = longitude * radians;
    const double x = a * std::cos(phi), z = b * std::sin(phi);
    const double radius = std::hypot(a * x, b * z) / std::hypot(x, z);
    const double lat = std::atan2(b * z, a * x);
    const double c = std::cos(lat), s = std::sin(lat);
    if (c < 1e-10) return {};

    // Associated Legendre functions, derivatives with respect to geocentric
    // latitude, and Schmidt quasi-normalization. Evaluate one degree at a time.
    double p[order + 1][order + 1]{{1}}, dp[order + 1][order + 1]{};
    double cosine[order + 1]{}, sine[order + 1]{};
    for (int m = 0; m <= order; ++m) {
        cosine[m] = std::cos(m * lambda);
        sine[m] = std::sin(m * lambda);
    }
    double north = 0, east = 0, radial = 0;
    const double ratio = reference / radius;
    double power = ratio * ratio, zonal = 1, scale = 1;
    for (auto [n, m, g, h, dg, dh] : coefficients) {
        if (m == 0) {
            power *= ratio;
            zonal *= (2. * n - 1) / n;
            scale = zonal;
        } else {
            scale *= std::sqrt((m == 1 ? 2. : 1.) * (n - m + 1) / (n + m));
        }
        if (n == m) {
            p[n][m] = c * p[n - 1][m - 1];
            dp[n][m] = c * dp[n - 1][m - 1] - s * p[n - 1][m - 1];
        } else {
            p[n][m] = s * p[n - 1][m];
            dp[n][m] = s * dp[n - 1][m] + c * p[n - 1][m];
            if (n > 1) {
                const double k = double((n - 1) * (n - 1) - m * m) / ((2 * n - 1) * (2 * n - 3));
                p[n][m] -= k * p[n - 2][m];
                dp[n][m] -= k * dp[n - 2][m];
            }
        }
        g += years * dg;
        h += years * dh;
        const double term = power * scale * (g * cosine[m] + h * sine[m]);
        north -= term * dp[n][m];
        radial += term * (n + 1) * p[n][m];
        east += power * scale * m * (g * sine[m] - h * cosine[m]) * p[n][m] / c;
    }
    north = north * std::cos(phi - lat) - radial * std::sin(phi - lat);
    // Suppress both the WMM blackout and caution zones.
    if (std::hypot(north, east) < 6000) return {};
    return std::atan2(east, north) / radians;
}

Heading Snapshot::heading() const {
    const auto& position = data[Q::Position];
    const auto& magnetic = data[Q::HeadingMagneticDeg];
    auto fresh = [this](const auto& m) {
        return m.valid && m.received_us <= data.now_us && microseconds(m.age_us(data.now_us)) < lifetime;
    };
    const auto& direct = data[Q::HeadingTrueDeg];
    // A chosen true-only gyro takes precedence over a backup magnetic sensor.
    if (preferredHeading && fresh(direct) && matchesSource(preferredHeading, direct.source) &&
        !matchesSource(preferredHeading, magnetic.source))
        return {direct.value, {}, false};
    if (fresh(magnetic) && magnetic.value >= 0 && magnetic.value <= 360 && fresh(position)) {
        const auto date = position.utc_us >= 0 ? Utc::time_point{microseconds(position.utc_us)} : utc;
        if (auto east = declination(position.value, position.longitude_deg, date))
            return {std::fmod(magnetic.value + *east + 360., 360.), east, true};
    }
    // A gyro or dual-antenna receiver can supply true heading directly.
    // Never combine the compass with an unrelated receiver's variation.
    Heading result;
    if (fresh(direct)) result.trueDegrees = direct.value;
    if (!magnetic.valid) result.variationEast = value(Q::MagneticVariationDeg);
    return result;
}
} // namespace helm::vessel
