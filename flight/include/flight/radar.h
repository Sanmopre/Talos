#pragma once

#include "flight/math.h"
#include "flight/sight.h"

#include <map>
#include <utility>
#include <string>
#include <vector>

namespace flight {

// The radar and the jammer of an aircraft model. The numbers are round and made up: they make a good exercise, and say nothing about real ones.
struct RadarModel {
    std::string type;         // rpr.EmitterTypeEnum16
    double range = 0;         // m, at which it finds something of 5 m2. 0 for no radar
    double side = 60 * kDeg;  // rad to each side of the nose that it looks
    double up = 30 * kDeg;    // rad above and below the horizon
    double sweep = 4;         // s from one side to the other
};
struct JammerModel {
    std::string type;
    double burnThrough = 0;   // m, nearer than which a radar of 90 km range sees an aircraft of 5 m2 in spite of its own jammer. 0 for no jammer
};

enum class RadarMode { off, search, track };

// Somebody whom a radar can find.
struct Body {
    std::string name;
    int team = 0;             // 0 belongs to nobody
    GeoPoint position;
    Vec3 velocity;            // NED, m/s
    double heading = 0;       // rad
    double size = 5;          // m2, how large it looks to a radar
    bool listens = false;     // has a receiver that warns of radars. Only for ours
};

// A radar that radiates now, ours or that of another program.
struct RadarBeam {
    std::string id, host;     // the name of the beam, and who carries it
    double range = 0;         // m, against 5 m2
    double centre = 0, side = kPi; // rad: the middle of its field, from the nose, and half its width
    double low = -kPi / 2, high = kPi / 2; // rad from the horizon
    std::vector<std::string> tracks; // whom it is locked on
};

// A jammer that radiates now. It makes noise in all directions.
struct JammerBeam {
    std::string id, host;
    double burnThrough = 0;   // m
    bool everybody = false;   // jams every radar
    std::vector<std::string> against; // or only these beams
};

// What a radar knows about somebody.
struct Echo {
    std::string name;
    int team = 0;
    GeoPoint position;
    double age = 0;           // s since the beam passed it last
    bool locked = false;
};
// A radar that looks at us.
struct Warning {
    std::string from;         // who carries it
    double bearing = 0;       // rad
    bool locked = false;      // on us
};

// What the sensors of one aircraft tell its pilot.
struct SensorPicture {
    RadarMode mode = RadarMode::off;
    std::string target;       // whom it is told to stay locked on
    double beam = 0;          // rad from the nose, where the radar looks now
    bool jammer = false;
    std::vector<Echo> echoes;
    std::vector<Warning> warnings;
    std::vector<double> noise; // rad, bearings from which our radar is jammed
};

// All radars and jammers of our aircraft, and what they do to each other and to those of other programs. The equations are the ones of
// every textbook: an echo gets weaker with the fourth power of the distance, noise only with the second.
class Radars {
public:
    void add(const std::string& name, const RadarModel& radar, const JammerModel& jammer);
    void remove(const std::string& name) { sets_.erase(name); }

    // Answers what is wrong, or nothing.
    std::string use(const std::string& name, RadarMode mode, const std::string& target);
    std::string jam(const std::string& name, bool on);

    // Goes on by `seconds`. Everybody has to be in `bodies`, also those who carry the beams of other programs.
    void advance(double seconds, const std::vector<Body>& bodies, const std::vector<RadarBeam>& otherRadars, const std::vector<JammerBeam>& otherJammers, Sight& sight);

    const SensorPicture& picture(const std::string& name) const { return sets_.at(name).picture; }
    // What our aircraft radiate now.
    const std::vector<RadarBeam>& radars() const { return radars_; }
    const std::vector<JammerBeam>& jammers() const { return jammers_; }

    struct News { std::string name, text; };
    std::vector<News> takeNews() { return std::exchange(news_, {}); }

    static std::string radarBeam(const std::string& name) { return name + "_radar_beam"; }
    static std::string jammerBeam(const std::string& name) { return name + "_jammer_beam"; }

private:
    struct Set {
        RadarModel radar;
        JammerModel jammer;
        SensorPicture picture;
        double phase = 0;     // 0..2: from left to right, and back
        double lost = 0;      // s since the one it is locked on was seen
        std::map<std::string, double> warned; // who was locked on us, and s since then
        bool jammed = false;
        double quiet = 0;     // s without noise
    };
    using Bodies = std::map<std::string, const Body*>;

    void look(const std::string& name, Set& set, const Body& own, double seconds, const Bodies& bodies, const std::vector<JammerBeam>& jammers, Sight& sight);
    void listen(const std::string& name, Set& set, const Body& own, double seconds, const Bodies& bodies, const std::vector<RadarBeam>& beams, Sight& sight);
    void say(const std::string& name, std::string text) { news_.push_back({name, std::move(text)}); }

    std::map<std::string, Set> sets_;
    std::vector<RadarBeam> radars_;
    std::vector<JammerBeam> jammers_;
    std::vector<News> news_;
};

} // namespace flight
