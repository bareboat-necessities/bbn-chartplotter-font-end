/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once

#include "app/helm.hpp"
#include <uwd/controls/control.hpp>

namespace helm {
// Depot owns button gestures, activation and keyboard focus. These two views
// supply the helm artwork and the names reported by the controls.
using Artwork = std::function<void(uwd::Painter&, uwd::Rect, const uwd::Theme&)>;

class Illustration : public uwd::Widget {
  public:
    explicit Illustration(Artwork draw) : artwork(std::move(draw)) {}

  private:
    Artwork artwork;
    void draw(uwd::Frame& frame) override { artwork(frame.paint, bounds(), frame.theme); }
};

class HelmButton final : public uwd::Control {
  public:
    using uwd::Control::pressed;
    HelmButton(std::string label, Artwork draw, std::function<void()> action)
        : label(std::move(label)), artwork(std::move(draw)) {
        on_tap = std::move(action);
    }

  private:
    std::string label;
    Artwork artwork;
    void draw(uwd::Frame& frame) override {
        frame.readout(label);
        artwork(frame.paint, bounds(), frame.theme);
        const auto r = bounds().inset(2);
        if (pressed() || hovered())
            frame.paint.box(r, 8, frame.theme.text.with_opacity(pressed() ? .22f : .08f));
        draw_focus(frame, r, 8);
    }
};

uwd::Theme palette(Mode mode);
std::string positionText(chart::GeoPosition position);
// The title of a full page, as the button that leaves it.
Artwork backTitle(std::string title);
} // namespace helm
