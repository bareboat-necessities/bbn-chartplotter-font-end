/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#pragma once

#include "ui/drawing.hpp"
#include <uwd/controls/button.hpp>
#include <chrono>

namespace helm {
// Each level has its own shape, so a state never depends on color alone.
enum class Level { ok, info, off, unknown, warning, failure };

struct Notice {
    Level level{};
    std::string title, suffix, detail; // A narrow title loses its end, but never the suffix.
    std::string text() const;
};

// One row of the Status page.
struct Check {
    Notice state; // The title says the state. The detail says source and age.
    std::string action; // What the button says. Empty without one.
    bool enabled = true;
};

// An interface text in the language of the session. The value replaces "{}".
std::string tr(std::string_view english);
std::string tr(std::string_view english, std::string_view value);
uwd::Color ink(Level, const uwd::Theme&);
void mark(uwd::Painter&, Level, uwd::Point center, float radius, const uwd::Theme&);
std::string elide(const uwd::Painter&, std::string text, float size, bool bold, float width);
// Lines no wider than this, broken between words or folders if possible. The last one may end with "…".
std::vector<std::string> wrapped(const uwd::Painter&, std::string_view text, float size, bool bold, float width,
                                 std::size_t lines = 99);
// "12 s", "3 min", "5 h" or "4 d".
std::string ageText(std::chrono::duration<double> age);
std::string sizeText(double bytes);
// The notice on one line, starting at the left edge.
void noticeLine(uwd::Painter&, const Notice&, uwd::Rect line, float size, const uwd::Theme&);

// The bottom line of every page. It opens the Status page.
class StatusStrip final : public uwd::Control {
  public:
    using Cells = std::vector<Notice>; // Chart, scale, depth, GPS.
    StatusStrip(std::function<Cells()> read, bool compact, float scale, std::function<void()> open)
        : read(std::move(read)), compact(compact), scale(scale) {
        on_tap = std::move(open);
    }

  private:
    std::function<Cells()> read;
    bool compact;
    float scale;
    void draw(uwd::Frame&) override;
};

// What the chart must say itself. It takes no touches.
class ChartNotice final : public uwd::Widget {
  public:
    ChartNotice(std::function<std::vector<Notice>()> read, float scale, bool fromTop)
        : read(std::move(read)), scale(scale), fromTop(fromTop) {
        set_touch_enabled(false);
    }

  private:
    std::function<std::vector<Notice>()> read;
    float scale;
    bool fromTop;
    void draw(uwd::Frame&) override;
};

// A name above a text that wraps.
class FactRow final : public uwd::Widget {
  public:
    FactRow(std::string name, std::string text, Level level)
        : name(std::move(name)), text(std::move(text)), level(level) {
        set_touch_enabled(false);
    }
    // Room for the whole text in a row of this width.
    static float height(std::string_view text, float width);

  private:
    std::string name, text;
    Level level;
    void draw(uwd::Frame&) override;
};

// An object in a list. Without an action it is only a remark.
class FoundRow final : public uwd::Control {
  public:
    FoundRow(std::string title, std::string note, std::function<void()> open)
        : title(std::move(title)), note(std::move(note)) {
        on_tap = std::move(open);
    }
    bool focusable() const override { return on_tap && Control::focusable(); }

  private:
    std::string title, note;
    bool on_gesture(const uwd::Gesture& gesture) override { return on_tap && Control::on_gesture(gesture); }
    void draw(uwd::Frame&) override;
};

class CheckRow final : public uwd::Widget {
  public:
    CheckRow(std::string name, std::function<Check()> read, bool wide)
        : name(std::move(name)), read(std::move(read)), wide(wide) {}

  private:
    std::string name;
    std::function<Check()> read;
    bool wide;
    void draw(uwd::Frame&) override;
};
} // namespace helm
