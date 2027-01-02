/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// What one touch on the chart says, and what it must not do.
#include "fixture.hpp"
#include "app/launch.hpp"
#include "app/units.hpp"
#include <chart_api/chart/camera.hpp>
#include <chart_api/chart/coordinates.hpp>
#include <array>
#include <cstdlib>
#ifndef CHART_API_CHART_CAMERA_ONLY
#include "chart/objects.hpp"
#endif
#ifdef HELM_CHART_CELL
void writeChartCell(const std::filesystem::path&, double longitude, double latitude);
#endif

namespace {
using namespace helm;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace api = chart_api::chart;

void equal(const std::string& said, std::string_view wanted) {
    if (said != wanted) throw std::runtime_error("\"" + said + "\" is not \"" + std::string(wanted) + "\"");
}

#ifndef CHART_API_CHART_CAMERA_ONLY
void speak(const char* locale) {
#ifdef _WIN32
    CHECK(_putenv_s("LC_ALL", locale) == 0);
#else
    CHECK(setenv("LC_ALL", locale, 1) == 0);
#endif
}

// Words --------------------------------------------------------------------

using api::DepthKind;
charts::Seen seen(std::string type, std::string name, std::vector<api::Attribute> attributes = {}, double away = 0,
                  double longitude = 0) {
    charts::Seen one;
    one.feature.objectClass = std::move(type);
    one.feature.name = std::move(name);
    one.feature.attributes = std::move(attributes);
    one.feature.chart.cell = "US5TEST";
    one.at = {.symbol = true, .position = {0, longitude}, .distancePixels = away, .sounding = {}};
    return one;
}
charts::Seen area(std::string type, std::string name = {}) {
    auto one = seen(std::move(type), std::move(name));
    one.at.symbol = false;
    return one;
}
charts::Seen with(charts::Seen one, DepthKind kind, double value, std::optional<double> upper = {},
                  std::string units = "m", std::string datum = "12") {
    api::DepthEvidence depth{};
    depth.kind = kind;
    depth.value = value;
    depth.upperValue = upper;
    depth.units = std::move(units);
    depth.datum = std::move(datum);
    one.feature.depths.push_back(depth);
    return one;
}
std::string title(const charts::Seen& one) { return charts::describe(one).title; }
std::string note(const charts::Seen& one) { return charts::describe(one).note; }
std::string fact(const charts::Sighting& object, std::string_view name) {
    for (const auto& [key, text] : object.facts)
        if (key == name) return text;
    return {};
}

void names(SDL_Window*) {
    auto buoy = seen("LateralBuoy", "Harbour Channel Buoy 7", {{"buoyShape", "2"}, {"colour", "4"}});
    auto light = seen("LightAllAround", "");
    light.feature.light = "Fl G 4s 5M";
    auto place = charts::describe({light, buoy}, {}, false);
    CHECK(place.objects.size() == 1 && !place.open());
    equal(place.objects[0].title, "Green can buoy 7, Fl G 4s");
    equal(place.objects[0].note, "Harbour Channel Buoy 7");
    equal(fact(place.objects[0], "Light"), "Fl G 4s 5M");
    equal(fact(place.objects[0], "Chart"), "US5TEST");

    const auto unnumbered = seen("LateralBuoy", "Harbour Channel Buoy", {{"buoyShape", "1"}, {"colour", "3,1,3"}});
    equal(title(unnumbered), "Red and white conical buoy");
    equal(note(unnumbered), "Harbour Channel Buoy");
    auto told = unnumbered; // The chart gives the name once more.
    told.feature.description = "buoy shape: Conical\nfeature name: Harbour Channel Buoy";
    const auto facts = charts::describe(told).facts;
    CHECK(std::ranges::count(facts, "Harbour Channel Buoy", &std::pair<std::string, std::string>::second) == 1);
    CHECK(std::ranges::count(facts, "Conical", &std::pair<std::string, std::string>::second) == 1);
    equal(title(seen("LateralBuoy", "", {{"buoyShape", "1"}, {"colour", "[3,1,3]"}})), "Red and white conical buoy");
    equal(title(seen("LateralBuoy", "RW", {})), "Buoy RW");
    equal(title(seen("CardinalBuoy", "Old Rock", {{"categoryOfCardinalMark", "3"}})), "South cardinal buoy Old Rock");
    equal(title(seen("LightAllAround", "Boston Light")), "Boston Light");
    equal(title(seen("Wreck", "", {{"categoryOfWreck", "2"}})), "Dangerous wreck");
    equal(title(seen("osea:CoastalRock", "")), "Rock");
    auto marina = seen("SmallCraftFacility", "Rowes Wharf");
    marina.feature.description = "category of small craft facility: Yacht Club\nstatus: Private";
    equal(title(marina), "Rowes Wharf");
    equal(note(marina), "Yacht club");
    equal(fact(charts::describe(marina), "Status"), "Private");
    equal(title(area("UnknownThingHere")), "Unknown thing here"); // Every class has some name.

    // What stands at another spot keeps its own entry.
    light.at.position.longitude = .001;
    place = charts::describe({light, buoy}, {}, false);
    CHECK(place.objects.size() == 2);

    // Elsewhere the color follows the noun.
    light.at = buoy.at;
    const std::pair<const char*, std::array<const char*, 3>> languages[]{
        {"de_DE.UTF-8", {"Stumpftonne 7, grün, Fl G 4s", "Wrack", "Geringste Tiefe 5.4 m unter MLLW"}},
        {"fr_FR.UTF-8", {"Bouée cylindrique 7, verte, Fl G 4s", "Épave", "Profondeur minimale 5.4 m sous MLLW"}},
        {"es_ES.UTF-8", {"Boya cilíndrica 7, verde, Fl G 4s", "Naufragio", "Profundidad mínima 5.4 m bajo MLLW"}}};
    const auto wreck = with(seen("Wreck", ""), DepthKind::leastDepth, 5.48);
    for (const auto& [name, words] : languages) {
        speak(name);
        equal(charts::describe({light, buoy}, {}, false).objects.at(0).title, words[0]);
        equal(title(wreck), words[1]);
        equal(note(wreck), words[2]);
    }
    speak("C");
}

void depths(SDL_Window*) {
    setUnits({});
    const auto ground = [](const charts::Seen& one, bool raster = false) { return charts::describe({one}, {}, raster).ground; };
    const auto basin = with(area("DepthArea"), DepthKind::area, 10, 20);
    equal(ground(basin), "Depth 10–20 m below MLLW");
    equal(ground(with(area("DepthArea"), DepthKind::area, 30, 60, "ft")), "Depth 9.1–18.2 m below MLLW"); // Never deeper
    equal(ground(with(area("DepthArea"), DepthKind::area, -2, 0)), "Dries up to 2 m above MLLW");
    equal(ground(with(area("DepthArea"), DepthKind::area, -1, 3)), "Dries 1 m – 3 m deep below MLLW");
    equal(ground(with(area("DepthArea"), DepthKind::area, 10, 20, "m", "")), "Depth 10–20 m, datum unknown");
    equal(ground(area("UnsurveyedArea")), "Not surveyed, depth unknown");
    equal(ground(area("LandArea")), "Land");
    equal(ground(area("Fairway")), "Depth not charted");
    equal(ground(area("Fairway"), true), "Picture chart without object data");
    auto modeled = area("DepthArea");
    modeled.feature.modeled = true;
    equal(ground(modeled), "Modeled depth, not charted");

    // The area under the finger counts, not its neighbor. A dredged channel lies over its area.
    auto shoal = with(area("DepthArea"), DepthKind::area, 2, 5);
    shoal.at.distancePixels = 9;
    equal(charts::describe({shoal, basin}, {}, false).ground, "Depth 10–20 m below MLLW");
    const auto dredged = with(area("DredgedArea"), DepthKind::area, 12);
    equal(charts::describe({basin, dredged}, {}, false).ground, "Dredged to 12 m below MLLW");

    const auto rock = with(seen("UnderwaterAwashRock", "", {{"waterLevelEffect", "4"}}), DepthKind::leastDepth, -.6);
    equal(title(rock), "Rock that covers and uncovers");
    equal(note(rock), "Dries 0.6 m above MLLW");
    const auto wreck = with(seen("Wreck", ""), DepthKind::leastDepth, 5.48);
    equal(note(wreck), "Least depth 5.4 m below MLLW");
    equal(note(seen("Wreck", "")), "Depth unknown");
    const auto bridge = with(seen("SpanFixed", "Tobin Bridge"), DepthKind::verticalClearance, 41.1, {}, "m", "16");
    equal(note(bridge), "Fixed bridge · Clearance 41.1 m above MHW");
    setUnits({.depth = Units::Depth::feet, .feet = true});
    equal(ground(basin), "Depth 32.8–65.6 ft below MLLW");
    setUnits({.depth = Units::Depth::fathoms, .feet = true});
    equal(ground(basin), "Depth 5.4–10.9 fm below MLLW");
    setUnits({.depth = Units::Depth::feet, .feet = true});
    equal(note(wreck), "Least depth 17.9 ft below MLLW");
    equal(note(bridge), "Fixed bridge · Clearance 134.8 ft above MHW");
    setUnits({});
}

void order(SDL_Window*) {
    const auto at = [](double away, double longitude, charts::Seen one) {
        one.at.distancePixels = away;
        one.at.position.longitude = longitude;
        return one;
    };
    auto cable = area("CableSubmarine");
    cable.feature.geometryWkb = {1, 2, 0, 0, 0};
    cable.at.distancePixels = 4;
    auto distant = cable;
    distant.at.distancePixels = charts::lineReach + 1;
    const std::vector<charts::Seen> all{area("Fairway"), cable, distant, at(9, .1, seen("Pile", "")),
                                        at(12, .2, seen("LateralBuoy", "")), at(20, .3, seen("Wreck", ""))};
    const auto titles = [](const charts::Place& place) {
        std::string out;
        for (const auto& object : place.objects) out += object.title + "|";
        return out;
    };
    equal(titles(charts::describe(all, {}, false)), "Wreck|Buoy|Pile|Submarine cable|Fairway|");
    auto exact = all;
    exact[3].at.distancePixels = 2; // The finger is right on the pile.
    equal(titles(charts::describe(exact, {}, false)), "Pile|Wreck|Buoy|Submarine cable|Fairway|");
    CHECK(charts::describe({area("Fairway")}, {}, false).open());
    CHECK(!charts::describe({cable}, {}, false).open());

    // Whose light is missing?
    auto light = at(0, .1, seen("LightAllAround", ""));
    light.feature.light = "Fl G 4s";
    std::vector few{at(3, .1, seen("LateralBuoy", "")), at(5, .2, seen("Landmark", "")), at(6, .3, seen("Wreck", ""))};
    CHECK(charts::unlit(few).size() == 2);
    few.push_back(light);
    CHECK(charts::unlit(few).size() == 1);
    CHECK(charts::unlit(few).front().position.longitude == .2);
}
#endif

// Gestures ------------------------------------------------------------------

#ifndef CHART_API_CHART_CAMERA_ONLY
// The line for open water, while it shows.
std::string water(Fixture& f) {
    f.app.render();
    for (const auto& child : f.app.controls().children())
        if (child->visible() && has(child->readout(), "  ·  ") && !dynamic_cast<const uwd::Control*>(child.get()) &&
            !dynamic_cast<const ChartNotice*>(child.get()) && has(child->readout(), "° "))
            return std::string(child->readout());
    return {};
}

void touches(SDL_Window* window) {
    Fixture f{window};
    for (const auto [w, h] : {std::pair{800, 480}, {360, 640}}) {
        f.resize(w, h);
        f.key(SDLK_1);
        const auto chart = f.app.layout().chart;
        const uwd::Point open{chart.x + chart.width * .45f, chart.y + chart.height * .55f};
        const auto none = [&] { return f.app.state().panel == Panel::none && water(f).empty(); };
        CHECK(none());

        // A tap on water without a chart says so in one line, and never opens a panel.
        f.tap(open);
        CHECK(has(water(f), "No chart data here") && f.app.state().panel == Panel::none);

        // The line lets a drag through, and goes with the place.
        const auto before = f.app.view().center;
        f.drag(open, {open.x - 60, open.y - 40});
        CHECK(f.app.view().center != before && none());

        // A pinch is no tap, nor is a finger that was lost.
        f.finger(SDL_FINGERDOWN, open, 1, 900);
        f.finger(SDL_FINGERDOWN, {open.x + 60, open.y}, 2, 850);
        f.finger(SDL_FINGERUP, {open.x + 60, open.y}, 2, 100);
        f.finger(SDL_FINGERUP, open);
        CHECK(none());
        f.finger(SDL_FINGERDOWN, open);
        SDL_Event lost{};
        lost.type = SDL_WINDOWEVENT;
        lost.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        CHECK(f.app.handle(lost));
        f.finger(SDL_FINGERUP, open);
        CHECK(none());
        // A slow drag that returns to its start is no tap and no long press either.
        f.finger(SDL_FINGERDOWN, open, 1, 1500);
        f.finger(SDL_FINGERMOTION, {open.x + 40, open.y}, 1, 800);
        f.finger(SDL_FINGERMOTION, open, 1, 200);
        f.finger(SDL_FINGERUP, open);
        CHECK(none());

        // A long press opens What's here while the finger is still down.
        f.finger(SDL_FINGERDOWN, open);
        eventually(f, [&] { return f.app.state().panel == Panel::here; });
        f.finger(SDL_FINGERUP, open);
        CHECK(f.app.state().panel == Panel::here && f.find("MOB") && f.find("Center here"));
        CHECK(has(f.text("What's here"), "") && f.find("No objects here"));
        // The sheet leaves the place in view.
        for (const auto* name : {"Center here", "Close"}) {
            const auto b = f.find(name)->bounds();
            CHECK(!b.contains(open) && b.x >= 0 && b.right() <= w && b.bottom() <= h);
        }
        f.tap("Close");
        CHECK(none());
        // The same with a screen that was slow: the events tell how long it took.
        f.finger(SDL_FINGERDOWN, open, 1, 1000);
        f.finger(SDL_FINGERUP, open);
        CHECK(f.app.state().panel == Panel::here);
        const auto center = [&] { return ::chart::toGeographic(f.app.view().center); };
        const auto from = center();
        f.tap("Center here");
        CHECK(f.app.state().panel == Panel::none && f.app.state().page == Page::chart);
        CHECK(std::abs(center().longitude - from.longitude) + std::abs(center().latitude - from.latitude) > 1e-5);

        // MOB wins over everything that a touch has opened.
        f.tap(open);
        CHECK(!water(f).empty());
        f.tap("MOB");
        CHECK(f.app.state().panel == Panel::mob && f.app.state().mark && water(f).empty());
        f.key(SDLK_ESCAPE);
        f.app.receive(fix());
        f.key(SDLK_1);
        f.finger(SDL_FINGERDOWN, open, 1, 1000);
        f.finger(SDL_FINGERUP, open);
        f.tap("MOB");
        CHECK(f.app.state().panel == Panel::mob);
        f.key(SDLK_ESCAPE);

        // A status change does not end a long press.
        f.key(SDLK_1);
        f.finger(SDL_FINGERDOWN, open);
        f.app.receive({gpsd::Status::searching});
        f.app.render();
        f.app.receive(fix());
        eventually(f, [&] { return f.app.state().panel == Panel::here; });
        f.finger(SDL_FINGERUP, open);
        f.key(SDLK_ESCAPE);
        CHECK(none());
    }
    f.resize(800, 480);
}
#endif

#ifdef HELM_CHART_CELL
// On a real chart -------------------------------------------------------------

void display(SDL_Window* window) {
    Folder folder;
    Launch launch{.equipment = {.radar = false}};
    launch.storage.cacheDirectory = folder.path / "cache";
    launch.storage.navigationDatabase = folder.path / "routes.sqlite";
    const auto cell = folder.path / "US5TESTB" / "US5TESTB.000";
    writeChartCell(cell, -71.03, 42.35);
    CHECK(SDL_setenv("BBN_CHART_FILE", cell.string().c_str(), 1) == 0);
    setUnits({});
    Fixture f{window, {window, folder.path / "mode", launch}};
    auto& engine = TestAccess::engine(f.app);
    f.app.startGps("off");
    f.key(SDLK_1);
    const auto until = [&](auto check, std::chrono::seconds limit = 30s) {
        const auto end = gpsd::Clock::now() + limit;
        while (f.app.render(), !check()) {
            if (gpsd::Clock::now() > end) {
                std::string all;
                for (const auto& child : f.app.controls().children())
                    if (child->visible() && !child->readout().empty()) all += "\n  " + std::string(child->readout());
                throw std::runtime_error("Too late. It shows" + all);
            }
            SDL_Delay(10);
        }
    };
    const auto at = [&](double north, double east) {
        const auto p = engine.rendering().geoToScreen({42.35 + north, -71.03 + east});
        return uwd::Point{float(p.x), float(p.y)};
    };
    const auto center = [&] {
        (void)engine.actions().centerOn({42.35, -71.03});
        f.app.render();
    };
    const auto boat = fix();
    f.app.receive(boat);

    for (const auto [w, h] : {std::pair{800, 480}, {360, 640}}) {
        SDL_SetWindowSize(window, w, h); // A chart that loads is never idle, as resize() expects.
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.event = SDL_WINDOWEVENT_SIZE_CHANGED;
        CHECK(f.app.handle(event));
        f.app.render();
        center();
        if (w == 800) until([&] { return has(f.text("Status. "), "US5TESTB 1:12"); }, 60s);
        constexpr std::string_view buoy = "Green can buoy 7, Fl G 4s";

        // One tap on a buoy identifies it, next to the finger and without a panel.
        until([&] { // The chart draws first.
            if (!f.text(buoy).empty()) return true;
            f.tap(at(0, 0));
            for (int i = 0; i < 30 && f.text(buoy).empty(); ++i) SDL_Delay(10);
            return !f.text(buoy).empty();
        }, 60s);
        CHECK(f.app.state().panel == Panel::none && f.find("MOB"));
        CHECK(has(f.text(buoy), "Harbour Channel Buoy 7"));
        const auto card = f.starting(buoy)->bounds();
        const auto inside = [&](uwd::Rect b) {
            const auto r = f.app.layout().chart;
            return b.x >= r.x && b.y >= r.y && b.right() <= r.right() && b.bottom() <= r.bottom();
        };
        CHECK(!card.contains(at(0, 0)) && inside(card));
        CHECK(f.covered().empty());

        // The chart moves under the card. The card stays.
        const auto before = f.app.view().center;
        const uwd::Point free{at(0, 0).x, at(0, 0).y + (card.y > at(0, 0).y ? -60.f : 60.f)};
        f.drag(free, {free.x + 30, free.y + 20});
        CHECK(f.app.view().center != before && !f.text(buoy).empty());

        // Details come after, in words, and go back to the card.
        f.tap("Details");
        CHECK(f.app.state().panel == Panel::details && f.find("MOB"));
        CHECK(has(f.scrollTo("Buoy shape:").readout(), "Can") && has(f.scrollTo("Chart:").readout(), "US5TESTB · edition 3"));
        f.tap("Back");
        CHECK(f.app.state().panel == Panel::none && inside(f.starting(buoy)->bounds()) && inside(f.find("Close")->bounds()));
        f.tap("Close");
        CHECK(f.text(buoy).empty());

        // Open water: one line with the depth in the chosen unit. No panel, no card.
        center();
        f.tap(at(-.005, .005));
        until([&] { return has(water(f), "Depth 10–20 m below MLLW"); });
        CHECK(has(water(f), "N") && f.app.state().panel == Panel::none && !f.find("Details"));
        f.tap(at(-.005, .005));
        until([&] { return !water(f).empty(); });
        f.app.render();
        setUnits({});

        // What's here lists the same buoy. It opens its card.
        const auto hold = [&](uwd::Point p) {
            f.finger(SDL_FINGERDOWN, p, 1, 1000);
            f.finger(SDL_FINGERUP, p);
            CHECK(f.app.state().panel == Panel::here);
        };
        hold(at(0, 0));
        until([&] { return f.starting(buoy) != nullptr; });
        CHECK(has(f.text("What's here"), ""));
        f.tap(f.text(buoy));
        CHECK(f.app.state().panel == Panel::none && f.find("Details"));
        f.tap("Close");

        // Measure from here puts the first point there.
        hold(at(-.005, .005));
        const auto place = engine.rendering().screenToGeo({at(-.005, .005).x, at(-.005, .005).y});
        f.tap("Measure from here");
        CHECK(f.app.state().panel == Panel::none && !f.find("Routes"));
        f.key(SDLK_ESCAPE);
        CHECK(f.find("Routes"));
        // Add waypoint opens the route planner with it.
        hold(at(-.005, .005));
        f.tap("Add waypoint");
        CHECK(f.app.state().panel == Panel::none && !f.find("Routes"));
        f.key(SDLK_ESCAPE);
        f.app.render();
        if (!f.find("Routes")) f.key(SDLK_ESCAPE);
        CHECK(f.find("Routes"));

        // Center here.
        hold(at(-.005, .005));
        f.tap("Center here");
        const auto now = ::chart::toGeographic(f.app.view().center);
        CHECK(std::abs(now.longitude - place.longitude) < 2e-5 && std::abs(now.latitude - place.latitude) < 2e-5);
        center();

        // Search finds it by name, far from the screen center, and shows its card.
        (void)engine.actions().centerOn({42.345, -71.035});
        f.tap("Search");
        CHECK(f.app.state().panel == Panel::search && f.find("MOB"));
        f.tap("Search");
        CHECK(f.find("Enter a name or choose a type"));
        f.tap("Back");
        CHECK(f.app.state().panel == Panel::none);

        if (w == 800) continue;
        // One touch on MOB is enough over a card, and the card makes room.
        center();
        f.tap(at(0, 0));
        until([&] { return !f.text(buoy).empty(); });
        f.tap("MOB");
        CHECK(has(f.text("Status. "), "MOB ACTIVE") && f.text(buoy).empty());
    }
}
#endif
} // namespace

int main(int argc, char** argv) {
#ifdef CHART_API_CHART_CAMERA_ONLY
    return runTests(argc, argv, {}, nullptr);
#else
    return runTests(argc, argv, {names, depths, order, touches},
#ifdef HELM_CHART_CELL
                    display
#else
                    nullptr
#endif
    );
#endif
}
