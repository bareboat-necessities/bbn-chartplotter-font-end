#include "boat_setup.hpp"
#include <chart_api/chart/language.hpp>
#include <ranges>

namespace chart::app::setup {
namespace {
using namespace std::string_literals;
using ui::tr;
using widgets::Click;
constexpr int boatPage = firstHostPage, gpsPage = secondHostPage;

struct BoatPages final : WizardPages {
    using Choice = WizardForm::Choice;
    using Sides = WizardForm::Sides;
    WizardForm &form;
    Bounds boat{};
    bool forward{}, starboard{}, confirmed{}, recheck{};
    int gpsFrom = boatPage;

    explicit BoatPages(WizardForm &host) : form(host) {
        const auto v = form.profile.vessel();
        forward = v.antennaForwardMeters.value_or(0) >= 0;
        starboard = v.antennaStarboardMeters.value_or(0) >= 0;
    }
    const char *name(int page) const override { return page == boatPage ? "Boat" : "GPS antenna"; }
    std::string icon(int page) const override { return page == boatPage ? typeIcon() : "satellite-full"; }
    void resetNavigation() override {
        gpsFrom = boatPage;
        recheck = false;
    }
    void tiles(std::vector<Tile> &cells, bool settings) override {
        const auto name = form.j["vessel"].value("name", "");
        cells.push_back({typeIcon(), form.sky, tr("My boat"),
                         name.empty() ? meters(form.profile.vessel().lengthMeters) : name, [this, settings] {
                             recheck = !settings;
                             form.single = settings;
                             form.go(boatPage);
                         }});
        cells.push_back({"satellite-full", form.amber, tr("GPS antenna"), antennaSummary(), [this, settings] {
                             form.single = settings;
                             openGps();
                         }});
        if (settings)
            cells.push_back({"route", form.accent, tr("Routes"), "", [this] { routingSettings(); }});
    }
    void draw() override {
        boat = {};
        if (form.step == boatPage)
            boatPageView();
        else
            antenna();
    }
    bool beginDrag(Point p) override {
        if (!boat.valid() || !widgets::contains({boat.west - 30, boat.south - 24, boat.east + 30, boat.north + 24}, p))
            return false;
        move(p);
        return true;
    }
    void openGps() {
        gpsFrom = form.step;
        form.go(gpsPage);
    }
    void back() override {
        if (form.step == gpsPage)
            form.go(gpsFrom);
        else
            form.go(form.single ? settingsPage : recheck ? readyPage : startPage);
    }
    bool validate(Click retry) override {
        const auto v = form.profile.vessel();
        if (bool(v.antennaForwardMeters) != bool(v.antennaStarboardMeters)) {
            if (form.step != gpsPage)
                openGps();
            form.message = "Required";
            return false;
        }
        return checkHull(std::move(retry));
    }
    void next() override {
        if (!validate([this] { next(); }))
            return;
        if (form.step == boatPage && !form.single && !recheck)
            openGps();
        else if (form.step == gpsPage && gpsFrom == boatPage && !form.single && !recheck)
            form.go(chartsPage);
        else
            back();
    }
    // Keep the exact stored value unless the digits on the screen changed.
    void measure(const std::string &name, const std::string &symbol, double conversion, std::optional<double> value,
                 std::function<void(std::optional<double>)> save, double least = 0, std::optional<Sides> between = {}) {
        form.edit(
            name + " (" + symbol + ")", value ? trimmed(*value / conversion, 3) : "", true,
            [this, conversion, value, save, least](const std::string &s) {
                if (s.empty())
                    save({});
                else
                    save(form.unchanged() && value ? value : parse(s, least) * conversion);
                confirmed = false;
            },
            std::move(between));
    }
    double factor() const { return form.j.at("units").at("dimensions") == "ft" ? .3048 : 1; }
    std::string meters(std::optional<double> v) const {
        return v ? trimmed(*v / factor(), 2) + " " + form.unit() : "+";
    }
    // --- Boat ---

    static const std::vector<Choice> &boatTypes() {
        static const std::vector<Choice> types = {{"Sailing yacht", "ship-sailboat"},
                                                  {"Motor yacht", "ship-yacht"},
                                                  {"Catamaran", "catamaran"},
                                                  {"Motorboat", "ship-highspeed"},
                                                  {"Fishing vessel", "ship-fishing"},
                                                  {"Commercial vessel", "ship-container"},
                                                  {"Inland vessel", "ship-bulkcarrier"},
                                                  {"Other", "ship"}};
        return types;
    }
    std::string typeIcon() const {
        const auto it = std::ranges::find(boatTypes(), form.j.at("vessel").value("type", ""), &Choice::name);
        return it == boatTypes().end() ? "ship-sailboat" : it->icon;
    }
    void editName() {
        form.edit(tr("Name"), form.j["vessel"].value("name", ""), false, [this](auto s) {
            if (s.empty())
                form.j["vessel"].erase("name");
            else
                form.j["vessel"]["name"] = s;
        });
    }
    void editDimension(const std::string &key, const std::string &name) {
        std::optional<double> value;
        if (form.j["vessel"].contains(key))
            value = form.j["vessel"][key].get<double>();
        const bool span = key == "lengthMeters" || key == "beamMeters";
        measure(
            tr(name), form.unit(), factor(), value,
            [this, key](auto v) {
                if (v)
                    form.j["vessel"][key] = *v;
                else
                    form.j["vessel"].erase(key);
            },
            span ? .0001 : 0);
    }
    void routingSettings() {
        form.open(tr("Routes"), [this] {
            const auto speed = form.j["units"].value("speed", "kn");
            const double knots = speed == "km/h" ? 1 / 1.852 : speed == "mph" ? 1 / 1.150779448 : 1;
            auto field = [&](std::string key, std::string name, std::string symbol, unsigned hue, double conversion,
                             std::string label, double least) {
                std::optional<double> value;
                if (form.j["routing"].contains(key))
                    value = form.j["routing"][key].get<double>();
                form.row(
                    tr(name),
                    [=, this] {
                        measure(
                            tr(name), label, conversion, value,
                            [this, key](auto v) {
                                if (v)
                                    form.j["routing"][key] = *v;
                                else
                                    form.j["routing"].erase(key);
                            },
                            least);
                    },
                    false, value ? trimmed(*value / conversion, 2) + " " + label : "+", symbol, hue);
            };
            field("underKeelClearanceMeters", "Under-keel clearance", "depth", form.sky, factor(), form.unit(), 0);
            field("overheadClearanceMeters", "Overhead clearance", "altitude", form.amber, factor(), form.unit(), 0);
            field("cruisingSpeedKnots", "Cruising speed", "speed", form.accent, knots, speed, .0001);
            form.list({form.left, form.top, form.right, form.bottom});
        });
    }
    // An arrow with the number on it. The whole label opens the keypad.
    // At an edge of the picture (-1 or 1) a long name grows away from that edge.
    void dimension(Point c, const std::string &name, std::optional<double> value, unsigned hue, Click click,
                   int side = 0) {
        const double least = form.narrow() ? 92 : 108, height = 42;
        const double width = std::clamp(textWidth(name, 13) + 14, least, 150.);
        c.x -= side * (width - least) / 2;
        const Bounds b{c.x - width / 2, c.y - height / 2, c.x + width / 2, c.y + height / 2};
        form.paint.box(b, {value ? hue : form.amber, form.card, 1.5}, 5, 10);
        form.label({b.west, b.south + 2, b.east, b.south + 19}, name, 13, form.muted());
        form.label({b.west, b.south + 17, b.east, b.north - 1}, meters(value), 17, value ? form.ink : form.amber, true);
        form.press(b, std::move(click));
    }
    void arrow(Point start, Point end, unsigned tint, double thickness = 2) {
        form.stroke({start, end}, tint, thickness, 4);
        double length = std::hypot(end.x - start.x, end.y - start.y);
        if (length < 14)
            return;
        Point delta{(end.x - start.x) * 6 / length, (end.y - start.y) * 6 / length};
        for (Point tip : {start, end}) {
            form.stroke({{tip.x + delta.x - delta.y, tip.y + delta.y + delta.x},
                         tip,
                         {tip.x + delta.x + delta.y, tip.y + delta.y - delta.x}},
                        tint, thickness, 4);
            delta = {-delta.x, -delta.y};
        }
    }
    // The hull from above. Along runs from the stern to the bow, across from port to starboard.
    template <class At> void hullFromAbove(At at) {
        static constexpr std::pair<double, double> profile[] = {{0, .78},   {.2, .94},  {.42, 1},   {.6, .94},
                                                                {.76, .74}, {.88, .46}, {.96, .18}, {1, 0}};
        auto outline = [&](double inset) {
            std::vector<Point> points;
            for (auto [t, half] : profile)
                points.push_back(at(inset + t * (1 - 2.2 * inset), half * (1 - 3 * inset)));
            for (auto [t, half] : profile | std::views::reverse | std::views::drop(1))
                points.push_back(at(inset + t * (1 - 2.2 * inset), -half * (1 - 3 * inset)));
            return points;
        };
        form.shape(outline(0), form.ink, 3, form.accent, 2);
        form.shape(outline(.045), form.blend(form.card, form.ink, 26), 3);
        auto part = [&](double from, double to, double half, unsigned tint) {
            form.shape({at(from, -half), at(to, -half * .8), at(to, half * .8), at(from, half)}, tint, 3);
        };
        part(.09, .3, .5, form.blend(form.card, form.amber, 45));
        part(.38, .66, .52, form.blend(form.card, form.ink, 62));
        part(.6, .64, .4, form.sea);
    }
    void picture(Bounds area) {
        form.paint.box(area, {form.edge(), form.blend(form.bg, form.sky, 9), 1}, 1, 12);
        const auto v = form.profile.vessel();
        const double height = form.tall(area), band = height < 270 ? 44 : 50;
        const double upper = (height - band) * .64, waterline = area.south + upper * .66;
        const double sky0 = area.south + 12, keel = area.south + upper - 6;
        const double x0 = area.west + 34, x1 = area.east - 34;
        const double air = waterline - sky0, under = keel - waterline;
        const auto x = [&](double t) { return x0 + (x1 - x0) * t; };
        const auto type = form.j["vessel"].value("type", "");
        const bool sail = type.empty() || type == "Sailing yacht" || type == "Catamaran";
        form.paint.box({area.west + 1, waterline, area.east - 1, area.south + upper}, {0, form.sea, 0}, 1);
        form.paint.box({area.west + 1, waterline - 1, area.east - 1, waterline + 1}, {0, form.sky, 0}, 4);
        const unsigned dark = form.blend(form.card, form.ink, 45);
        if (sail) {
            form.stroke({{x(.52), waterline - .1 * air}, {x(.52), sky0}}, form.ink, 3, 2);
            form.shape({{x(.505), sky0 + .05 * air}, {x(.505), waterline - .24 * air}, {x(.13), waterline - .24 * air}},
                       form.blend(form.card, form.ink, 88), 2);
            form.shape({{x(.535), sky0 + .1 * air}, {x(.93), waterline - .24 * air}, {x(.535), waterline - .28 * air}},
                       form.coral, 2);
            form.shape(
                {{x(.4), waterline + .2 * under}, {x(.6), waterline + .2 * under}, {x(.56), keel}, {x(.42), keel}},
                dark, 2);
            form.shape({{x(.08), waterline},
                        {x(.13), waterline},
                        {x(.13), waterline + .75 * under},
                        {x(.09), waterline + .75 * under}},
                       dark, 2);
        } else {
            form.stroke({{x(.36), waterline - .7 * air}, {x(.36), sky0}}, form.ink, 3, 2);
            form.stroke({{x(.31), waterline - .86 * air}, {x(.41), waterline - .86 * air}}, form.ink, 3, 2);
            form.shape({{x(.24), waterline - .5 * air},
                        {x(.28), waterline - .72 * air},
                        {x(.48), waterline - .72 * air},
                        {x(.54), waterline - .5 * air}},
                       form.coral, 2);
            form.shape({{x(.12), waterline - .15 * air},
                        {x(.16), waterline - .5 * air},
                        {x(.6), waterline - .5 * air},
                        {x(.72), waterline - .15 * air}},
                       form.blend(form.card, form.ink, 88), 2);
            for (double t : {.22, .34, .46})
                form.paint.box({x(t), waterline - .42 * air, x(t + .08), waterline - .3 * air}, {0, form.sea, 0}, 3, 3);
            form.shape(
                {{x(.1), waterline + .1 * under}, {x(.86), waterline + .1 * under}, {x(.7), keel}, {x(.14), keel}},
                dark, 2);
        }
        form.shape({{x(0), waterline - .17 * air},
                    {x(.5), waterline - .13 * air},
                    {x(1), waterline - .24 * air},
                    {x(.93), waterline + .06 * under},
                    {x(.78), waterline + .34 * under},
                    {x(.2), waterline + .34 * under},
                    {x(.03), waterline + .04 * under}},
                   form.ink, 3, form.accent, 2);
        const double airAt = area.west + (form.narrow() ? 52 : 62), draftAt = area.east - (form.narrow() ? 52 : 62);
        arrow({airAt, sky0}, {airAt, waterline}, form.amber);
        arrow({draftAt, waterline}, {draftAt, keel + 4}, form.sky);
        dimension(
            {airAt, sky0 + air * .42}, tr("Air draft"), v.airDraftMeters, form.amber,
            [this] { editDimension("airDraftMeters", "Air draft"); }, -1);
        dimension(
            {draftAt, waterline + std::max(under / 2, 20.) + 2}, tr("Boat draft"), v.draftMeters, form.sky,
            [this] { editDimension("draftMeters", "Boat draft"); }, 1);

        const double line = area.south + upper + band / 2 + 1;
        arrow({x(0), line}, {x(1), line}, form.accent);
        dimension({x(.5), line}, tr("Length"), v.lengthMeters, form.accent,
                  [this] { editDimension("lengthMeters", "Length"); });

        const double middle = (area.south + upper + band + area.north) / 2;
        const double half = std::min((area.north - area.south - upper - band) / 2 - 8, (x1 - x0) * .19);
        hullFromAbove([&](double along, double across) { return Point{x(along), middle + across * half}; });
        arrow({x(.74), middle - half * .76}, {x(.74), middle + half * .76}, form.coral);
        dimension({x(.74), middle}, tr("Beam"), v.beamMeters, form.coral,
                  [this] { editDimension("beamMeters", "Beam"); });
        // Put the antenna where it is on the deck.
        double along = .24, across = 0;
        const bool placed = v.antennaForwardMeters && v.antennaStarboardMeters;
        if (placed) {
            along = std::clamp(.5 + *v.antennaForwardMeters / v.lengthMeters.value_or(12), -.02, 1.02);
            across = std::clamp(*v.antennaStarboardMeters * 2 / v.beamMeters.value_or(4), -1.1, 1.1);
        }
        const Point at{x(along), middle + across * half};
        form.paint.box({at.x - 17, at.y - 17, at.x + 17, at.y + 17},
                       {placed ? form.bg : form.amber, placed ? form.amber : form.card, 2}, 5, 17);
        form.icon(at, "satellite-full", 22, placed ? form.bg : form.amber);
        form.press({area.west, area.south + upper + band, area.east, area.north}, [this] { openGps(); });
    }
    std::string antennaSummary() const {
        const auto v = form.profile.vessel();
        return v.antennaForwardMeters && v.antennaStarboardMeters ? "✓" : "+";
    }
    void boatPageView() {
        form.head(tr("My boat"), [this] { back(); });
        form.notices();
        form.reserve();
        const bool again = form.single || recheck;
        auto finish = [&] {
            form.footer(again ? "OK" : tr("Next"), again ? "check-google" : "arrow-right-google", [this] { next(); });
        };
        const double height = form.bottom - form.top;
        const bool two = !form.split() && height >= 430;
        const double tiles = two ? 158 : 80;
        const auto name = form.j["vessel"].value("name", ""), type = form.j["vessel"].value("type", "");
        const std::array<std::tuple<std::string, unsigned, std::string, std::string, Click>, 4> cells{
            {{typeIcon(), form.sky, tr("Type"), type.empty() ? "+" : tr(type),
              [this, type] {
                  form.choose(tr("Type"), boatTypes(), [this](auto v) { form.j["vessel"]["type"] = v; }, type, 4);
              }},
             {"edit-google", form.violet, tr("Name"), name.empty() ? "+" : name, [this] { editName(); }},
             {"satellite-full", form.amber, tr("GPS antenna"), antennaSummary(), [this] { openGps(); }},
             {"route", form.accent, tr("Routes"), "", [this] { routingSettings(); }}}};
        if (!form.split() && height - tiles - 8 < 190) {
            // No room for the picture. List its measurements instead.
            const auto v = form.profile.vessel();
            auto size = [&](const char *key, const char *label, std::optional<double> value, const char *symbol,
                            unsigned hue) {
                form.row(
                    tr(label), [this, key, label] { editDimension(key, label); }, false, meters(value), symbol, hue);
            };
            size("lengthMeters", "Length", v.lengthMeters, "arrow-bidirectional-horizontal", form.accent);
            size("beamMeters", "Beam", v.beamMeters, "arrow-bidirectional-horizontal", form.coral);
            size("draftMeters", "Boat draft", v.draftMeters, "depth", form.sky);
            size("airDraftMeters", "Air draft", v.airDraftMeters, "altitude", form.amber);
            for (auto &[symbol, hue, label, value, click] : cells)
                form.row(label, click, false, value, symbol, hue);
            form.list({form.left, form.top, form.right, form.bottom});
            finish();
            return;
        }
        auto [area, body] = form.panes(height < 280 ? .6 : .64, height - tiles - 8);
        picture(area);
        form.grid(body, 4,
                  form.split() ? 1
                  : two        ? 2
                               : 4,
                  44, 96, [&](Bounds b, int i) {
                      const auto &[symbol, hue, label, value, click] = cells[i];
                      if (!form.split() && !two) {
                          form.panel(b);
                          form.icon({b.center().x, b.south + 24}, symbol, 28, hue);
                          form.label({b.west, b.south + 38, b.east, b.north - 2}, label, 13, form.muted());
                          form.press(b, click);
                      } else
                          form.tile(b, symbol, hue, label, value, click);
                  });
        finish();
    }

    // --- GPS antenna ---

    void move(Point p) override {
        const auto v = form.profile.vessel();
        if (!v.lengthMeters || !v.beamMeters)
            return;
        const auto c = boat.center();
        const double reach = *v.lengthMeters * .7, side = *v.beamMeters * .9;
        double a = std::clamp((c.y - p.y) * *v.lengthMeters / (boat.north - boat.south), -reach, reach);
        double b = std::clamp((p.x - c.x) * *v.beamMeters / (boat.east - boat.west), -side, side);
        forward = a >= 0;
        starboard = b >= 0;
        confirmed = false;
        form.j["vessel"]["antennaForwardMeters"] = a;
        form.j["vessel"]["antennaStarboardMeters"] = b;
    }
    // The picture needs the size of the hull. Ask for what is missing.
    void askHull() {
        const auto v = form.profile.vessel();
        if (!v.lengthMeters) {
            editDimension("lengthMeters", "Length");
            form.followUp = [this] {
                if (!form.profile.vessel().beamMeters)
                    editDimension("beamMeters", "Beam");
            };
        } else
            editDimension("beamMeters", "Beam");
    }
    std::optional<double> antennaDistance(bool longitudinal) const {
        const auto v = form.profile.vessel();
        const auto value = longitudinal ? v.antennaForwardMeters : v.antennaStarboardMeters;
        if (!value)
            return {};
        if (longitudinal && v.lengthMeters)
            return *v.lengthMeters / 2 - (forward ? 1 : -1) * *value;
        return std::abs(*value);
    }
    void editAntenna(bool longitudinal) {
        const auto span = longitudinal ? form.profile.vessel().lengthMeters : std::nullopt;
        Sides between = !longitudinal ? Sides{tr("Port"), tr("Starboard"), starboard}
                        : span        ? Sides{tr("Bow"), tr("Stern"), !forward}
                                      : Sides{tr("Forward"), tr("Aft"), !forward};
        measure(
            tr("GPS antenna"), form.unit(), factor(), antennaDistance(longitudinal),
            [this, longitudinal, span](auto v) {
                auto &vessel = form.j["vessel"];
                const char *keys[] = {"antennaStarboardMeters", "antennaForwardMeters"};
                if (!v) {
                    vessel.erase(keys[longitudinal]);
                    return;
                }
                auto &positive = longitudinal ? forward : starboard;
                positive = longitudinal ? !form.second : form.second;
                vessel[keys[longitudinal]] = *v == 0 && !span ? 0. : offset(*v, positive, span);
                // Until told otherwise, the antenna is on the centerline or amidships.
                if (!vessel.contains(keys[!longitudinal]))
                    vessel[keys[!longitudinal]] = 0.;
            },
            0, std::move(between));
    }
    void editElevation() {
        const auto height = form.profile.vessel().antennaElevationMeters;
        measure(
            tr("Antenna elevation"), form.unit(), factor(), height ? std::optional(std::abs(*height)) : std::nullopt,
            [this](auto v) {
                if (v)
                    form.j["vessel"]["antennaElevationMeters"] = form.second && *v != 0 ? -*v : *v;
                else
                    form.j["vessel"].erase("antennaElevationMeters");
            },
            0, Sides{tr("Above waterline"), tr("Below waterline"), height && *height < 0});
    }
    // The hull with a marker to drag.
    void deck(Bounds area, unsigned red, unsigned green) {
        const auto v = form.profile.vessel();
        form.paint.box(area, {form.edge(), form.sea, 1}, 1, 12);
        const Point c = area.center();
        const double l = form.tall(area) / 2 - (form.tall(area) < 220 ? 12 : 30),
                     b = std::min(l * .42, form.wide(area) / 2 - 46);
        boat = {c.x - b, c.y - l, c.x + b, c.y + l};
        hullFromAbove([&](double along, double across) { return Point{c.x + across * b, c.y + l - along * 2 * l}; });
        form.stroke({{c.x, boat.south}, {c.x, boat.north}}, widgets::withAlpha(form.accent, 150), 1, 4);
        form.stroke({{boat.west, c.y}, {boat.east, c.y}}, widgets::withAlpha(form.accent, 150), 1, 4);
        form.label({area.west + 4, area.south + 4, boat.west - 4, area.south + 28}, tr("Port"), 14, red, true);
        form.label({boat.east + 4, area.south + 4, area.east - 4, area.south + 28}, tr("Starboard"), 14, green, true);
        if (form.tall(area) >= 220) {
            form.label({c.x - b, area.south, c.x + b, boat.south}, tr("Bow"), 14, form.ink, true);
            form.label({c.x - b, boat.north, c.x + b, area.north}, tr("Stern"), 14, form.ink, true);
        }
        Point at = c;
        const bool placed = v.antennaForwardMeters && v.antennaStarboardMeters;
        if (placed) {
            at.x += std::clamp(*v.antennaStarboardMeters * 2 / v.beamMeters.value_or(4), -1.8, 1.8) * b;
            at.y -= std::clamp(*v.antennaForwardMeters * 2 / v.lengthMeters.value_or(12), -1.15, 1.15) * l;
            arrow({at.x, forward ? boat.south : boat.north}, at, form.accent);
            if (std::abs(at.x - c.x) > 18)
                arrow({c.x, at.y}, at, starboard ? green : red);
        }
        const double r = 19;
        form.paint.box({at.x - r, at.y - r, at.x + r, at.y + r},
                       {placed ? form.bg : form.amber, placed ? form.amber : form.card, 2.5}, 5, r);
        form.icon(at, "satellite-full", 24, placed ? form.bg : form.amber);
        if (!v.lengthMeters || !v.beamMeters) {
            form.press(area, [this] { askHull(); });
            boat = {};
        }
    }
    void antenna() {
        form.head(tr("GPS antenna"), [this] { back(); });
        const auto v = form.profile.vessel();
        if (form.message.empty() && outside(v))
            form.banner(tr("Outside vessel dimensions"));
        form.notices();
        form.reserve();
        const double height = form.bottom - form.top;
        const bool two = !form.split() && height >= 400;
        // A very small window has no room for the hull. The distances remain.
        const bool drawn = form.split() || height - 120 >= 110;
        auto [area, body] = form.panes(.44, height - (two ? 176 : 112));
        if (!drawn)
            body = {form.left, form.top, form.right, form.bottom};
        const unsigned red = form.coral, green = form.bg == color(32, 14, 21) ? form.accent : color(92, 214, 128);
        if (drawn)
            deck(area, red, green);

        const std::string sideName = tr(starboard ? "Starboard" : "Port");
        const std::string endName = tr(v.lengthMeters ? (forward ? "Bow" : "Stern") : (forward ? "Forward" : "Aft"));
        const auto elevation = v.antennaElevationMeters;
        const auto signedHeight = (elevation && *elevation > 0 ? "+"s : ""s) + meters(elevation);
        struct Cell {
            const char *icon;
            unsigned hue;
            std::string name, value;
            Click click;
        };
        const Cell cells[] = {{"arrow-bidirectional-vertical", form.accent, endName, meters(antennaDistance(true)),
                               [this] { editAntenna(true); }},
                              {"arrow-bidirectional-horizontal", starboard ? green : red, sideName,
                               meters(antennaDistance(false)), [this] { editAntenna(false); }},
                              {"altitude", form.violet, tr("Elevation"), signedHeight, [this] { editElevation(); }}};
        auto center = [this] {
            form.j["vessel"]["antennaForwardMeters"] = 0.;
            form.j["vessel"]["antennaStarboardMeters"] = 0.;
            forward = starboard = true;
            form.checkpoint();
        };
        auto clear = [this] {
            form.j["vessel"].erase("antennaForwardMeters");
            form.j["vessel"].erase("antennaStarboardMeters");
            form.checkpoint();
        };
        const double gap = 8, tools = form.split() ? std::min(64., form.tall(body) * .24) : 48;
        const Bounds upper{body.west, body.south, body.east, body.north - tools - gap};
        form.grid(upper, 3, form.split() ? 1 : 3, 40, two ? 120 : 92, [&](Bounds b, int i) {
            form.tile(b, cells[i].icon, cells[i].hue, cells[i].name, cells[i].value, cells[i].click);
        });
        const double middle = body.center().x,
                     line = form.split() ? std::min(upper.north, body.south + 3 * 100) + gap : upper.north + gap;
        auto action = [&](Bounds b, const char *symbol, unsigned hue, const std::string &name, Click click) {
            form.panel(b);
            const double y = b.center().y;
            form.icon({b.west + 24, y}, symbol, 24, hue);
            form.label({b.west + 40, b.south, b.east - 6, b.north}, name, 16);
            form.press(b, std::move(click));
        };
        action({body.west, line, middle - gap / 2, line + tools}, "center-iec", form.accent, tr("Center"), center);
        action({middle + gap / 2, line, body.east, line + tools}, "delete", form.coral, tr("Clear"), clear);
        const bool returning = form.single || recheck || gpsFrom != boatPage;
        form.footer(returning ? "OK" : tr("Next"), returning ? "check-google" : "arrow-right-google",
                    [this] { next(); });
    }
    // An antenna beyond the hull is rare. Ask once.
    bool checkHull(std::function<void()> then) {
        if (!outside(form.profile.vessel()) || confirmed)
            return true;
        form.choose(tr("Outside hull"), {{"Confirm external antenna", "satellite-full"}}, [this, then](auto) {
            confirmed = true;
            then();
        });
        return false;
    }
};
} // namespace

bool boatWizard(Profile &profile, const api::JobRequest &job, Overrides flags, int step) {
    return wizard(profile, profile.file, job, flags, step,
                  [](WizardForm &host) { return std::make_unique<BoatPages>(host); });
}
} // namespace chart::app::setup
