#pragma once

#include "flight/math.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace flight {

class Aircraft;

// A place on a ship: metres to the right of its middle, ahead of it, and above its deck.
struct ShipPoint {
    double right = 0, ahead = 0, above = 0;
};

// The deck at one moment: a level-ish plane that moves. What a wheel needs to know to stand on it.
struct DeckPlane {
    GeoPoint middle;                // of the ship, at the height of the deck there
    double heading = 0;             // rad
    double north = 0, east = 0;     // m that it rises for each metre to the north and to the east
    Vec3 velocity;                  // NED, m/s, of its middle
    double northRate = 0, eastRate = 0; // 1/s, how fast those slopes change

    // Metres above sea level, `offset` metres north and east of the middle.
    double height(const Vec3& offset) const { return middle.alt + north * offset.x + east * offset.y; }
    Vec3 velocityAt(const Vec3& offset) const { return velocity - Vec3{0, 0, northRate * offset.x + eastRate * offset.y}; }
    Vec3 up() const { return normalized(Vec3{-north, -east, -1}); } // NED
};

// Where the deck is, learned from single heights that somebody outside measures at points that move with the ship. The waves heave,
// pitch and roll it, so this keeps how fast each of the three changes, and can tell where the deck is between two answers.
class DeckSense {
public:
    void reset(double height);
    void advance(double seconds);
    // The deck was this high there, `age` seconds ago. Returns false if that cannot be the deck, such as a person who walks there.
    bool learn(double right, double ahead, double height, double age);

    double height(double right, double ahead) const { return x_[0] + right * x_[1] + ahead * x_[2]; }
    double rise(double right, double ahead) const { return x_[3] + right * x_[4] + ahead * x_[5]; } // m/s
    double slopeRight() const { return x_[1]; }
    double slopeAhead() const { return x_[2]; }
    double slopeRightRate() const { return x_[4]; }
    double slopeAheadRate() const { return x_[5]; }
    double error() const; // m, how well it knows the height of the middle
    bool known() const { return known_; } // whether anybody has told it yet

private:
    // A Kalman filter: height, slope to the right, slope ahead, and how fast those change.
    std::array<double, 6> x_{};
    std::array<std::array<double, 6>, 6> p_{};
    bool known_ = false;
    int strange_ = 0; // answers that did not fit, less those that did
    std::vector<std::array<double, 3>> first_; // right, ahead, height: what it was told before it knew

    bool begin(double right, double ahead, double height);
};

// An aircraft carrier of the Nimitz class with what works on its deck: four catapults with their jet blast deflectors, and four wires.
// The sizes are those of tools/carrier of Iris, whose model of CVN-68 has the same origin: the middle of the ship at the waterline.
class Carrier {
public:
    static constexpr double kDeck = 18.6;   // m above the water
    static constexpr int kCatapults = 4, kWires = 4;
    static constexpr double kAngle = 10.04 * kDeg; // of the landing deck, to the left
    static constexpr double kGlide = 3.5 * kDeg;
    static constexpr double kTouch = 72;    // m from the ramp, between the second and the third wire, where hooks should come down
    static constexpr double kLanding = 238; // m, the length of the landing deck
    static constexpr double kWireRun = 104; // m that a wire can be pulled out

    // Beside the landing deck, where aircraft stand with their noses to the left.
    static constexpr std::array<ShipPoint, 4> kParking{{{26, -98, 0}, {26, -110, 0}, {26, -122, 0}, {30, -1, 0}}};

    struct Catapult {
        ShipPoint from, to;
        double shuttle = 0;       // m along its track
        double deflector = 0;     // 0 flat .. 1 up
        bool shield = false;      // whether the deflector is wanted up
        bool firing = false;
        std::string user;         // who is on it
        double length() const { return std::hypot(to.right - from.right, to.ahead - from.ahead); }
        ShipPoint at(double along) const; // also behind its beginning
        double heading() const { return std::atan2(to.right - from.right, to.ahead - from.ahead); } // rad, from that of the ship
    };
    struct Wire {
        double along = 0;         // m from the ramp
        double out = 0;           // m pulled out
        std::string user;
    };

    Carrier(std::string name, const GeoPoint& position, double heading, double speed);

    const std::string& name() const { return name_; }
    const GeoPoint& position() const { return position_; } // the middle, at sea level
    double heading() const { return heading_; }
    double speed() const { return speed_; }
    Vec3 velocity() const { return {speed_ * std::cos(heading_), speed_ * std::sin(heading_), 0}; }
    Vec3 acceleration() const { return {surge_ * std::cos(heading_), surge_ * std::sin(heading_), 0}; }
    void sail(double heading, double speed) { wantedHeading_ = wrap2Pi(heading), wantedSpeed_ = speed; }

    void advance(double seconds);

    // The deck as it is now, and whether something outside measures it. Without that it lies still.
    DeckPlane plane() const;
    bool measured() const { return sense_.known() && silence_ < 2; }
    const DeckSense& sense() const { return sense_; }
    // The height that the deck has without waves.
    double steadyHeight() const { return position_.alt + kDeck; }

    ShipPoint local(const GeoPoint& point) const;
    GeoPoint place(const ShipPoint& point) const; // above the deck as it is now
    static bool onDeck(double right, double ahead); // inside its outline
    // Metres from the ramp along the middle of the landing deck, and to the right of it.
    static ShipPoint landing(const ShipPoint& p);
    static ShipPoint fromLanding(double along, double right);
    double landingHeading() const { return wrap2Pi(heading_ - kAngle); }

    // Somebody outside may measure the height of the deck at these places now. `wheels` are those of the aircraft that come down or roll there.
    struct Question { std::uint64_t id = 0; GeoPoint at; };
    std::vector<Question> ask(double seconds, const std::vector<GeoPoint>& wheels);
    void learn(std::uint64_t id, std::optional<double> height);

    Catapult& catapult(int number) { return catapults_[std::size_t(number - 1)]; } // from 1
    const Catapult& catapult(int number) const { return catapults_[std::size_t(number - 1)]; }
    const std::array<Wire, kWires>& wires() const { return wires_; }
    const Wire* wireOf(const std::string& who) const;
    double elevator(int number) const { return elevators_[std::size_t(number - 1)]; } // 0 up .. 1 down, numbers 1 and 2
    void moveElevator(int number, bool down) { elevatorsDown_[std::size_t(number - 1)] = down; }

    // What the machines of the deck do with this aircraft in one step: hold it, launch it, or stop it.
    void serve(Aircraft& aircraft);

private:
    void launch(Aircraft& aircraft, int number);
    void arrest(Aircraft& aircraft);

    std::string name_;
    GeoPoint position_;
    double heading_ = 0, speed_ = 0, surge_ = 0, wantedHeading_ = 0, wantedSpeed_ = 0;
    std::array<Catapult, kCatapults> catapults_;
    std::array<Wire, kWires> wires_;
    std::array<double, 2> elevators_{};
    std::array<bool, 2> elevatorsDown_{};
    std::map<std::string, double> hooks_; // m from the ramp, where the hooks of those who land were in the step before

    struct Asked { double right = 0, ahead = 0, time = 0; bool sea = false; };
    std::optional<double> sea_; // m, the height of the water beside the ship, as it was measured
    DeckSense sense_;
    std::map<std::uint64_t, Asked> asked_;
    std::uint64_t questions_ = 0;
    double time_ = 0, silence_ = 1e9, untilRound_ = 0, untilSea_ = 0;
};

} // namespace flight
