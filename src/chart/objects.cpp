/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

#include "chart/objects.hpp"
#include "app/units.hpp"
#include "ui/status.hpp"

#include <chart_api/chart/environment.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <tuple>

namespace helm::charts {
namespace {
using api::DepthKind;

// What a class is called, and where it stands among the results. The rest are points, lines or
// areas by their shape, under the name that the chart standard gives them.
struct Kind {
    std::string_view type, words;
    Rank rank;
};
constexpr Kind kinds[]{
    {"Wreck", "wreck", Rank::hazard},
    {"UnderwaterAwashRock", "rock", Rank::hazard},
    {"Obstruction", "obstruction", Rank::hazard},
    {"FoulGround", "foul ground", Rank::hazard},
    {"osea:CoastalRock", "rock", Rank::hazard},
    {"osea:Shoal", "shoal", Rank::hazard},
    {"LateralBuoy", "buoy", Rank::aid},
    {"CardinalBuoy", "cardinal buoy", Rank::aid},
    {"IsolatedDangerBuoy", "isolated danger buoy", Rank::aid},
    {"SafeWaterBuoy", "safe water buoy", Rank::aid},
    {"SpecialPurposeGeneralBuoy", "special buoy", Rank::aid},
    {"EmergencyWreckMarkingBuoy", "wreck buoy", Rank::aid},
    {"InstallationBuoy", "installation buoy", Rank::aid},
    {"LateralBeacon", "beacon", Rank::aid},
    {"CardinalBeacon", "cardinal beacon", Rank::aid},
    {"IsolatedDangerBeacon", "isolated danger beacon", Rank::aid},
    {"SafeWaterBeacon", "safe water beacon", Rank::aid},
    {"SpecialPurposeGeneralBeacon", "special beacon", Rank::aid},
    {"LightAllAround", "light", Rank::aid},
    {"LightSectored", "sector light", Rank::aid},
    {"LightAirObstruction", "obstruction light", Rank::aid},
    {"LightFogDetector", "fog detector light", Rank::aid},
    {"LightVessel", "light vessel", Rank::aid},
    {"LightFloat", "light float", Rank::aid},
    {"FogSignal", "fog signal", Rank::aid},
    {"Daymark", "daymark", Rank::aid},
    {"RadarTransponderBeacon", "racon", Rank::aid},
    {"VirtualAISAidToNavigation", "virtual AIS aid", Rank::aid},
    {"PhysicalAISAidToNavigation", "AIS aid", Rank::aid},
    {"MooringBuoy", "mooring buoy", Rank::point},
    {"AnchorBerth", "anchor berth", Rank::point},
    {"PilotBoardingPlace", "pilot boarding place", Rank::point},
    {"OffshorePlatform", "platform", Rank::point},
    {"Pile", "pile", Rank::point},
    {"Bridge", "bridge", Rank::line},
    {"SpanFixed", "fixed bridge", Rank::line},
    {"SpanOpening", "opening bridge", Rank::line},
    {"CableOverhead", "overhead cable", Rank::line},
    {"CableSubmarine", "submarine cable", Rank::line},
    {"PipelineOverhead", "overhead pipeline", Rank::line},
    {"PipelineSubmarineOnLand", "pipeline", Rank::line},
    {"ShorelineConstruction", "shoreline construction", Rank::line},
    {"NavigationLine", "navigation line", Rank::line},
    {"RecommendedTrack", "recommended track", Rank::line},
    {"FerryRoute", "ferry route", Rank::line},
    {"AnchorageArea", "anchorage", Rank::area},
    {"RestrictedArea", "restricted area", Rank::area},
    {"RestrictedAreaNavigational", "restricted area", Rank::area},
    {"RestrictedAreaRegulatory", "restricted area", Rank::area},
    {"CautionArea", "caution area", Rank::area},
    {"Fairway", "fairway", Rank::area},
    {"CableArea", "cable area", Rank::area},
    {"SubmarinePipelineArea", "pipeline area", Rank::area},
    {"PrecautionaryArea", "precautionary area", Rank::area},
    {"MilitaryPracticeArea", "military practice area", Rank::area},
    {"TrafficSeparationSchemeLanePart", "traffic lane", Rank::area},
    {"SeparationZoneOrLine", "separation zone", Rank::area},
    {"SeaAreaNamedWaterArea", "sea area", Rank::area},
    {"DumpingGround", "dumping ground", Rank::area},
    {"MarineFarmCulture", "marine farm", Rank::area},
};

// Depths, land and records about the chart itself. They say where a tap landed, and are not objects.
constexpr std::string_view grounds[]{
    "DepthArea", "DredgedArea", "UnsurveyedArea", "HighConfidenceDepthArea", "LandArea", "Coastline", "DepthContour",
    "Sounding", "LandElevation", "LandRegion", "River", "Lake", "DataCoverage", "QualityOfBathymetricData",
    "QualityOfNonBathymetricData", "QualityOfSurvey", "NavigationalSystemOfMarks", "LocalDirectionOfBuoyage",
    "SoundingDatum", "VerticalDatumOfData", "UpdateInformation", "TextPlacement", "AdministrationArea",
    "TerritorialSeaArea", "ExclusiveEconomicZone", "ContiguousZone", "MagneticVariation", "HarbourAreaAdministrative",
    "SeabedArea", "SlopeTopline", "SlopingGround", "Vegetation", "IslandGroup"};

std::string_view bare(std::string_view type) {
    return type.starts_with("osea:") ? type.substr(5) : type;
}
bool is(const api::Feature& f, std::string_view type) { return bare(f.objectClass) == type; }
bool ground(const api::Feature& f) {
    return std::ranges::find(grounds, bare(f.objectClass)) != std::end(grounds);
}
// A buoy, and the light on it, are records of their own in the same spot.
bool fitted(const api::Feature& f) {
    constexpr std::string_view types[]{"LightAllAround", "LightSectored", "LightAirObstruction", "LightFogDetector",
                                       "FogSignal", "Daymark", "RadarTransponderBeacon", "RadarReflector", "Retroreflector"};
    return std::ranges::find(types, bare(f.objectClass)) != std::end(types);
}
bool carries(const api::Feature& f) {
    const auto type = bare(f.objectClass);
    return type.ends_with("Buoy") || (type.ends_with("Beacon") && !fitted(f)) || type == "LightVessel" ||
           type == "LightFloat" || type == "Landmark" || type == "Pile" || type == "OffshorePlatform";
}
const Kind* kindOf(const api::Feature& f) {
    const auto found = std::ranges::find(kinds, f.objectClass, &Kind::type);
    return found == std::end(kinds) ? nullptr : found;
}

// "4" and "3, 4" and "[3,4]": the codes of the chart standard.
std::vector<int> codes(const api::Feature& f, std::string_view name) {
    std::vector<int> found;
    for (const auto& a : f.attributes) {
        if (a.name != name) continue;
        for (std::size_t i = 0; i < a.value.size();) {
            if (!std::isdigit(static_cast<unsigned char>(a.value[i]))) {
                ++i;
                continue;
            }
            int code = 0;
            for (; i < a.value.size() && std::isdigit(static_cast<unsigned char>(a.value[i])); ++i)
                if (code < 1000) code = code * 10 + (a.value[i] - '0');
            if (std::ranges::find(found, code) == found.end()) found.push_back(code);
        }
    }
    return found;
}
int code(const api::Feature& f, std::string_view name) {
    const auto all = codes(f, name);
    return all.empty() ? 0 : all.front();
}
template<std::size_t N> std::string_view word(const std::array<std::string_view, N>& words, int code) {
    return code > 0 && code < int(N) ? words[std::size_t(code)] : std::string_view{};
}

// "buoy shape: Can" in the description of the feature
std::string worded(const api::Feature& f, std::string_view label) {
    std::string_view rest = f.description;
    while (!rest.empty()) {
        const auto end = std::min(rest.find('\n'), rest.size());
        const auto line = rest.substr(0, end);
        if (line.starts_with(label) && line.substr(label.size()).starts_with(": "))
            return std::string(line.substr(label.size() + 2));
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return {};
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
std::string capital(std::string text) {
    if (!text.empty()) text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
    // "é" and its neighbors in UTF-8
    if (text.size() > 1 && text[0] == '\xc3' && (text[1] & 0x20)) text[1] = char(text[1] & ~0x20);
    return text;
}
// "HarbourFacility" as "harbour facility"
std::string apart(std::string_view type) {
    std::string out;
    for (const char c : bare(type)) {
        if (std::isupper(static_cast<unsigned char>(c)) && !out.empty() &&
            !std::isupper(static_cast<unsigned char>(out.back())))
            out += ' ';
        out += char(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string colours(const api::Feature& f) {
    constexpr std::array<std::string_view, 14> names{"", "white", "black", "red", "green", "blue", "yellow", "grey",
                                                     "brown", "amber", "violet", "orange", "magenta", "pink"};
    std::vector<std::string> shown;
    for (const int c : codes(f, "colour"))
        if (const auto name = word(names, c); !name.empty()) shown.push_back(tr(name));
    if (shown.empty() || shown.size() > 3) return {};
    std::string out = shown.front();
    for (std::size_t i = 1; i < shown.size(); ++i) out += (i + 1 < shown.size() ? ", " : tr(" and ")) + shown[i];
    return out;
}

// What it is, without its name: "can buoy", "north cardinal beacon", "dangerous wreck".
std::string nounOf(const api::Feature& f) {
    constexpr std::array<std::string_view, 9> buoys{"", "conical buoy", "can buoy", "spherical buoy", "pillar buoy",
                                                    "spar buoy", "barrel buoy", "superbuoy", "ice buoy"};
    constexpr std::array<std::string_view, 5> cardinalBuoys{"", "north cardinal buoy", "east cardinal buoy",
                                                            "south cardinal buoy", "west cardinal buoy"};
    constexpr std::array<std::string_view, 5> cardinalBeacons{"", "north cardinal beacon", "east cardinal beacon",
                                                              "south cardinal beacon", "west cardinal beacon"};
    constexpr std::array<std::string_view, 6> wrecks{"", "non-dangerous wreck", "dangerous wreck",
                                                     "distributed remains of wreck", "wreck showing its mast",
                                                     "wreck showing its hull"};
    std::string_view noun;
    if (is(f, "LateralBuoy") || is(f, "InstallationBuoy")) noun = word(buoys, code(f, "buoyShape"));
    if (is(f, "CardinalBuoy")) noun = word(cardinalBuoys, code(f, "categoryOfCardinalMark"));
    if (is(f, "CardinalBeacon")) noun = word(cardinalBeacons, code(f, "categoryOfCardinalMark"));
    if (is(f, "LateralBeacon") && code(f, "beaconShape") == 3) noun = "beacon tower";
    if (is(f, "Wreck")) noun = word(wrecks, code(f, "categoryOfWreck"));
    if (is(f, "UnderwaterAwashRock")) {
        const int level = code(f, "waterLevelEffect");
        noun = level == 3 ? "underwater rock" : level == 4 ? "rock that covers and uncovers" : level == 5 ? "rock awash" : "rock";
    }
    if (!noun.empty()) return tr(noun);
    // A church is more telling than a landmark, and a marina than a harbour facility.
    const std::pair<std::string_view, std::string_view> telling[]{
        {"Landmark", "category of landmark"}, {"HarbourFacility", "category of harbour facility"},
        {"SmallCraftFacility", "category of small craft facility"}, {"ShorelineConstruction", "category of shoreline construction"},
        {"Building", "function"}, {"AnchorageArea", "category of anchorage"}};
    for (const auto& [type, label] : telling)
        if (is(f, type))
            if (auto text = worded(f, label); !text.empty() && text.size() < 40) return lower(text);
    const auto* kind = kindOf(f);
    return tr(kind ? std::string(kind->words) : apart(f.objectClass));
}

// "7" for "Harbour Channel Buoy 7". Empty if the name is more than a number.
std::string designation(const std::string& name) {
    const auto space = name.rfind(' ');
    const auto last = space == name.npos ? name : name.substr(space + 1);
    if (last.empty() || last.size() > 6) return {};
    const bool digit = std::ranges::any_of(last, [](unsigned char c) { return std::isdigit(c); });
    const bool letters = last.size() <= 2 && std::ranges::all_of(last, [](unsigned char c) { return std::isupper(c); });
    if (!digit && !letters) return {};
    if (space == name.npos) return last;
    const auto rest = lower(name.substr(0, space));
    for (const auto* mark : {"buoy", "beacon", "light", "marker", "tonne", "bake", "bouée", "balise", "boya", "baliza"})
        if (rest.find(mark) != rest.npos) return last;
    return {};
}

// "Fl(2)R 5s" of "Fl(2)R 5s 15m 10M". The rest is among the details.
std::string character(const std::string& light) {
    std::string out;
    for (std::size_t i = 0; i < light.size();) {
        const auto end = std::min(light.find(' ', i), light.size());
        const auto part = light.substr(i, end - i);
        const bool number = !part.empty() && std::isdigit(static_cast<unsigned char>(part[0]));
        if (!number || part.ends_with('s')) out += (out.empty() ? "" : " ") + part;
        i = end + 1;
    }
    return out;
}

std::optional<double> metres(double value, const std::string& unit) {
    if (unit == "m" || unit == "metres" || unit == "meters") return value;
    if (unit == "ft" || unit == "feet") return value * .3048;
    if (unit == "fm" || unit == "fathoms") return value * 1.8288;
    return {};
}
// The value with one decimal at most. Shallower if it has to round.
std::string digits(double metres) {
    const double shown = std::floor(depthScale().show(metres) * 10 + 1e-6) / 10;
    return std::format("{:g}", shown == 0 ? 0 : shown);
}
std::string below(const std::string& datum) {
    return datum.empty() ? ", " + tr("datum unknown") : " " + tr("below {}", ::chart::chartDatumName(datum));
}
std::string above(const std::string& datum) {
    return datum.empty() ? ", " + tr("datum unknown") : " " + tr("above {}", ::chart::chartDatumName(datum));
}

std::string evidence(const api::DepthEvidence& d) {
    if (!d.value) return {};
    const auto value = metres(*d.value, d.units);
    if (!value) return std::format("{:g} {}", *d.value, d.units.empty() ? tr("in unknown units") : d.units);
    if (d.kind == DepthKind::verticalClearance) {
        const auto scale = lengthScale();
        return std::format("{:g} {}", std::floor(scale.show(*value) * 10 + 1e-6) / 10, scale.symbol) + above(d.datum);
    }
    if (*value < 0) return tr("dries {}", depthText(-*value)) + above(d.datum);
    return depthText(*value) + below(d.datum);
}
const api::DepthEvidence* find(const api::Feature& f, std::initializer_list<DepthKind> wanted) {
    for (const auto kind : wanted)
        for (const auto& d : f.depths)
            if (d.kind == kind && d.value) return &d;
    return nullptr;
}

std::string groundOf(const api::Feature& f) {
    if (is(f, "LandArea")) return tr("Land");
    if (is(f, "UnsurveyedArea")) return tr("Not surveyed, depth unknown");
    const auto* range = find(f, {DepthKind::area});
    if (!range) return f.modeled ? tr("Modeled depth, not charted") : "";
    const auto from = metres(*range->value, range->units), to = range->upperValue ? metres(*range->upperValue, range->units) : from;
    if (!from || !to) return tr("Depth {}", evidence(*range));
    if (*to <= 0 && *from < 0) return tr("Dries up to {}", depthText(-*from)) + above(range->datum);
    if (is(f, "DredgedArea")) return tr("Dredged to {}", depthText(*from)) + below(range->datum);
    if (!range->upperValue) return tr("Depth {} or more", depthText(*from)) + below(range->datum);
    if (*from < 0) return tr("Dries {}", depthText(-*from)) + " – " + tr("{} deep", depthText(*to)) + below(range->datum);
    if (*from == *to) return tr("Depth {}", depthText(*from)) + below(range->datum);
    return tr("Depth {}", digits(*from) + "–" + depthText(*to)) + below(range->datum);
}

bool sameSpot(api::GeoPosition a, api::GeoPosition b) {
    return std::abs(a.latitude - b.latitude) < 2e-6 && std::abs(a.longitude - b.longitude) < 2e-6;
}
} // namespace

std::string depthText(double metres) { return digits(metres) + " " + depthScale().symbol; }

Sighting describe(const Seen& seen) {
    const auto& f = seen.feature;
    Sighting out;
    const auto* kind = kindOf(f);
    out.rank = kind ? kind->rank : seen.at.symbol ? Rank::point : Rank::area;
    // The shape decides where a class can have several. WKB gives the type after the byte order.
    if (f.geometryWkb.size() > 4 && out.rank >= Rank::point) {
        const auto type = (f.geometryWkb[0] ? f.geometryWkb[1] : f.geometryWkb[4]) % 10;
        out.rank = type == 1 || type == 4 ? Rank::point : type == 2 || type == 5 ? Rank::line : Rank::area;
    }
    out.position = seen.at.position;
    out.distance = seen.at.distancePixels;
    out.shape = f.geometryWkb;

    const auto noun = nounOf(f), number = designation(f.name);
    const bool lateral = is(f, "LateralBuoy") || is(f, "LateralBeacon") || is(f, "SpecialPurposeGeneralBuoy") ||
                         is(f, "SpecialPurposeGeneralBeacon") || is(f, "InstallationBuoy") || is(f, "MooringBuoy");
    const auto colour = lateral ? colours(f) : "";
    const bool english = tr("buoy") == "buoy"; // Elsewhere the color follows the noun.
    const bool named = !f.name.empty() && number.empty();
    out.title = english && !colour.empty() ? colour + " " + noun : noun;
    if (!number.empty()) out.title += " " + number;
    else if (named && out.rank <= Rank::aid) {
        // "Boston Light" needs no second "light", and a "Channel Buoy" says less than "red can buoy".
        const auto words = lower(f.name);
        if (words.find(noun) != words.npos) out.title = f.name;
        else if (words.find(noun.substr(noun.rfind(' ') + 1)) != words.npos) out.note = f.name;
        else out.title += " " + f.name;
    } else if (named) {
        out.title = f.name;
        if (lower(f.name).find(noun) == std::string::npos) out.note = capital(noun);
    }
    if (!english && !colour.empty()) out.title += ", " + colour;
    out.title = capital(out.title);
    if (!f.light.empty()) out.title += ", " + character(f.light);

    std::string depth;
    if (const auto* least = find(f, {DepthKind::leastDepth, DepthKind::sounding, DepthKind::reportedDepth, DepthKind::clearance})) {
        const auto value = metres(*least->value, least->units);
        depth = value && *value < 0 ? capital(evidence(*least)) : tr("Least depth {}", evidence(*least));
    } else if (const auto* clearance = find(f, {DepthKind::verticalClearance})) {
        depth = tr("Clearance {}", evidence(*clearance));
    } else if (out.rank == Rank::hazard) {
        depth = tr("Depth unknown");
    }
    if (f.modeled) depth += (depth.empty() ? "" : " · ") + tr("modeled, not charted");
    if (!depth.empty()) out.note = out.note.empty() ? depth : out.note + " · " + depth;
    if (!number.empty() && number != f.name) out.note = out.note.empty() ? f.name : f.name + " · " + out.note;

    const auto fact = [&](std::string name, std::string text) {
        if (!text.empty()) out.facts.emplace_back(std::move(name), std::move(text));
    };
    fact(tr("Name"), f.name);
    fact(tr("Light"), f.light);
    for (const auto& d : f.depths) {
        const auto text = evidence(d);
        if (text.empty()) continue;
        const auto name = d.kind == DepthKind::verticalClearance ? tr("Clearance") : d.kind == DepthKind::area ? tr("Depth from") :
                          d.kind == DepthKind::contour ? tr("Contour") : tr("Least depth");
        fact(name, text + (d.uncertain ? " · " + tr("uncertain") : ""));
        if (d.kind == DepthKind::area && d.upperValue)
            if (const auto to = metres(*d.upperValue, d.units)) fact(tr("Depth to"), depthText(*to) + below(d.datum));
    }
    std::string_view rest = f.description;
    while (!rest.empty()) {
        const auto end = std::min(rest.find('\n'), rest.size());
        const auto line = rest.substr(0, end);
        // Depths in the units of the chart would contradict the lines above.
        const bool depthLine = line.starts_with("value of sounding") || line.starts_with("depth range") ||
                               line.starts_with("value of depth contour") || line.find("learance value") != line.npos;
        if (const auto colon = line.find(": "); colon != line.npos && !depthLine && line.substr(colon + 2) != f.name)
            fact(capital(std::string(line.substr(0, colon))), std::string(line.substr(colon + 2)));
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    for (const auto& text : f.supportingText) fact(capital(text.name), text.value);
    fact(tr("Kind"), capital(apart(f.objectClass)));
    auto source = f.chart.cell.empty() ? f.chart.source : f.chart.cell;
    if (!f.chart.edition.empty()) source += " · " + tr("edition {}", f.chart.edition + (f.chart.update.empty() ? "" : "." + f.chart.update));
    fact(tr("Chart"), source);
    if (f.incomplete) fact(tr("Note"), tr("The chart data is incomplete"));
    return out;
}

std::vector<api::PickedPoint> unlit(const std::vector<Seen>& seen) {
    std::vector<api::PickedPoint> spots;
    for (const auto& one : seen) {
        const auto lit = [&](const Seen& other) {
            return !other.feature.light.empty() && sameSpot(one.at.position, other.at.position);
        };
        if (one.at.symbol && carries(one.feature) && std::ranges::none_of(seen, lit)) spots.push_back(one.at);
    }
    return spots;
}

Place describe(const std::vector<Seen>& all, api::GeoPosition position, bool raster) {
    Place place{.position = position, .ground = {}, .objects = {}};
    std::vector<const Seen*> seen;
    std::tuple<double, bool> best;
    for (const auto& one : all) {
        if (!ground(one.feature)) {
            // A line runs on, so the finger can be closer to it than to a symbol.
            if (one.at.symbol || one.at.distancePixels <= lineReach) seen.push_back(&one);
            continue;
        }
        // The area under the finger, not one beside it. A dredged depth is more exact than the area around it.
        const auto words = groundOf(one.feature);
        const std::tuple closeness{one.at.distancePixels, !is(one.feature, "DredgedArea")};
        if (words.empty() || (!place.ground.empty() && closeness >= best)) continue;
        place.ground = words;
        best = closeness;
    }
    if (place.ground.empty()) place.ground = tr(raster ? "Picture chart without object data" : "Depth not charted");

    for (const auto* one : seen) {
        const auto together = [&](const Seen* other) {
            return other != one && one->at.symbol && other->at.symbol && sameSpot(one->at.position, other->at.position);
        };
        const auto& f = one->feature;
        if (fitted(f) && std::ranges::any_of(seen, [&](const Seen* other) { return together(other) && carries(other->feature); }))
            continue; // Told with what carries it.
        auto sighting = describe(*one);
        for (const auto* other : seen) {
            if (!carries(f) || !together(other) || !fitted(other->feature)) continue;
            const auto part = describe(*other);
            if (!other->feature.light.empty()) sighting.title += ", " + character(other->feature.light);
            else sighting.note += (sighting.note.empty() ? "" : " · ") + part.title;
            sighting.distance = std::min(sighting.distance, part.distance);
            for (const auto& fact : part.facts)
                if (std::ranges::find(sighting.facts, fact) == sighting.facts.end()) sighting.facts.push_back(fact);
        }
        place.objects.push_back(std::move(sighting));
    }
    // What the finger is on comes before what it nearly touches. Then danger before convenience.
    const auto order = [](const Sighting& s) {
        const bool touched = s.rank <= Rank::point && s.distance <= underFinger;
        return std::tuple{!touched, s.rank, s.distance};
    };
    std::ranges::stable_sort(place.objects, {}, order);
    return place;
}
} // namespace helm::charts
