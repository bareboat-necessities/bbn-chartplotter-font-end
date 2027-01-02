/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once
#include <uwd/circular_gauge.hpp>
#include <string>
#include <utility>

namespace helm {
// Like uwd::WindAngleGauge, which always calls its speed knots.
class WindDial final : public uwd::CircularGauge {
  public:
    explicit WindDial(std::string unit) : unit(" " + std::move(unit)) {
        using uwd::Theme;
        set_range(-180, 180);
        auto dial = style();
        dial.start_bearing = -180;
        dial.end_bearing = 180;
        dial.major_ticks = 13;
        dial.minor_ticks = 2;
        dial.value_offset = .38f;
        dial.value_width = .66f; // Between the labels of 120 degrees.
        set_style(dial);
        // The close-hauled sectors, with caution at the bow and stern.
        set_zones({{-60, -20, &Theme::port}, {-20, 20, &Theme::amber}, {20, 60, &Theme::starboard},
                   {160, 180, &Theme::amber}, {-180, -160, &Theme::amber}});
    }
    // The angle from the bow, and the speed in the unit of the dial.
    void set_wind(uwd::Reading<double> angle, uwd::Reading<double> wind) {
        angle = uwd::finite_reading(angle);
        if (angle.value) angle.value = uwd::normalize_relative(*angle.value);
        set_reading(angle);
        replace_reading(speed, uwd::nonnegative_reading(wind));
    }
    const uwd::Reading<double>& speed_reading() const { return speed; }

  private:
    uwd::Reading<double> speed;
    std::string unit;
    uwd::Text format_major_label(int index, double value) const override {
        return index ? uwd::number(value) : uwd::Text(); // The stern is labelled once, as 180.
    }
    uwd::Text readout_text(const uwd::Frame&, uwd::DataQuality) const override {
        return speed.value ? uwd::number(*speed.value, 1).add(unit) : uwd::Text();
    }
    uwd::DataQuality readout_quality(const uwd::Frame& frame) const override { return frame.quality(speed); }
};
} // namespace helm
