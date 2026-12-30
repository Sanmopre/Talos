#pragma once

#include "surface/ais.h"
#include "surface/vessel.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace surface {

// A civilian ship with its papers. Its number does not belong to any country, so nobody takes it for a real one.
struct Civilian {
    std::unique_ptr<Vessel> ship;
    AisReport papers;
};

// The papers for a ship of this model. number: 0 to 9999999.
AisReport papersFor(const Model& model, std::uint32_t number, const std::string& name, const std::string& destination);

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
