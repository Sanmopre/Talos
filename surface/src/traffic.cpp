#include "surface/traffic.h"

#include <algorithm>
#include <array>

namespace surface {

using flight::distance;
using flight::kDeg;
using flight::kKnot;
using flight::kPi;

namespace {

constexpr std::array<const char*, 26> kFirst {"Alba", "Boreal", "Coral", "Delfin", "Estrella", "Faro", "Gaviota", "Horizon", "Isla", "Jade", "Kestrel", "Luna", "Mirador",
                                              "Nordic", "Ocean", "Perla", "Quasar", "Rosa", "Sirena", "Tramontana", "Ulises", "Viento", "Western", "Xebec", "Yara", "Zephyr"};
constexpr std::array<const char*, 20> kSecond {"Azul", "Breeze", "Carrier", "del Mar", "Express", "Fortune", "Grande", "Harmony", "Iris", "Libre",
                                               "Mare", "Nova", "Pioneer", "Queen", "Real", "Spirit", "Star", "Trader", "Vela", "Wave"};
constexpr std::array<const char*, 14> kPorts {"ALGECIRAS", "BARCELONA", "CARTAGENA", "GENOA", "HUELVA", "LISBOA", "MARSEILLE", "PALMA", "ROTTERDAM", "SETUBAL", "TANGER MED", "VALENCIA", "VIGO", "CADIZ"};

// How common each kind is.
double share(int type)
{
    if (type == 30) return 2.2;
    if (type == 36) return 1.6;
    if (type >= 60 && type < 70) return 1;
    if (type >= 70 && type < 80) return 2;
    if (type >= 80 && type < 90) return 1.6;
    return type == 52 ? 0.7 : 0;
}

} // namespace

AisReport papersFor(const Model& m, std::uint32_t number, const std::string& name, const std::string& destination)
{
    AisReport p;
    p.mmsi = 790000000u + number % 10000000u; // 790 to 799 belong to nobody
    p.name = name;
    p.callsign = "TLS" + std::to_string(1000 + number % 9000);
    p.type = m.ship.aisType;
    p.bow = std::round(0.8 * m.length);
    p.stern = std::max(1.0, std::round(0.2 * m.length));
    p.port = std::floor(0.5 * m.beam);
    p.starboard = std::ceil(0.5 * m.beam);
    p.draught = m.ship.draught;
    if (!destination.empty()) p.destination = destination;
    return p;
}

Traffic::Traffic(const std::vector<Model>& models, std::uint32_t seed) : seed_(seed * 2654435761u + 1)
{
    std::copy_if(models.begin(), models.end(), std::back_inserter(models_), [](const Model& m) { return m.vessel && share(m.ship.aisType) > 0; });
}

double Traffic::random()
{
    seed_ = seed_ * 1664525u + 1013904223u;
    return static_cast<double>(seed_ >> 8) / static_cast<double>(1u << 24);
}

GeoPoint Traffic::somewhere(double least, double most)
{
    const double far = radius_ * std::sqrt(least * least + (most * most - least * least) * random()), way = 2 * kPi * random();
    return moved(centre_, {far * std::cos(way), far * std::sin(way), 0});
}

void Traffic::step(double seconds, Surroundings& around)
{
    for (Civilian& c : ships_) c.ship->step(seconds, around);
    ships_.erase(std::remove_if(ships_.begin(), ships_.end(), [&](const Civilian& c) {
        return count_ == 0 || c.ship->lost() || distance(centre_, c.ship->motion().position) > 1.4 * radius_ || (c.ship->task() == Task::hold && c.ship->phase() == "waiting there");
    }), ships_.end());
    if (static_cast<int>(ships_.size()) > count_) ships_.erase(ships_.begin() + count_, ships_.end());
    if (static_cast<int>(ships_.size()) >= count_) {
        fresh_ = false;
        return;
    }
    // At first they are everywhere at once. Later they come in from the edge, one by one.
    if (fresh_) {
        for (int i = 0; i < 4 && static_cast<int>(ships_.size()) < count_; ++i) failed_ = add(around, true) ? 0 : failed_ + 1;
    } else if ((untilNext_ -= seconds) <= 0) {
        untilNext_ = failed_ > 20 ? 10 : 1;
        failed_ = add(around, false) || add(around, true) ? 0 : failed_ + 1;
    }
    nowhere_ = failed_ > 20 && ships_.empty();
    if (failed_ > 20) fresh_ = false;
}

bool Traffic::add(Surroundings& around, bool inside)
{
    if (models_.empty()) return false;
    double sum = 0;
    for (const Model& m : models_) sum += share(m.ship.aisType);
    double pick = sum * random();
    const Model* model = &models_.back();
    for (const Model& m : models_)
        if ((pick -= share(m.ship.aisType)) <= 0) { model = &m; break; }

    const int type = model->ship.aisType;
    const bool small = type == 30 || type == 36 || type == 52, ferry = type >= 60 && type < 70;
    const double room = std::max(small ? 700.0 : 2500.0, 3 * model->length);
    const auto free = [&](const GeoPoint& p) {
        return !around.coast.land(p) && around.coast.away(p, room) >= room && std::none_of(around.others.begin(), around.others.end(), [&](const Other& o) { return o.atSea && distance(o.position, p) < 800 + 3 * model->length; }) &&
               std::none_of(ships_.begin(), ships_.end(), [&](const Civilian& c) { return distance(c.ship->motion().position, p) < 800 + 3 * model->length; });
    };
    const auto look = [&](double least, double most, const GeoPoint* from) -> std::optional<GeoPoint> {
        for (int i = 0; i < 25; ++i) {
            const GeoPoint p = somewhere(least, most);
            if (free(p) && (!from || (distance(*from, p) > 0.3 * radius_ && !around.coast.blocked(*from, p)))) return p;
        }
        return std::nullopt;
    };
    const auto from = inside ? look(0, 1, nullptr) : look(0.95, 1.1, nullptr);
    if (!from) return false;

    std::vector<GeoPoint> route;
    const bool anchored = inside && !small && !ferry && random() < 0.2;
    if (!anchored) {
        const int points = small ? 4 : ferry ? 1 : random() < 0.4 ? 2 : 1;
        GeoPoint last = *from;
        for (int i = 0; i < points; ++i) {
            const bool end = !small && !ferry && i + 1 == points;
            const auto next = end ? look(1.05, 1.3, &last) : look(0, 1, &last);
            if (!next) break;
            route.push_back(last = *next);
        }
        if (route.empty()) return false;
        if (small || ferry) {
            if (route.size() > 1 && around.coast.blocked(route.back(), *from)) route.erase(route.begin() + 1, route.end());
            route.push_back(*from); // and round again
        }
    }

    number_ = (number_ + 1) % 10000;
    const auto word = [&](const auto& list) { return std::string(list[static_cast<std::size_t>(random() * static_cast<double>(list.size()))]); };
    std::string name = word(kFirst) + " " + word(kSecond);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    Civilian c;
    c.papers = papersFor(*model, static_cast<std::uint32_t>(random() * 900) * 10000 + number_, name, small ? "" : word(kPorts));
    const Vec3 way = route.empty() ? Vec3 {-around.sea.wind().x, -around.sea.wind().y, 0} : flight::offsetNed(*from, route.front());
    GeoPoint at = *from;
    at.alt = around.ground.sea(at).value_or(centre_.alt);
    c.ship = std::make_unique<Vessel>("ais_" + std::to_string(c.papers.mmsi), *model, at, std::atan2(way.y, way.x), seed_);
    if (anchored) c.ship->anchor();
    else {
        const double speed = type == 30 ? (random() < 0.5 ? 3.5 * kKnot : model->ship.cruiseSpeed) : model->ship.cruiseSpeed * (0.75 + 0.25 * random());
        c.ship->startAt(speed);
        c.ship->steer(std::atan2(way.y, way.x), speed);
        if (const Reply r = c.ship->followRoute(route, small || ferry, around.coast); !r.accepted) return false;
        c.papers.status = type == 30 && speed < 4 * kKnot ? 7 : type == 36 ? 8 : 0;
    }
    c.ship->takeNews();
    ships_.push_back(std::move(c));
    return true;
}

} // namespace surface
