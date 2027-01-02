/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "boat_setup.hpp"
#include "wizard_host.hpp"
#include "app/helm.hpp"
#include "emergency.hpp"
#include <chart_api/chart/language.hpp>
#include <ranges>

namespace chart::app::setup {
namespace {
using ui::tr;
using widgets::Click;
constexpr int boatPage = firstHostPage, routesPage = secondHostPage;

struct BoatPages final : WizardPages {
    using Choice = WizardForm::Choice;
    WizardForm &form;
    bool recheck{};

    explicit BoatPages(WizardForm &host) : form(host) {}
    const char *name(int page) const override { return page == boatPage ? "Boat" : "Routes"; }
    std::string icon(int page) const override { return page == boatPage ? typeIcon() : "route"; }
    void resetNavigation() override { recheck = false; }
    void tiles(std::vector<Tile> &cells, bool settings) override {
        const auto name = form.j["vessel"].value("name", "");
        auto edit = [this, settings](int page) {
            return [this, settings, page] {
                recheck = !settings;
                form.single = settings;
                form.go(page);
            };
        };
        cells.push_back({typeIcon(), form.sky, tr("My boat"),
                         name.empty() ? meters(form.profile.vessel().lengthMeters) : name, edit(boatPage)});
        cells.push_back({"route", form.accent, tr("Routes"), "", edit(routesPage)});
    }
    void draw() override {
        form.head(tr(form.step == boatPage ? "My boat" : "Routes"), [this] { back(); });
        form.notices();
        form.reserve();
        if (form.step == boatPage)
            boatPageView();
        else
            routingSettings();
        const bool again = form.single || recheck;
        form.footer(again ? "OK" : tr("Next"), again ? "check-google" : "arrow-right-google", [this] { next(); });
    }
    bool beginDrag(Point) override { return false; }
    void move(Point) override {}
    bool validate(Click) override { return true; }
    void back() override {
        form.go(form.single ? settingsPage : recheck ? readyPage : form.step == routesPage ? boatPage : startPage);
    }
    void next() override {
        if (form.single || recheck)
            back();
        else
            form.go(form.step == boatPage ? routesPage : chartsPage);
    }
    // Keep the exact stored value unless the digits on the screen changed.
    void measure(const std::string &name, const std::string &symbol, double conversion, std::optional<double> value,
                 std::function<void(std::optional<double>)> save, double least = 0) {
        form.edit(
            name + " (" + symbol + ")", value ? trimmed(*value / conversion, 3) : "", true,
            [this, conversion, value, save, least](const std::string &s) {
                if (s.empty())
                    save({});
                else
                    save(form.unchanged() && value ? value : parse(s, least) * conversion);
            });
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
    }
    void boatPageView() {
        const double height = form.bottom - form.top;
        const double tiles = 92;
        const auto name = form.j["vessel"].value("name", ""), type = form.j["vessel"].value("type", "");
        const std::array<std::tuple<std::string, unsigned, std::string, std::string, Click>, 2> cells{
            {{typeIcon(), form.sky, tr("Type"), type.empty() ? "+" : tr(type),
              [this, type] {
                  form.choose(tr("Type"), boatTypes(), [this](auto v) { form.j["vessel"]["type"] = v; }, type, 4);
              }},
             {"edit-google", form.violet, tr("Name"), name.empty() ? "+" : name, [this] { editName(); }}}};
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
            return;
        }
        auto [area, body] = form.panes(height < 280 ? .6 : .64, height - tiles - 8);
        picture(area);
        form.grid(body, 2, form.split() ? 1 : 2, 44, 96, [&](Bounds b, int i) {
            const auto &[symbol, hue, label, value, click] = cells[i];
            form.tile(b, symbol, hue, label, value, click);
        });
    }
};
} // namespace

bool boatWizard(Profile &profile, const api::JobRequest &job, Overrides flags, int step) {
    return wizard(profile, profile.file, job, flags, step,
                  [](WizardForm &host) { return std::make_unique<BoatPages>(host); });
}
} // namespace chart::app::setup

namespace helm {
bool Helm::runSetup(const Launch& launch) {
    namespace setup = chart::setup;
    if (!std::exchange(settings, false) || !launch.profile || !canSetup || chartBusy()) return false;
    // Go back to where the wizard was asked for.
    auto back = trail;
    if (model.panel != Panel::confirmSetup) back.push_back({model.page, model.panel});
    open(Panel::none);
    gesture = {};
    SDL_HideWindow(window);
    hidden = true;
    if (scope) scope->visibility(*engine, false);
    bool showAlarms = false, completed = false, quitRequested = false;
    try {
        auto profile = setup::Profile::read(launch.profile->file);
        for (const auto& edit : unsaved) edit(profile.data);
        chart::JobRequest job;
        job.configuration.storage = launch.storage;
        auto poll = [this]() -> std::string {
            monitor();
            auto entry = topAlarm();
            if (!entry) return {};
            return std::format("{} · {} · {}", events().soundFailed() ? "Sound failed" : "Alarms",
                               events().size(), entry->event.message);
        };
        auto interrupt = [&](const SDL_Event& e) {
            if (e.type == SDL_QUIT) {
                quitRequested = true;
                return true;
            }
            if (e.type != SDL_KEYDOWN || e.key.repeat) return false;
            if (emergencyShortcut(e)) {
                handle(e);
                return true;
            }
            showAlarms = e.key.keysym.sym == SDLK_F8;
            return showAlarms || e.key.keysym.sym == SDLK_F6;
        };
        completed = setup::hostedWizard(profile, profile.file, job, {.directory = launch.packsOverride},
                            profile.complete() ? setup::settingsPage : setup::startPage,
                            [](setup::WizardForm& form) { return std::make_unique<setup::BoatPages>(form); },
                            {poll, interrupt, [&] { showAlarms = true; }});
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Setup failed: %s\n", error.what());
    }
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    hidden = false;
    if (completed) unsaved.clear();
    reloadProfile();
    if (showAlarms) open(Panel::alarms);
    else {
        trail = std::move(back);
        leave();
    }
    rebuild();
    monitor();
    if (quitRequested) {
        // Give the main loop its usual prepareToClose interlock.
        SDL_Event quit{};
        quit.type = SDL_QUIT;
        SDL_PushEvent(&quit);
    }
    return completed;
}
}
