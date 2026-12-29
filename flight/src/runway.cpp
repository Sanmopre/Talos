#include "flight/runway.h"

namespace flight {

namespace {
constexpr double kBefore = 150, kBeyond = 150, kBeside = 40; // m around the pavement that are as level as the runway
}

double Runway::length() const
{
    const Vec3 way = offsetNed(start, end);
    return std::max(1.0, std::hypot(way.x, way.y));
}

double Runway::heading() const
{
    const Vec3 way = offsetNed(start, end);
    return wrap2Pi(std::atan2(way.y, way.x));
}

double Runway::height(double along) const
{
    const double part = clamp(along / length(), 0, 1);
    if (profile.size() < 2) return start.alt + part * (end.alt - start.alt);
    const double at = part * double(profile.size() - 1);
    const auto i = std::min(std::size_t(at), profile.size() - 2);
    return profile[i] + (at - double(i)) * (profile[i + 1] - profile[i]);
}

GeoPoint Runway::at(double along) const
{
    const double way = heading();
    GeoPoint point = moved(start, {along * std::cos(way), along * std::sin(way), 0});
    point.alt = height(along);
    return point;
}

Vec3 Runway::local(const GeoPoint& point) const
{
    const Vec3 off = offsetNed(start, point), way = normalized(offsetNed(start, {end.lat, end.lon, start.alt}));
    const double along = off.x * way.x + off.y * way.y;
    return {along, off.y * way.x - off.x * way.y, point.alt - height(along)};
}

bool Runway::holds(const Vec3& p) const
{
    return p.x > -kBefore && p.x < length() + kBeyond && std::abs(p.y) < 0.5 * width + kBeside;
}

bool Runway::plausible() const
{
    const auto fits = [](const GeoPoint& p) { return std::abs(p.lat) <= 85 && std::abs(p.lon) <= 180 && std::isfinite(p.alt) && std::abs(p.alt) < 6000; };
    if (!fits(start) || !fits(end) || !(width >= 5 && width <= 200)) return false;
    for (const double height : profile)
        if (!std::isfinite(height) || std::abs(height) > 6000) return false;
    const double all = length();
    return all >= 200 && all <= 8000 && displaced >= 0 && displaced < 0.6 * all;
}

} // namespace flight
