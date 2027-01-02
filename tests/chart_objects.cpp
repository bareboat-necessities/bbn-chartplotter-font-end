// Two searchable cells in an offline database. Keep chart internals in the fixture only.
#include "charts/feature_store.hpp"
#include <ogr_geometry.h>
#include <stdexcept>

void writeObjectFixture(const std::filesystem::path& path) {
    chart::FeatureStore store(path);
    for (int n : {1, 2}) {
        const auto id = std::to_string(n);
        const double x = n * .01;
        const OGRPoint point(x, 0.);
        chart::ChartFeature feature;
        feature.sourceId = id;
        feature.type = feature.sourceType = "HarbourFacility";
        feature.attributes.emplace_back("featureName.name", "Marina " + id);
        feature.attributes.emplace_back("categoryOfHarbourFacility", std::vector<std::string>{"5"});
        feature.geometry.resize(point.WkbSize());
        if (static_cast<const OGRGeometry&>(point).exportToWkb(wkbNDR, feature.geometry.data(), wkbVariantIso) != OGRERR_NONE)
            throw std::runtime_error("Cannot serialize test marina");
        feature.bounds = chart::FeatureBounds{x, 0., x, 0.};
        chart::ChartDataset cell;
        cell.metadata.cell = "TEST" + id;
        cell.metadata.compilationScale = 12000;
        cell.features.push_back(std::move(feature));
        store.replace("local", id, "1", cell);
    }
}
