#pragma once

#include "surface/ais.h"
#include "surface/vessel.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace surface {

// A civilian ship with its papers.
struct Civilian {
    std::unique_ptr<Vessel> ship;
    AisReport papers;
};

// Civilian ships around a place: some cross it, ferries go to and fro, others fish or lie at anchor. Who leaves is replaced by somebody else.
class Traffic {
public:
    explicit Traffic(const std::vector<Model>& models, std::uint32_t seed = 1);

    // count 0 ends it.
    void set(const GeoPoint& centre, double radius, int count) { centre_ = centre, radius_ = radius, count_ = count; fresh_ = ships_.empty(); }
    int count() const { return count_; }
    const GeoPoint& centre() const { return centre_; }
    double radius() const { return radius_; }

    void step(double seconds, Surroundings& around);

    std::vector<Civilian>& ships() { return ships_; }
    // Whether it was given up to find a place at sea.
    bool nowhere() const { return nowhere_; }

private:
    bool add(Surroundings& around, bool inside);
    double random();
    GeoPoint somewhere(double least, double most);

    std::vector<Model> models_;
    std::vector<Civilian> ships_;
    GeoPoint centre_;
    double radius_ = 0;
    int count_ = 0;
    bool fresh_ = true, nowhere_ = false;
    double untilNext_ = 0;
    int failed_ = 0;
    std::uint32_t seed_, number_ = 0;
};

} // namespace surface
