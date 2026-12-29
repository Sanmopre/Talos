#pragma once

#include "flight/runway.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace flight {

struct Airport {
    std::string code, iata, name;
    std::string words; // that people may call it by, in small letters without accents
    std::vector<Runway> runways; // both directions of each

    // The middle of its longest runway.
    GeoPoint position() const;
};

// Airports with their runways as they are published, from a file of tools/navdata.js.
class AirportBook {
public:
    // Throws if the file cannot be read.
    void load(const std::string& path);

    // By its code, of ICAO or IATA, in capitals or not. Nothing if there is none.
    const Airport* find(const std::string& code) const;
    // By its code or by words of its name, such as "seville". Of several the nearest to `from`, or else the one with the longest runway;
    // the ones with a runway of `run` metres first. Without any words the nearest that has one.
    const Airport* search(const std::string& words, const std::optional<GeoPoint>& from, double run) const;
    // The ones within `range` metres that have a runway of `runway` metres, the nearest first, at most `most`.
    std::vector<const Airport*> near(const GeoPoint& point, double range, double runway, std::size_t most) const;
    std::size_t size() const { return airports_.size(); }

private:
    std::map<std::string, Airport> airports_;
    std::map<std::string, std::string> codes_; // by the one of IATA
};

// The runway with this name, such as "27R", "9" or "27 right". Without a name the best one: long enough for a run of `run` metres, paved if there is one,
// and into the wind, or else the longest. Nothing if there is none.
const Runway* choose(const Airport& airport, const std::string& name, const Vec3& wind, double run);

} // namespace flight
