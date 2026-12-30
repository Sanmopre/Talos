#include "surface/ais.h"

#include <algorithm>
#include <cstdlib>

namespace surface {

using flight::kDeg;
using flight::kKnot;
using flight::wrapPi;

namespace {

// The bits of a message, six in each character.
class Bits {
public:
    bool add(const std::string& text, int fill)
    {
        for (const char c : text) {
            const int code = static_cast<unsigned char>(c);
            if (code < 48 || code > 119 || (code > 87 && code < 96)) return false;
            const int six = code - 48 > 40 ? code - 56 : code - 48;
            for (int i = 5; i >= 0; --i) bits_.push_back((six >> i) & 1);
        }
        if (fill < 0 || fill > 5 || static_cast<std::size_t>(fill) > bits_.size()) return false;
        bits_.resize(bits_.size() - static_cast<std::size_t>(fill));
        return true;
    }
    std::size_t size() const { return bits_.size(); }
    // Missing bits at the end count as 0.
    std::uint32_t number(std::size_t from, int count) const
    {
        std::uint32_t v = 0;
        for (int i = 0; i < count; ++i) v = v << 1 | (from + static_cast<std::size_t>(i) < bits_.size() && bits_[from + static_cast<std::size_t>(i)] ? 1u : 0u);
        return v;
    }
    int withSign(std::size_t from, int count) const
    {
        const std::uint32_t v = number(from, count);
        return v >> (count - 1) & 1 ? static_cast<int>(v) - (1 << count) : static_cast<int>(v);
    }
    std::optional<std::string> text(std::size_t from, int characters) const
    {
        std::string s;
        for (int i = 0; i < characters; ++i) {
            const std::uint32_t c = number(from + static_cast<std::size_t>(6 * i), 6);
            if (c == 0) break; // @ ends it
            s += static_cast<char>(c < 32 ? c + 64 : c);
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s.empty() ? std::nullopt : std::optional<std::string>(s);
    }

private:
    std::vector<bool> bits_;
};

void readPlace(const Bits& b, AisReport& r, std::size_t speed)
{
    if (const auto v = b.number(speed, 10); v < 1023) r.speed = v * 0.1 * kKnot;
    const double lon = b.withSign(speed + 11, 28) / 600000.0, lat = b.withSign(speed + 39, 27) / 600000.0;
    if (std::abs(lon) <= 180 && std::abs(lat) <= 90) r.position = GeoPoint {lat, lon, 0};
    if (const auto v = b.number(speed + 66, 12); v < 3600) r.course = v * 0.1 * kDeg;
    if (const auto v = b.number(speed + 78, 9); v < 360) r.heading = v * kDeg;
    if (const auto v = b.number(speed + 87, 6); v < 60) r.second = static_cast<int>(v);
}

void readSize(const Bits& b, AisReport& r, std::size_t from)
{
    const double bow = b.number(from, 9), stern = b.number(from + 9, 9), port = b.number(from + 18, 6), starboard = b.number(from + 24, 6);
    if (bow + stern > 0) r.bow = bow, r.stern = stern;
    if (port + starboard > 0) r.port = port, r.starboard = starboard;
}

std::optional<AisReport> decode(const Bits& b)
{
    AisReport r;
    r.message = static_cast<int>(b.number(0, 6));
    r.mmsi = b.number(8, 30);
    const std::size_t needed = r.message >= 1 && r.message <= 3 ? 149 : r.message == 5 ? 420 : r.message == 18 ? 149 : r.message == 19 ? 300 : r.message == 24 ? 156 : 0;
    if (needed == 0 || b.size() < needed || r.mmsi == 0) return std::nullopt;
    const auto type = [&](std::size_t at) { if (const auto v = b.number(at, 8); v > 0 && v < 100) r.type = static_cast<int>(v); };
    if (r.message <= 3) {
        readPlace(b, r, 50);
        r.status = static_cast<int>(b.number(38, 4));
        const int turn = b.withSign(42, 8);
        if (std::abs(turn) < 127) r.turning = (turn < 0 ? -1 : 1) * (turn / 4.733) * (turn / 4.733) * kDeg / 60;
    } else if (r.message == 5) {
        if (const auto v = b.number(40, 30); v > 0) r.imo = v;
        r.callsign = b.text(70, 7);
        r.name = b.text(112, 20);
        type(232);
        readSize(b, r, 240);
        if (const auto v = b.number(294, 8); v > 0) r.draught = v * 0.1;
        r.destination = b.text(302, 20);
    } else if (r.message == 18 || r.message == 19) {
        readPlace(b, r, 46);
        if (r.message == 19) r.name = b.text(143, 20), type(263), readSize(b, r, 271);
    } else if (b.number(38, 2) == 0) {
        r.name = b.text(40, 20);
    } else {
        type(40);
        r.callsign = b.text(90, 7);
        readSize(b, r, 132);
    }
    return r;
}

} // namespace

std::optional<AisReport> AisDecoder::read(const std::string& line)
{
    const std::size_t begin = line.find('!'), star = line.find('*', begin == std::string::npos ? 0 : begin);
    if (begin == std::string::npos || star == std::string::npos || line.size() < star + 3 || line.compare(begin + 3, 3, "VDM") != 0) return std::nullopt;
    unsigned sum = 0;
    for (std::size_t i = begin + 1; i < star; ++i) sum ^= static_cast<unsigned char>(line[i]);
    if (std::strtoul(line.substr(star + 1, 2).c_str(), nullptr, 16) != sum) return ++errors_, std::nullopt;

    std::vector<std::string> fields {""};
    for (std::size_t i = begin; i < star; ++i) line[i] == ',' ? fields.emplace_back() : fields.back() += line[i], void();
    if (fields.size() < 7) return ++errors_, std::nullopt;
    const int count = std::atoi(fields[1].c_str()), part = std::atoi(fields[2].c_str()), fill = std::atoi(fields[6].c_str());
    if (count < 1 || count > 9 || part < 1 || part > count) return ++errors_, std::nullopt;

    std::string text = fields[5];
    if (count > 1) {
        const std::string key = fields[3] + "/" + fields[4];
        if (open_.size() > 100) open_.clear(); // of ships whose other part never came
        Parts& parts = open_[key];
        if (part == 1) parts = {count, {}};
        if (parts.count != count || static_cast<int>(parts.texts.size()) != part - 1) return open_.erase(key), std::nullopt;
        parts.texts.push_back(text);
        if (part < count) return std::nullopt;
        text.clear();
        for (const std::string& t : parts.texts) text += t;
        open_.erase(key);
    }
    Bits bits;
    if (!bits.add(text, fill)) return ++errors_, std::nullopt;
    return decode(bits);
}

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

std::string aisKind(int type)
{
    switch (type) {
    case 30: return "Fishing boat";
    case 31: case 32: case 52: return "Tug";
    case 33: return "Dredger";
    case 35: return "Naval ship";
    case 36: return "Sailing yacht";
    case 37: return "Motor yacht";
    case 50: return "Pilot boat";
    case 51: return "Rescue boat";
    case 55: return "Police boat";
    default: break;
    }
    if (type >= 40 && type < 50) return "Fast ferry";
    if (type >= 60 && type < 70) return "Passenger ship";
    if (type >= 70 && type < 80) return "Cargo ship";
    if (type >= 80 && type < 90) return "Tanker";
    return "Ship";
}

double reportEvery(double speed, bool turning, bool anchored, bool classB)
{
    if (classB) return speed > 2 * kKnot ? 30 : 180;
    if (anchored && speed < 3 * kKnot) return 180;
    if (speed > 23 * kKnot) return 2;
    if (speed > 14 * kKnot) return turning ? 2 : 6;
    return turning ? 10.0 / 3 : 10;
}

// ---- ships that others report ----

double Track::length() const { return known_.bow && *known_.bow + *known_.stern > 3 ? *known_.bow + *known_.stern : 40; }
double Track::beam() const { return known_.port && *known_.port + *known_.starboard > 1 ? *known_.port + *known_.starboard : length() / 6; }

void Track::learn(const AisReport& r)
{
    const auto take = [](auto& mine, const auto& news) { if (news) mine = news; };
    known_.mmsi = r.mmsi;
    known_.message = r.message;
    take(known_.name, r.name), take(known_.callsign, r.callsign), take(known_.destination, r.destination), take(known_.type, r.type);
    take(known_.bow, r.bow), take(known_.stern, r.stern), take(known_.port, r.port), take(known_.starboard, r.starboard);
    take(known_.draught, r.draught), take(known_.imo, r.imo), take(known_.status, r.status);
    if (!r.position) return;
    known_.position = r.position, known_.speed = r.speed, known_.course = r.course, known_.heading = r.heading, known_.turning = r.turning, known_.second = r.second;

    const GeoPoint shown = placed_ ? moved(at_, off_) : *r.position;
    at_ = *r.position;
    off_ = flight::offsetNed(at_, shown);
    if (std::hypot(off_.x, off_.y) > 2000) off_ = {};
    speed_ = r.speed.value_or(0);
    course_ = r.course.value_or(r.heading.value_or(course_));
    heading_ = r.heading.value_or(speed_ > 0.3 ? course_ : heading_);
    turning_ = speed_ > 0.5 ? r.turning.value_or(0) : 0;
    if (!placed_) motion_.heading = heading_;
    placed_ = true;
    age_ = 0;
}

void Track::step(double dt, const Sea& sea, double level)
{
    if (!placed_) return;
    age_ += dt;
    // A turn is not believed for longer than half a minute, a course for ten minutes.
    const double turn = age_ < 30 ? turning_ : 0, speed = age_ < 600 ? speed_ : 0;
    course_ += turn * dt;
    heading_ += turn * dt;
    const Vec3 velocity {speed * std::cos(course_), speed * std::sin(course_), 0}, before = off_;
    at_ = moved(at_, velocity * dt);
    off_ = off_ * std::exp(-dt / 8);

    Motion& m = motion_;
    m.position = moved(at_, off_);
    m.velocity = velocity + (off_ - before) * (1 / std::max(1e-3, dt));
    const double swing = wrapPi(heading_ - m.heading) * (1 - std::exp(-dt / 6));
    m.heading = flight::wrap2Pi(m.heading + swing);
    const Sea::Push push = sea.push(m.position.lat * 111320, m.position.lon * 111320 * std::cos(m.position.lat * kDeg), m.heading, length(), beam());
    m.pitch = push.pitch;
    m.roll = 0.6 * push.slope;
    m.position.alt = level + push.heave;
    m.rates = {0, 0, swing / std::max(1e-3, dt)};
}

} // namespace surface
