#include "surface/coast.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace surface {

namespace {

constexpr int kPerDegree = 4; // cells
constexpr int kRows = 180 * kPerDegree, kColumns = 360 * kPerDegree;
constexpr double kMetres = 111320;

int rowOf(double lat) { return std::clamp(static_cast<int>((lat + 90) * kPerDegree), 0, kRows - 1); }
int columnOf(double lon) { return std::clamp(static_cast<int>((lon + 180) * kPerDegree), 0, kColumns - 1); }
double middle(int index, double from) { return from + (index + 0.5) / kPerDegree; }

double side(double ax, double ay, double bx, double by, double px, double py) { return (bx - ax) * (py - ay) - (by - ay) * (px - ax); }

// Whether two lines cross. An end that lies exactly on the other line counts for one of its sides.
bool cross(double ax, double ay, double bx, double by, double cx, double cy, double dx, double dy)
{
    return (side(ax, ay, bx, by, cx, cy) > 0) != (side(ax, ay, bx, by, dx, dy) > 0) && (side(cx, cy, dx, dy, ax, ay) > 0) != (side(cx, cy, dx, dy, bx, by) > 0);
}

} // namespace

const Coast::Cell& Coast::cell(int row, int column) const { return cells_[static_cast<std::size_t>(row) * kColumns + static_cast<std::size_t>(column)]; }

void Coast::load(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read the coasts in " + path);
    edges_.clear();
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream numbers(line);
        double x = 0, y = 0, lastX = 0, lastY = 0;
        bool first = true;
        for (double dx = 0, dy = 0; numbers >> dx >> dy; first = false) {
            x += dx;
            y += dy;
            if (!first) edges_.push_back({static_cast<float>(lastX / 1000), static_cast<float>(lastY / 1000), static_cast<float>(x / 1000), static_cast<float>(y / 1000)});
            lastX = x;
            lastY = y;
        }
    }
    if (edges_.empty()) throw std::runtime_error("there are no coasts in " + path);

    // Every cell that the box of an edge touches gets it.
    cells_.assign(static_cast<std::size_t>(kRows) * kColumns, {});
    const auto each = [&](const Edge& e, auto&& act) {
        for (int r = rowOf(std::min(e.y1, e.y2)); r <= rowOf(std::max(e.y1, e.y2)); ++r)
            for (int c = columnOf(std::min(e.x1, e.x2)); c <= columnOf(std::max(e.x1, e.x2)); ++c) act(cells_[static_cast<std::size_t>(r) * kColumns + static_cast<std::size_t>(c)]);
    };
    for (const Edge& e : edges_) each(e, [](Cell& cell) { ++cell.count; });
    std::uint32_t total = 0;
    for (Cell& cell : cells_) {
        cell.first = total;
        total += std::exchange(cell.count, 0);
    }
    list_.resize(total);
    for (std::uint32_t i = 0; i < edges_.size(); ++i) each(edges_[i], [&](Cell& cell) { list_[cell.first + cell.count++] = i; });

    // The middles of a row of cells: land lies between the first and the second coast from the west, and so on.
    std::vector<std::vector<double>> meets(kRows);
    for (const Edge& e : edges_)
        for (int r = rowOf(std::min(e.y1, e.y2)); r <= rowOf(std::max(e.y1, e.y2)); ++r) {
            const double y = middle(r, -90);
            if ((e.y1 > y) != (e.y2 > y)) meets[static_cast<std::size_t>(r)].push_back(e.x1 + (y - e.y1) / (e.y2 - e.y1) * (e.x2 - e.x1));
        }
    for (int r = 0; r < kRows; ++r) {
        auto& row = meets[static_cast<std::size_t>(r)];
        std::sort(row.begin(), row.end());
        std::size_t passed = 0;
        for (int c = 0; c < kColumns; ++c) {
            while (passed < row.size() && row[passed] < middle(c, -180)) ++passed;
            cells_[static_cast<std::size_t>(r) * kColumns + static_cast<std::size_t>(c)].land = passed % 2 == 1;
        }
    }
}

bool Coast::land(const GeoPoint& at) const
{
    if (cells_.empty()) return false;
    const int r = rowOf(at.lat), c = columnOf(at.lon);
    const Cell& here = cell(r, c);
    bool land = here.land;
    const double x = middle(c, -180), y = middle(r, -90);
    for (std::uint32_t i = 0; i < here.count; ++i) {
        const Edge& e = edges_[list_[here.first + i]];
        if (cross(x, y, at.lon, at.lat, e.x1, e.y1, e.x2, e.y2)) land = !land;
    }
    return land;
}

double Coast::away(const GeoPoint& at, double most) const
{
    if (cells_.empty()) return most;
    const double wide = std::max(0.02, std::cos(at.lat * flight::kDeg)) * kMetres, reachY = most / kMetres, reachX = most / wide;
    double best = most * most;
    for (int r = rowOf(at.lat - reachY); r <= rowOf(at.lat + reachY); ++r)
        for (int c = columnOf(at.lon - reachX); c <= columnOf(at.lon + reachX); ++c) {
            const Cell& here = cell(r, c);
            for (std::uint32_t i = 0; i < here.count; ++i) {
                const Edge& e = edges_[list_[here.first + i]];
                const double ax = (e.x1 - at.lon) * wide, ay = (e.y1 - at.lat) * kMetres, bx = (e.x2 - e.x1) * wide, by = (e.y2 - e.y1) * kMetres;
                const double long2 = bx * bx + by * by, t = long2 > 0 ? std::clamp(-(ax * bx + ay * by) / long2, 0.0, 1.0) : 0;
                const double x = ax + t * bx, y = ay + t * by;
                best = std::min(best, x * x + y * y);
            }
        }
    return std::sqrt(best);
}

bool Coast::blocked(const GeoPoint& from, const GeoPoint& to, double* until) const
{
    if (cells_.empty()) return false;
    const double whole = flight::distance(from, to);
    // Along the way in pieces shorter than a cell. The edges near each piece are in the cells of its two ends and those between them.
    const int pieces = std::max(1, static_cast<int>(std::ceil(whole / 5000)));
    double turn = to.lon - from.lon;
    if (turn > 180) turn -= 360;
    if (turn < -180) turn += 360;
    const auto at = [&](int i) { return GeoPoint {from.lat + (to.lat - from.lat) * i / pieces, from.lon + turn * i / pieces, 0}; };
    for (int i = 0; i < pieces; ++i) {
        const GeoPoint a = at(i), b = at(i + 1);
        double nearest = 2;
        for (int r = rowOf(std::min(a.lat, b.lat)); r <= rowOf(std::max(a.lat, b.lat)); ++r)
            for (int c = columnOf(std::min(a.lon, b.lon)); c <= columnOf(std::max(a.lon, b.lon)); ++c) {
                const Cell& here = cell(r, c);
                for (std::uint32_t k = 0; k < here.count; ++k) {
                    const Edge& e = edges_[list_[here.first + k]];
                    if (!cross(a.lon, a.lat, b.lon, b.lat, e.x1, e.y1, e.x2, e.y2)) continue;
                    const double before = side(e.x1, e.y1, e.x2, e.y2, a.lon, a.lat), after = side(e.x1, e.y1, e.x2, e.y2, b.lon, b.lat);
                    nearest = std::min(nearest, before / (before - after));
                }
            }
        if (nearest > 1.5) continue;
        if (until) *until = whole * (i + nearest) / pieces;
        return true;
    }
    return false;
}

} // namespace surface
