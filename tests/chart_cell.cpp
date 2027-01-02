/*
  Copyright (c) 2027 Mikhail Grushinskiy
*/

// A small ENC cell for tests that need charts on the screen, without downloads.
#include <filesystem>
#include <gdal_priv.h>
#include <memory>
#include <numeric>
#include <ogrsf_frmts.h>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr int node = 110, corner = 120, edge = 130; // S-57 record names

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

class Cell {
    std::unique_ptr<GDALDataset, decltype(&GDALClose)> file{nullptr, GDALClose};
    int nodes{}, corners{}, edges{}, features{};
    using Ints = std::vector<std::pair<std::string, int>>;
    using Reals = std::vector<std::pair<std::string, double>>;
    using Texts = std::vector<std::pair<std::string, std::string>>;

    template<class Fill>
    void write(const char* name, const OGRGeometry* shape, const Ints& numbers, Fill fill) {
        auto* layer = file->GetLayerByName(name);
        require(layer, name);
        const std::unique_ptr<OGRFeature, decltype(&OGRFeature::DestroyFeature)> record(
            OGRFeature::CreateFeature(layer->GetLayerDefn()), &OGRFeature::DestroyFeature);
        for (const auto& [field, value] : numbers) record->SetField(field.c_str(), value);
        fill(*record);
        if (shape) require(record->SetGeometry(shape) == OGRERR_NONE, "Cannot set the shape");
        require(layer->CreateFeature(record.get()) == OGRERR_NONE, "Cannot write the record");
    }

  public:
    struct Shape {
        int primitive; // 1 point, 3 area
        std::vector<int> records;
    };
    Cell(const std::filesystem::path& path, int scale) {
        GDALAllRegister();
        auto* driver = GetGDALDriverManager()->GetDriverByName("S57");
        require(driver, "No S-57 writer");
        const auto compilation = "S57_CSCL=" + std::to_string(scale);
        const char* options[]{compilation.c_str(), "S57_SDAT=12", "S57_EDTN=3", "S57_UPDN=0", "S57_ISDT=20260401", nullptr};
        file.reset(driver->Create(path.string().c_str(), 0, 0, 0, GDT_Unknown, options));
        require(file != nullptr, "Cannot create the cell");
    }
    Shape point(const OGRGeometry& at) {
        write("IsolatedNode", &at, {{"RCNM", node}, {"RCID", ++nodes}, {"RVER", 1}, {"RUIN", 1}}, [](auto&) {});
        return {1, {nodes}};
    }
    // Two edges join the south-west and north-east corners.
    Shape box(double west, double south, double east, double north) {
        const int first = corners + 1;
        for (auto [x, y] : {std::pair{west, south}, {east, north}}) {
            const OGRPoint at(x, y);
            write("ConnectedNode", &at, {{"RCNM", corner}, {"RCID", ++corners}, {"RVER", 1}, {"RUIN", 1}}, [](auto&) {});
        }
        Shape shape{3, {}};
        for (int side : {0, 1}) {
            // Keep to vertices at a distance from the corner, which the nodes supply.
            OGRLineString line;
            if (side) line.addPoint(west, north);
            else line.addPoint(east, south);
            write("Edge", &line, {{"RCNM", edge}, {"RCID", ++edges}, {"RVER", 1}, {"RUIN", 1},
                {"NAME_RCNM_0", corner}, {"NAME_RCID_0", side ? first + 1 : first}, {"ORNT_0", 255}, {"USAG_0", 255},
                {"TOPI_0", 1}, {"MASK_0", 255},
                {"NAME_RCNM_1", corner}, {"NAME_RCID_1", side ? first : first + 1}, {"ORNT_1", 255}, {"USAG_1", 255},
                {"TOPI_1", 2}, {"MASK_1", 255}}, [](auto&) {});
            shape.records.push_back(edges);
        }
        return shape;
    }
    void feature(const char* type, int code, const Shape& shape, const Ints& numbers = {}, const Reals& depths = {},
                 const Texts& texts = {}) {
        const bool area = shape.primitive == 3;
        write(type, nullptr, {{"RCID", ++features}, {"PRIM", shape.primitive}, {"GRUP", area ? 1 : 2}, {"OBJL", code},
                              {"RVER", 1}, {"AGEN", 540}, {"FIDN", features}, {"FIDS", 1}},
              [&](OGRFeature& record) {
            const auto count = int(shape.records.size());
            const auto list = [&](const char* field, int value) {
                record.SetField(field, count, std::vector(shape.records.size(), value).data());
            };
            list("NAME_RCNM", area ? edge : node);
            record.SetField("NAME_RCID", count, shape.records.data());
            list("ORNT", area ? 1 : 255);
            list("USAG", area ? 1 : 255);
            list("MASK", area ? 2 : 255);
            for (const auto& [field, value] : numbers) {
                const int index = record.GetFieldIndex(field.c_str());
                require(index >= 0, field.c_str());
                if (record.GetFieldDefnRef(index)->GetType() == OFTInteger) record.SetField(index, value);
                else record.SetField(index, std::to_string(value).c_str());
            }
            for (const auto& [field, value] : depths) record.SetField(field.c_str(), value);
            for (const auto& [field, value] : texts) record.SetField(field.c_str(), value.c_str());
        });
    }
};
} // namespace

// Open water with soundings, a green can at the center and a shoal to the east.
void writeChartCell(const std::filesystem::path& path, double longitude, double latitude) {
    std::filesystem::create_directories(path.parent_path());
    std::filesystem::remove(path);
    constexpr double reach = .02;
    Cell cell(path, 12000);
    const auto box = [&](double west, double south, double east, double north) {
        return cell.box(longitude + west, latitude + south, longitude + east, latitude + north);
    };
    cell.feature("M_COVR", 302, box(-reach, -reach, reach, reach), {{"CATCOV", 1}});
    cell.feature("DEPARE", 42, box(-reach, -reach, .008, reach), {}, {{"DRVAL1", 10}, {"DRVAL2", 20}});
    cell.feature("DEPARE", 42, box(.008, -reach, reach, reach), {}, {{"DRVAL1", 2}, {"DRVAL2", 5}});
    OGRMultiPoint soundings;
    for (int x = -3; x <= 3; ++x)
        for (int y = -3; y <= 3; ++y)
            if (x || y) {
                const OGRPoint at(longitude + x * .005, latitude + y * .005, x > 1 ? 3.2 : 14 + x);
                soundings.addGeometry(&at);
            }
    cell.feature("SOUNDG", 129, cell.point(soundings));
    const auto buoy = cell.point(OGRPoint(longitude, latitude));
    cell.feature("BOYLAT", 17, buoy, {{"BOYSHP", 2}, {"CATLAM", 1}, {"COLOUR", 4}}, {}, {{"OBJNAM", "Harbour Channel Buoy 7"}});
    cell.feature("LIGHTS", 75, buoy, {{"COLOUR", 4}, {"LITCHR", 2}}, {{"SIGPER", 4}}, {{"SIGGRP", "(1)"}});
}
