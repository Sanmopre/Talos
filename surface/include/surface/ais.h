#pragma once

#include "surface/sea.h"
#include "surface/unit.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace surface {

// What a ship tells about itself by AIS. Only what a message really says has a value.
struct AisReport {
    std::uint32_t mmsi = 0;
    int message = 0; // its type: 1 to 3 and 18 where it is, 5 and 24 who it is, 19 both
    std::optional<GeoPoint> position;
    std::optional<double> speed, course, heading, turning; // m/s, rad, rad, rad/s
    std::optional<int> status; // 0 under way with engine, 1 at anchor, 5 moored, 7 fishing, 8 sailing ...
    std::optional<int> second; // of the minute, when the position was measured
    std::optional<std::string> name, callsign, destination;
    std::optional<int> type; // 30 fishing, 36 sailing, 60 to 69 passengers, 70 to 79 cargo, 80 to 89 tanker ...
    std::optional<double> bow, stern, port, starboard; // m from the antenna
    std::optional<double> draught; // m
    std::optional<std::uint32_t> imo;
};

// Reads the lines that AIS receivers send (NMEA 0183, !AIVDM), also with a tag block in front.
class AisDecoder {
public:
    // The report, once all parts of the message are there. Nothing for other lines, other messages and errors.
    std::optional<AisReport> read(const std::string& line);
    std::size_t errors() const { return errors_; }

private:
    struct Parts { int count = 0; std::vector<std::string> texts; };
    std::map<std::string, Parts> open_;
    std::size_t errors_ = 0;
};

// The papers of a simulated ship of this model. Its number does not belong to any country, so nobody takes it for a real one.
// number: 0 to 9999999
AisReport papersFor(const Model& model, std::uint32_t number, const std::string& name, const std::string& destination);

// "Cargo ship" and so on for an AIS type.
std::string aisKind(int type);

// Seconds between two reports of the position (ITU-R M.1371): often when fast or turning, rarely at anchor.
double reportEvery(double speed, bool turning, bool anchored, bool classB);

// A ship of which only the reports are known. Between them it goes on as it said, and a new report never makes it jump.
class Track {
public:
    void learn(const AisReport& report);
    void step(double seconds, const Sea& sea, double level);

    const AisReport& known() const { return known_; } // everything it has said so far
    const Motion& motion() const { return motion_; }
    bool placed() const { return placed_; }
    double age() const { return age_; } // s since it said where it is
    double length() const;
    double beam() const;

private:
    AisReport known_;
    Motion motion_;
    Vec3 off_;        // m between what is shown and what was reported, on its way to nothing
    GeoPoint at_;     // of the last report, moved on
    double speed_ = 0, course_ = 0, heading_ = 0, turning_ = 0;
    double age_ = 0;
    bool placed_ = false;
};

} // namespace surface
