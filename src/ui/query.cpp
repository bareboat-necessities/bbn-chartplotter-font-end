/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// One touch on the chart: a card for an object, a line for open water, and a
// menu for a long press. Answers arrive later and change widgets in place.
#include "chart/tools.hpp"
#include "ui/status.hpp"

#include <chart_api/chart/coordinates.hpp>
#include <uwd/layout/scroll_view.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <ranges>

namespace helm {
using namespace uwd;
using namespace std::chrono_literals;
using charts::Rank;
using charts::Sighting;

namespace {
constexpr auto lineTime = 10s;      // How long the line for open water stays
constexpr auto patience = 300ms;    // Before it says that it is reading
constexpr std::uint32_t marker = 0xff8f1dd8; // As the chart library marks a search

// The face of the card. Its buttons lie on it.
class CardFace final : public Widget {
  public:
    struct Text {
        std::string title, note, place;
        Level level{Level::info};
    };
    CardFace(std::function<Text()> read, float scale) : read(std::move(read)), s(scale) {}

  private:
    std::function<Text()> read;
    float s;
    void draw(Frame& frame) override {
        auto& p = frame.paint;
        const auto& t = frame.theme;
        const auto b = bounds();
        const auto text = read();
        frame.readout(text.title + ". " + text.note + (text.note.empty() ? "" : ". ") + text.place);
        p.box(b, 12 * s, t.panel, t.blue, 2);
        const float left = b.x + 14 * s, width = b.width - 28 * s;
        // The title goes around the button that closes the card.
        auto title = wrapped(p, text.title, 19 * s, true, width - 44 * s, 2);
        if (const auto comma = text.title.rfind(", "); title.size() > 1 && comma != std::string::npos) {
            // Keep the light in one piece: "Fl R 6s"
            const std::vector parts{text.title.substr(0, comma + 1), text.title.substr(comma + 2)};
            if (std::ranges::all_of(parts, [&](const auto& part) { return p.measure(part, 19 * s, true) <= width - 44 * s; }))
                title = parts;
        }
        float y = b.y + 22 * s;
        for (const auto& line : title) {
            p.text(line, {left, y}, 19 * s, t.text, Align::left, true);
            y += 23 * s;
        }
        y += 1 * s;
        const int room = title.size() > 1 ? 1 : 2;
        for (const auto& line : wrapped(p, text.note, 15 * s, false, width, text.note.empty() ? 0 : room)) {
            p.text(line, {left, y}, 15 * s, text.level >= Level::warning ? ink(text.level, t) : t.text, Align::left);
            y += 20 * s;
        }
        p.text(text.place, {left, y}, 15 * s, t.muted, Align::left, false, width);
    }
};

// Open water: one line over the chart that takes no touches. A narrow chart needs a second one for the position.
class WaterLine final : public Widget {
  public:
    struct Text {
        std::string ground, place, around;
    };
    WaterLine(std::function<Text()> read, std::function<Point()> at, float scale)
        : read(std::move(read)), at(std::move(at)), s(scale) {
        set_touch_enabled(false);
    }

  private:
    std::function<Text()> read;
    std::function<Point()> at;
    float s;
    void draw(Frame& frame) override {
        auto& p = frame.paint;
        const auto& t = frame.theme;
        const auto b = bounds();
        const auto text = read();
        const auto line = text.ground + (text.place.empty() ? "" : "  ·  " + text.place);
        frame.readout(line + (text.around.empty() ? "" : ". " + text.around));
        const float pad = 12 * s, room = b.width - 2 * pad;
        std::vector<std::string> strong{line};
        if (!text.place.empty() && p.measure(line, 16 * s, true) > room) strong = {text.ground, text.place};
        float width = p.measure(text.around, 14 * s);
        for (const auto& words : strong) width = std::max(width, p.measure(words, 16 * s, true));
        width = std::min(width, room) + 2 * pad;
        const float height = (12 + 20 * float(strong.size() + !text.around.empty())) * s;
        const float x = std::clamp(at().x - width / 2, b.x, b.right() - width);
        float y = at().y > middle(b).y ? b.bottom() - height : b.y; // On the side of the point
        p.box({x, y, width, height}, 8 * s, t.panel, t.blue, 1.5f);
        y += 16 * s;
        for (const auto& words : strong) {
            p.text(words, {x + width / 2, y}, 16 * s, t.text, Align::center, true, room);
            y += 20 * s;
        }
        if (!text.around.empty()) p.text(text.around, {x + width / 2, y}, 14 * s, t.muted, Align::center, false, room);
    }
};

// A cross that closes what it is on.
Artwork closeMark(float scale) {
    return [scale](Painter& p, Rect b, const Theme& t) {
        const auto c = middle(b);
        const float r = 7 * scale;
        p.line({c.x - r, c.y - r}, {c.x + r, c.y + r}, 2.2f * scale, t.text);
        p.line({c.x - r, c.y + r}, {c.x + r, c.y - r}, 2.2f * scale, t.text);
    };
}

float shared(Rect a, Rect b) {
    const float w = std::min(a.right(), b.right()) - std::max(a.x, b.x);
    const float h = std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y);
    return w > 0 && h > 0 ? w * h : 0;
}
} // namespace

// The row of a list: a name, and below what counts.
void FoundRow::draw(Frame& frame) {
    auto& p = frame.paint;
    const auto& t = frame.theme;
    const auto b = bounds();
    frame.readout(note.empty() ? title : title + ". " + note);
    if (on_tap) p.box(b, 7, t.face);
    const float y = middle(b).y, width = b.width - (on_tap ? 36 : 20);
    p.text(elide(p, title, 16, on_tap != nullptr, width), {b.x + 12, note.empty() ? y : y - 11}, 16,
           on_tap ? t.text : t.muted, Align::left, on_tap != nullptr);
    if (!note.empty()) p.text(elide(p, note, 14, false, width), {b.x + 12, y + 12}, 14, t.muted, Align::left);
    if (on_tap) {
        p.line({b.right() - 19, y - 6}, {b.right() - 13, y}, 2, t.muted);
        p.line({b.right() - 13, y}, {b.right() - 19, y + 6}, 2, t.muted);
    }
    if (pressed() || hovered()) p.box(b, 7, t.text.with_opacity(pressed() ? .18f : .06f));
    draw_focus(frame, b, 7);
}

// Asking ------------------------------------------------------------------

bool Helm::canQuery() const {
    return !choosingAnchor && !area.chart.empty() && model.page != Page::radar && model.panel == Panel::none &&
           !(tools && chartBusy());
}

void Helm::queryChart(Point at) {
    closeQuery();
    auto& q = query;
    q.at = at;
    q.asked = gpsd::Clock::now();
    q.position = engine->rendering().screenToGeo({at.x, at.y});
    if (!trafficLayer.contacts.tracks.empty())
        if (const auto hits = engine->overlays().pick({at.x, at.y}, 20))
            for (const auto& hit : hits.value())
                if (const auto id = trafficLayer.identity(hit.id); id && std::ranges::find(q.contacts, *id) == q.contacts.end())
                    q.contacts.push_back(*id);
    std::vector<chart::FeatureId> ids;
    std::vector<chart::PickedPoint> points;
    if (auto hit = engine->queries().pick({at.x, at.y}, charts::fingerReach)) {
        if (hit.value().position) q.position = *hit.value().position;
        q.raster = hit.value().raster;
        q.charted = q.raster || !hit.value().features.empty();
        ids = std::move(hit.value().features);
        points = std::move(hit.value().points);
    }
    readObjects(std::move(ids), std::move(points));
}

// The records are in a database, so a worker reads them.
void Helm::readObjects(std::vector<chart::FeatureId> ids, std::vector<chart::PickedPoint> points) {
    auto& q = query;
    q.active = true;
    if (!ids.empty() && ids.size() == points.size()) {
        auto task = engine->queries().async<std::vector<charts::Seen>>(
            [ids = std::move(ids), points = std::move(points)](const chart::Queries& queries, std::stop_token stop)
                -> chart::Result<std::vector<charts::Seen>> {
                std::vector<charts::Seen> seen;
                for (std::size_t i = 0; i < ids.size() && !stop.stop_requested(); ++i)
                    if (auto feature = queries.feature(ids[i], stop)) seen.push_back({std::move(feature).value(), points[i]});
                // The chart may not draw a light, but its buoy still has one.
                for (const auto& at : charts::unlit(seen)) {
                    chart::ObjectRequest lights;
                    lights.kinds = chart::objectKinds(chart::ObjectCategory::lights);
                    lights.near = at.position;
                    lights.radiusMeters = charts::spotMetres;
                    lights.limit = 4;
                    const auto found = queries.findObjects(lights, stop);
                    if (!found) continue;
                    for (const auto& light : found.value().objects)
                        if (auto feature = queries.feature(light.feature.id, stop))
                            seen.push_back({std::move(feature).value(), at});
                }
                if (seen.empty() && !ids.empty()) return chart::Error{chart::ErrorCode::unavailable, "No chart records"};
                return seen;
            });
        if (task) q.reading = std::move(task).value();
        else q.failed = true;
    }
    if (q.reading) return markQuery();
    answerQuery();
}

// All that is known is here. Show it.
void Helm::answerQuery() {
    auto& q = query;
    q.place = charts::describe(q.seen, q.position, q.raster);
    if (q.failed) q.place.ground = tr("The chart data cannot be read");
    else if (!q.charted) q.place.ground = tr("No chart data here");
    q.shown = q.contacts.empty() && q.place.open() ? Query::Shown::line : Query::Shown::card;
    q.until = gpsd::Clock::now() + lineTime;
    markQuery();
    placeQuery();
    if (model.panel == Panel::here) listObjects();
    ui.invalidate();
}

void Helm::pollQuery() {
    auto& q = query;
    if (!q.active) return;
    const auto now = gpsd::Clock::now();
    if (q.reading) {
        using enum chart::OperationState;
        const auto state = q.reading->operation.state();
        if (state == queued || state == running || state == paused) {
            if (q.shown == Query::Shown::nothing && now - q.asked >= patience) {
                q.shown = Query::Shown::line;
                placeQuery();
                ui.invalidate();
            }
            return;
        }
        if (const auto result = q.reading->result()) q.seen = *result.value();
        else q.failed = true;
        q.reading.reset();
        return answerQuery();
    }
    if (q.shown == Query::Shown::line && model.panel == Panel::none && now >= q.until) closeQuery();
}

// When pollQuery() has something to do next.
std::optional<gpsd::Clock::time_point> Helm::queryDeadline() const {
    const auto& q = query;
    if (gesture.held) return *gesture.held + holdTime;
    if (!q.active) return {};
    if (q.reading) return gpsd::Clock::now() + 30ms;
    if (q.shown == Query::Shown::line && model.panel == Panel::none) return q.until;
    return {};
}

void Helm::closeQuery() {
    if (!query.active) return;
    if (query.reading) query.reading->operation.cancel();
    auto& selected = trafficLayer.contacts.selected;
    if (selected && std::ranges::find(query.contacts, *selected) != query.contacts.end()) {
        selected.reset();
        nextTraffic = {};
    }
    query = {};
    markQuery();
    placeQuery();
    ui.invalidate();
}

// A finger that stays on one spot of the chart asks for the menu.
void Helm::pollHold() {
    if (!gesture.held || gpsd::Clock::now() < *gesture.held + holdTime) return;
    gesture.held.reset();
    if (gesture.start) openHere(*gesture.start);
}

// Showing -----------------------------------------------------------------

const Sighting* Helm::shownObject() const {
    const auto& q = query;
    const auto i = q.index - q.contacts.size();
    return q.index >= q.contacts.size() && i < q.place.objects.size() ? &q.place.objects[i] : nullptr;
}

// Mark the object on the chart itself, or else the spot.
void Helm::markQuery() {
    auto& overlays = engine->overlays();
    if (queryGroup) (void)overlays.clear(*queryGroup);
    if (!query.active) return;
    if (!queryGroup) {
        auto group = overlays.createGroup("Query");
        if (!group) return;
        queryGroup = group.value();
    }
    const bool contact = query.shown == Query::Shown::card && query.index < query.contacts.size();
    auto& selected = trafficLayer.contacts.selected;
    if (contact) {
        selected = query.contacts[query.index]; // The traffic layer marks it.
        nextTraffic = {};
        return;
    }
    if (selected && std::ranges::find(query.contacts, *selected) != query.contacts.end()) {
        selected.reset();
        nextTraffic = {};
    }
    chart::DynamicOverlay item;
    item.style.stroke = marker;
    item.style.lineWidthPixels = 3;
    item.policy.pickable = false;
    item.policy.zOrder = 50;
    const auto* object = query.shown == Query::Shown::card ? shownObject() : nullptr;
    const auto spot = object ? object->position : query.position;
    const chart::GeoPoint point{spot.longitude, spot.latitude};
    if (object) {
        constexpr size_t twoPoints = 41; // The shortest line in WKB
        if (object->shape.size() < twoPoints) { // A frame, so the symbol stays in view
            item.style.sizePixels = 46;
            item.style.fill = 0x01ffffff;
            item.geometry = chart::OverlaySymbol{point, 0, chart::OverlayGlyph::diamond};
        } else {
            item.style.sizePixels = 30;
            item.geometry = chart::OverlayHighlight{object->shape};
        }
    } else {
        item.style.sizePixels = 15;
        item.style.lineWidthPixels = 2;
        item.geometry = chart::OverlaySymbol{point, 0, chart::OverlayGlyph::cross};
    }
    (void)overlays.add(*queryGroup, item);
}

std::string Helm::fromBoat(chart::GeoPosition to) const {
    const auto boat = model.position();
    if (!boat) return {};
    const auto way = ::chart::geodesicInverse({boat->longitude, boat->latitude}, {to.longitude, to.latitude});
    const auto bearing = std::fmod(std::round(way.initialBearingDegrees), 360);
    return tr("{} from the boat", distanceScale().text(way.distanceMetres / 1852, 2) + std::format(" · {:03.0f}° T", bearing));
}

// The chart page has these widgets all the time. They only show and move.
void Helm::addQuery() {
    if (model.page == Page::radar) return;
    const float s = area.scale;
    auto& v = queryView;
    v.line = &ui.add<WaterLine>([this] {
        const auto& q = query;
        if (q.reading) return WaterLine::Text{tr("Reading the chart…"), {}, {}};
        std::string around;
        for (const auto& object : q.place.objects | std::views::take(2)) around += (around.empty() ? "" : " · ") + object.title;
        return WaterLine::Text{q.place.ground, positionText(q.position), around};
    }, [this] { return query.at; }, s);
    v.card = &ui.add<CardFace>([this] {
        const auto& q = query;
        if (q.index < q.contacts.size()) {
            const auto [found, level] = trafficSighting(q.contacts[q.index]);
            return CardFace::Text{found.title, found.note, found.facts.empty() ? "" : found.facts.front().second, level};
        }
        const auto* object = shownObject();
        if (!object) return CardFace::Text{};
        // Nobody steers by the distance to an area that they are in.
        const auto place = object->rank == Rank::area ? positionText(q.position) : fromBoat(object->position);
        return CardFace::Text{object->title, object->note, place.empty() ? positionText(object->position) : place, Level::info};
    }, s);
    v.close = &ui.add<HelmButton>("Close", closeMark(s), [this] { closeQuery(); });
    v.details = &ui.add<Button>(tr("Details"));
    v.details->on_tap = [this] { openDetails(); };
    v.next = &ui.add<Button>(tr("Next"));
    v.next->on_tap = [this] {
        query.index = (query.index + 1) % std::max<size_t>(1, query.size());
        markQuery();
        placeQuery();
        ui.invalidate();
    };
    if (query.active) {
        // The units, the window and the view may have changed in the meantime.
        if (!query.reading && !query.seen.empty()) query.place = charts::describe(query.seen, query.position, query.raster);
        const auto at = engine->rendering().geoToScreen(query.position);
        const Point moved{float(at.x), float(at.y)};
        if (area.chart.contains(moved)) query.at = moved;
        else if (!area.chart.contains(query.at)) query.at = middle(area.chart);
    }
    for (Widget* widget : {v.line, v.card, v.close, static_cast<Widget*>(v.details), static_cast<Widget*>(v.next)})
        widget->set_visible(false); // They have no place yet. placeQuery() gives one to what opens.
    placeQuery();
}

// Close to the point, and clear of the point itself and of the buttons.
Rect Helm::queryBounds() const {
    const auto r = area.chart;
    const float s = area.scale, height = 166 * s, margin = 6;
    std::vector<Rect> taken;
    for (const auto& child : ui.children()) {
        const auto* control = dynamic_cast<const Control*>(child.get());
        if (control && control->visible() && control != queryView.close && control != queryView.details &&
            control != queryView.next && shared(control->bounds(), r) > 0)
            taken.push_back(control->bounds());
    }
    if (tools && model.page == Page::chart) taken.push_back({r.x + 9, r.y + 16 + 48 * s, 48, 48}); // The ruler button
    if (const auto boat = model.position()) {
        const auto p = engine->rendering().geoToScreen(*boat);
        taken.push_back({float(p.x) - 20, float(p.y) - 20, 40, 40});
    }
    const bool sheet = area.portrait || r.width < 560 * s;
    const float width = sheet ? r.width - 48 * s - 9 - 3 * margin : 320 * s;
    const Rect point{query.at.x - 30, query.at.y - 30, 60, 60};
    Rect best{r.x + margin, r.bottom() - height - margin, width, height};
    float lowest = std::numeric_limits<float>::max();
    for (float y = r.bottom() - height - margin; y >= r.y + margin; y -= 8)
        for (float x = r.x + margin; x <= r.right() - width - margin; x += 8) {
            const Rect b{x, y, width, height};
            float cost = 40 * shared(b, point);
            for (const auto& other : taken) cost += 4 * shared(b, other);
            // A sheet belongs at the lower edge, and a card beside its object.
            cost += sheet ? r.bottom() - b.bottom() + (x - r.x)
                          : std::hypot(middle(b).x - query.at.x, 1.5f * (middle(b).y - query.at.y));
            if (cost >= lowest) continue;
            lowest = cost;
            best = b;
        }
    return best;
}

void Helm::placeQuery() {
    auto& v = queryView;
    if (!v.card) return;
    const auto& q = query;
    const bool here = q.active && model.panel == Panel::none;
    const bool line = here && q.shown == Query::Shown::line, card = here && q.shown == Query::Shown::card && q.size();
    const auto show = [](Widget* widget, bool visible, Rect bounds) {
        if (visible) widget->set_bounds(bounds);
        widget->set_visible(visible);
    };
    const auto r = area.chart;
    const float s = area.scale;
    {
        const float height = 72 * s, margin = 6, gap = 30 * s;
        float y = q.at.y - gap - height;
        if (q.at.y - gap - 32 * s < r.y + 116 * s) y = q.at.y + gap; // The buttons are up there.
        show(v.line, line, {r.x + margin, std::clamp(y, r.y + margin, r.bottom() - height - margin), r.width - 2 * margin, height});
    }
    const bool opened = card && !v.card->visible();
    const auto b = opened ? queryBounds() : v.card->bounds();
    show(v.card, card, b);
    show(v.close, card, {b.right() - 50 * s, b.y + 2 * s, 48 * s, 48 * s});
    const bool several = q.size() > 1;
    const float pad = 8 * s, width = b.width - 2 * pad, half = (width - pad) / 2, row = b.bottom() - 54 * s;
    show(v.details, card, {b.x + pad, row, several ? half : width, 48 * s});
    show(v.next, card && several, {b.x + 2 * pad + half, row, half, 48 * s});
    if (card && several) v.next->set_text(tr("Next") + std::format(" · {}/{}", q.index + 1, q.size()));
    // The notice gives way, and returns afterwards.
    if (v.notice) {
        auto place = v.noticeHome;
        if (card && shared(b, place) > 0)
            place.y = b.y - place.height - 6 > r.y + 62 * s ? b.y - place.height - 6 : b.bottom() + 6;
        v.notice->set_bounds(place);
    }
}

// More --------------------------------------------------------------------

void Helm::openDetails() {
    auto& q = query;
    if (q.index < q.contacts.size()) {
        overlap = q.contacts;
        std::ranges::rotate(overlap, overlap.begin() + std::ptrdiff_t(q.index));
        trafficLayer.contacts.selected = overlap.front();
        trafficDetails = true;
        trafficMore = false;
        nextTraffic = {};
        return visit(Panel::traffic);
    }
    visit(Panel::details);
}

// Everything that the chart knows about one object.
void Helm::addDetails() {
    const auto* object = shownObject();
    const auto frame = area.body;
    ui.add<Illustration>([](Painter& p, Rect b, const Theme& t) { p.box(b, 0, t.background); }).set_bounds(frame);
    ui.add<HelmButton>("Back", backTitle(object ? object->title : tr("Details")), [this] { leave(); })
        .set_bounds({0, frame.y + 4, frame.width, 50});
    auto& list = ui.add<ScrollView>();
    list.set_gap(4);
    list.set_padding(0);
    list.set_bounds({8, frame.y + 58, frame.width - 16, frame.height - 62});
    pageList = &list;
    listPanel = Panel::details;
    if (!object) return;
    const auto add = [&](const std::string& name, const std::string& text) {
        list.set_size(list.add<FactRow>(name, text, Level::ok), FactRow::height(text, frame.width - 16));
    };
    add(tr("Position"), positionText(object->position));
    if (const auto way = fromBoat(object->position); !way.empty()) add(tr("Distance"), way);
    for (const auto& [name, text] : object->facts) add(name, text);
    list.scroll_to(scrolled[Panel::details]);
}

void Helm::openHere(Point at) {
    if (!canQuery()) return;
    queryChart(at);
    query.menu = true;
    open(Panel::here);
    rebuild();
}

void Helm::leaveHere(std::function<void(chart::GeoPosition)> act) {
    const auto position = query.position;
    show(Page::chart); // The tools work nowhere else.
    closeQuery();
    act(position);
    ui.invalidate();
}

// What's here: everything in reach of the finger, and what one can do there.
void Helm::addHere() {
    const auto r = area.body;
    const bool tall = area.portrait;
    const float margin = 6, width = tall ? r.width - 2 * margin : std::min(430.f, r.width - 2 * margin);
    const float height = tall ? std::min(r.height * .62f, 430.f) : r.height - 2 * margin;
    // The spot stays in view.
    const bool left = !tall && query.at.x > r.x + r.width / 2, top = tall && query.at.y > r.y + r.height / 2;
    const Rect b{left || tall ? r.x + margin : r.right() - width - margin,
                 !tall || top ? r.y + margin : r.bottom() - height - margin, width, height};
    auto& sheet = ui.add<Illustration>([this](Painter& p, Rect b, const Theme& t) {
        p.box(b, 12, t.panel, t.blue, 2);
        p.text(tr("What's here"), {b.x + 14, b.y + 24}, 20, t.text, Align::left, true, b.width - 70);
        const auto& q = query;
        p.text(q.reading ? tr("Reading the chart…") : q.place.ground, {b.x + 14, b.y + 50}, 15, t.text, Align::left, true, b.width - 28);
        p.text(positionText(q.position), {b.x + 14, b.y + 71}, 14, t.muted, Align::left, false, b.width - 28);
    });
    sheet.set_bounds(b);
    ui.add<HelmButton>("Close", closeMark(1), [this] { open(Panel::none); })
        .set_bounds({b.right() - 50, b.y + 2, 48, 48});

    auto& list = ui.add<ScrollView>();
    list.set_gap(4);
    list.set_padding(0);
    list.set_bounds({b.x + 8, b.y + 88, b.width - 16, b.height - 88 - 66});
    hereList = &list;
    for (size_t i = 0; i < query.contacts.size(); ++i) {
        const auto found = trafficSighting(query.contacts[i]).first;
        list.set_size(list.add<FoundRow>(found.title, found.note, [this, i] { showObject(i); }), 52);
    }
    if (!query.reading) listObjects();

    struct Act {
        std::string_view name;
        bool enabled;
        std::function<void()> tap;
    };
    const bool free = tools && !tools->route; // A route that is being followed stays as it is.
    const std::array<Act, 3> acts{{
        {"Add waypoint", free, [this] {
            leaveHere([this](auto at) { tools->planner.mark(*engine, {at.latitude, at.longitude}, true); });
        }},
        {"Measure from here", tools != nullptr, [this] {
            leaveHere([this](auto at) { tools->ruler.start({at.longitude, at.latitude}); });
        }},
        {"Center here", true, [this] {
            leaveHere([this](auto at) {
                follow = awaitingFirstFix = false;
                (void)engine->actions().centerOn(at);
            });
        }}}};
    const float step = (b.width - 12) / 3;
    for (size_t i = 0; i < acts.size(); ++i) {
        auto& button = ui.add<HelmButton>(tr(acts[i].name), [text = tr(acts[i].name), enabled = acts[i].enabled](Painter& p, Rect b, const Theme& t) {
            p.box(b, 8, t.face, t.border, 1);
            const auto color = t.text.with_opacity(enabled ? 1.f : .45f);
            const auto lines = wrapped(p, text, 15, true, b.width - 8, 2);
            float y = middle(b).y - 9.5f * float(lines.size() - 1);
            for (const auto& line : lines) {
                p.text(line, {middle(b).x, y}, 15, color, Align::center, true, b.width - 6);
                y += 19;
            }
        }, acts[i].tap);
        button.set_bounds({b.x + 8 + step * float(i), b.bottom() - 60, step - 4, 52});
        button.set_enabled(acts[i].enabled);
    }
}

// The answer came while the sheet was open, or before.
void Helm::listObjects() {
    if (!hereList) return;
    auto& list = *hereList;
    const auto& q = query;
    for (size_t i = 0; i < q.place.objects.size(); ++i) {
        const auto& object = q.place.objects[i];
        list.set_size(list.add<FoundRow>(object.title, object.note, [this, n = q.contacts.size() + i] { showObject(n); }), 52);
    }
    if (!q.size()) list.set_size(list.add<FoundRow>(tr("No objects here"), "", nullptr), 40);
}

void Helm::showObject(size_t index) {
    query.index = index;
    query.shown = Query::Shown::card;
    query.menu = false;
    open(Panel::none);
    markQuery();
}
} // namespace helm
