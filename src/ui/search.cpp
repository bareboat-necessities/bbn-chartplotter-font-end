/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// Find charted objects by name or type, the nearest first.
#include "chart/tools.hpp"
#include "ui/status.hpp"

#include <chart_api/chart/coordinates.hpp>
#include <uwd/controls/choices.hpp>
#include <uwd/controls/keyboard.hpp>
#include <uwd/controls/text_input.hpp>
#include <uwd/layout/scroll_view.hpp>

#include <array>
#include <format>

namespace helm {
using namespace uwd;
namespace {
// In the order of chart::ObjectCategory
constexpr std::array categories{"Any type", "Marinas", "Anchorages", "Moorings", "Fuel", "Services", "Slipways",
                                "Locks", "Bridges", "Lights", "Buoys and beacons", "Hazards", "Rescue"};
} // namespace

void Helm::search() {
    auto& s = tools->search;
    s.cancel();
    s.found.reset();
    ui.focus(nullptr); // The results need the room of the keyboard.
    if (!s.category && s.name.empty()) s.message = tr("Enter a name or choose a type");
    else {
        const auto center = ::chart::toGeographic(view().center);
        chart::ObjectRequest request{.name = s.name, .kinds = {}, .near = {center.latitude, center.longitude}, .radiusMeters = {}, .limit = 50};
        if (s.category) request.kinds = chart::objectKinds(static_cast<chart::ObjectCategory>(s.category - 1));
        if (auto task = engine->queries().findObjectsAsync(std::move(request))) s.pending = std::move(task).value();
        s.message = s.pending ? tr("Searching…") : tr("Search unavailable");
    }
    listFound();
}

void Helm::pollSearch() {
    auto& s = tools->search;
    if (!s.pending) return;
    using enum chart::OperationState;
    const auto state = s.pending->operation.state();
    if (state == queued || state == running || state == paused) return;
    const auto result = s.pending->result();
    s.pending.reset();
    s.message.clear();
    if (!result) s.message = tr("Search unavailable");
    else {
        s.found = result.value();
        if (s.found->objects.empty()) s.message = tr("Nothing found");
        else if (s.found->more) s.message = tr("The nearest {}", std::to_string(s.found->objects.size()));
        // A missing result must not look like a missing rock.
        if (s.found->incomplete) s.message += (s.message.empty() ? "" : " · ") + tr("Some charts could not be read");
    }
    listFound();
}

// Changes the list only. The fields keep their focus.
void Helm::listFound() {
    ui.invalidate();
    if (!foundList) return;
    auto& list = *foundList;
    while (!list.children().empty()) list.remove(*list.children().back());
    list.scroll_to(0);
    const auto& s = tools->search;
    if (foundButton) foundButton->set_text(s.pending ? tr("Cancel") : tr("Search"));
    if (!s.message.empty()) list.set_size(list.add<FoundRow>(s.message, "", nullptr), 40);
    if (!s.found) return;
    for (const auto& object : s.found->objects) {
        charts::Seen seen;
        seen.feature.objectClass = object.feature.objectClass;
        seen.feature.name = object.feature.name;
        seen.feature.light = object.light;
        seen.feature.attributes = object.attributes;
        seen.at = {.symbol = true, .position = object.position, .distancePixels = 0, .sounding = {}};
        const auto sighting = charts::describe(seen);
        auto way = distanceScale().text(object.distanceMeters / 1852, 2);
        if (object.bearingTrue) way += std::format(" · {:03.0f}° T", *object.bearingTrue);
        way = tr("{} from the chart center", way);
        if (object.depthMeters) way += " · " + tr("Depth {}", charts::depthText(*object.depthMeters));
        else if (object.clearanceMeters) way += " · " + tr("Clearance {}", lengthScale().text(*object.clearanceMeters));
        else if (!object.feature.name.empty() && !sighting.note.empty()) way = sighting.note + " · " + way;
        list.set_size(list.add<FoundRow>(sighting.title, way, [this, id = object.feature.id, at = object.position] {
            locate(id, at);
        }), 52);
    }
}

// Show a result on the chart, with its card.
void Helm::locate(chart::FeatureId id, chart::GeoPosition at) {
    closeQuery();
    open(Panel::none);
    follow = awaitingFirstFix = false;
    (void)engine->actions().centerOn(at);
    engine->processEvents();
    query.at = middle(area.chart);
    query.position = at;
    query.charted = true;
    query.asked = gpsd::Clock::now();
    readObjects({std::move(id)}, {{.symbol = true, .position = at, .distancePixels = 0, .sounding = {}}});
}

void Helm::addSearch() {
    auto& s = tools->search;
    const auto r = area.body;
    const bool wide = r.width >= 640;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) { p.box(b, 0, t.background); }).set_bounds(r);
    ui.add<HelmButton>("Back", backTitle(tr("Search the charts")), [this] { leave(); })
        .set_bounds({0, r.y + 4, r.width, 50});
    const float half = (r.width - 24) / 2, button = wide ? 130 : half;
    auto& name = ui.add<TextInput>(s.name);
    name.set_bounds({8, r.y + 56, wide ? r.width - 2 * 8 - 2 * (button + 50) + 76 : r.width - 16, 48});
    name.set_placeholder(tr("Name, for example Harbor Light"));
    name.set_max_length(96);
    name.on_change = [&s](std::string_view text) { s.name = text; };
    name.on_submit = [this] { search(); };
    const float row = wide ? r.y + 56 : r.y + 108;
    std::vector<Label> types;
    for (const auto* category : categories) types.emplace_back(tr(category));
    auto& type = ui.add<Dropdown>(std::move(types), s.category);
    const float end = name.bounds().right() + 8;
    type.set_bounds(wide ? Rect{end, row, r.width - 8 - button - 8 - end, 48} : Rect{8, row, half, 48});
    type.on_change = [this, &s](std::size_t chosen) {
        s.category = chosen;
        if (chosen) search(); // A type alone is enough.
    };
    foundButton = &ui.add<Button>(s.pending ? tr("Cancel") : tr("Search"), Button::Style::primary);
    foundButton->set_bounds({r.width - 8 - button, row, button, 48});
    foundButton->on_tap = [this, &s] {
        if (!s.pending) return search();
        s.cancel();
        s.message = tr("Search cancelled");
        listFound();
    };
    const float y = row + 54;
    foundList = &ui.add<ScrollView>();
    foundList->set_gap(4);
    foundList->set_padding(0);
    foundList->set_bounds({8, y, r.width - 16, r.bottom() - y - 4});
    listFound();
    ui.add<Keyboard>();
}
} // namespace helm
