#pragma once

#include "stl/talos/talos.stl.h"

#include "flight/fleet.h"

#include "rpr/rpr-der_v2.0.xml.h"

#include <cstdint>
#include <memory>
#include <string>

namespace talos {

// The secret answer of each team to Mode 4, 0 to 4094.
struct SecretCodes {
    std::uint16_t blue = 0, red = 0;
};

// Four digits as they are read, such as 7700, to the number that they are in base 8, and back.
std::uint16_t fromDigits(std::uint32_t digits);
std::uint32_t toDigits(std::uint16_t code);

// The transponder of one of our aircraft, for everybody on the signal bus. Those of the teams have the military modes 1, 2 and 4 too, and the
// neutral ones Mode S.
class TransponderEntity final : public rpr::NatoIFFTransponderBase<> {
    SEN_NOCOPY_NOMOVE(TransponderEntity)

public:
    TransponderEntity(const std::string& aircraft, Team team, std::uint16_t number, const SecretCodes& codes);
    ~TransponderEntity() override = default;

    // Copies what the aircraft knows, and lets the pilot do what pilots do by themselves: 7700 in an emergency.
    void show(const flight::Aircraft& aircraft);
    Transponder state() const { return state_; }

    Reply switchTo(TransponderMode mode);
    Reply squawk(std::uint32_t digits);
    Reply ident();

private:
    void tell();

    Transponder state_;
    bool military_;
    std::uint32_t ordered_;   // the code outside of an emergency
    double time_ = 0;         // of the simulation, s
    double identUntil_ = 0;
    double dead_ = 0;         // when the engines went silent, or 0
};

// The transponder that another program publishes for one of its platforms.
class ForeignTransponder {
public:
    // Whether this rpr.IFF is one that answers, and not one that asks.
    static bool is(const sen::Object& iff);

    explicit ForeignTransponder(std::shared_ptr<sen::Object> iff) : iff_(std::move(iff)) {}

    // Whose it is.
    std::string host() const;
    rpr::EntityIdentifierStruct entity() const;
    // `friendly` is the secret answer of our friends.
    Transponder read(std::uint16_t friendly) const;

private:
    template <typename T>
    T get(const char* property) const;

    std::shared_ptr<sen::Object> iff_;
};

} // namespace talos
