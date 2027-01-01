#include "flight/carrier.h"

#include "flight/fleet.h"

#include <algorithm>
#include <utility>

namespace flight {

namespace {

constexpr double kPull = 21;            // m/s^2, what a catapult and the engines do together
constexpr double kCatapultMost = 900e3; // N
constexpr double kShuttleBack = 4;      // m/s, and it goes back after that
constexpr double kShieldTime = 4;       // s to raise a deflector
constexpr double kElevatorTime = 12;    // s
constexpr double kWireBack = 7;         // m/s, when it is pulled in again
constexpr double kStop = 94;            // m that a landing takes from the wire
constexpr double kWireMost = 1100e3;    // N
constexpr double kWireHeight = 0.12;    // m above the deck, where the hook catches it
constexpr double kHalfWire = 15.3;      // m to either side of the middle

// The edge of the deck, m to the right and ahead. From the stern along the right side to the bow, and back on the left.
constexpr double kEdge[][2] = {
    {25.4, -160.6}, {24.5, -152.5}, {30.3, -145}, {33.8, -128}, {35.6, -112}, {38.2, -111.8}, {38.2, -85.5}, {38.4, -34}, {37.6, 12.4},
    {37.0, 62.5}, {36.3, 65.5}, {20.6, 87}, {18.4, 98}, {15.2, 130}, {11.6, 163.6}, {10.4, 165.4},
    {-12.2, 165.4}, {-13.5, 163.6}, {-16.3, 130}, {-18.9, 90}, {-20.2, 86}, {-37.6, 61.5}, {-39.7, 57}, {-39.2, 34}, {-36.6, 20},
    {-35.1, 10}, {-34.8, -30}, {-34.6, -120.5}, {-33.8, -122.6}, {-19.5, -125.9}, {-16.2, -127}, {-12.3, -165.3}};

// Where the deck is measured all the time: bare steel, away from wires, tracks and parked aircraft.
constexpr double kBare[][2] = {{3, 145}, {-9, 110}, {6, 80}, {-28, 40}, {4, 10}, {-24, -20}, {8, -60}, {-20, -85}, {12, -115}, {-6, -150}, {16, -150}, {20, -30}};
constexpr double kBeside = 300, kHigh = 500;    // m: where the height of the sea is measured
constexpr double kSeaRound = 10, kSeaWait = 0.5; // s between two such questions, and as long as nobody knows
constexpr double kRound = 1.0 / 15;     // s between two rounds
constexpr double kAnswerTakes = 0.012;  // s from the moment that Iris looks until the answer is here

// How restless a ship of this size is, and how exact the answers are.
constexpr double kHeaveRestless = 0.25, kTiltRestless = 0.004; // m/s^2 and rad/s^2
constexpr double kAnswerError = 0.015;  // m
constexpr std::size_t kFirst = 24;      // answers to begin with
constexpr double kAgree = 0.35;         // m, how well those have to agree
constexpr int kStrange = 30;            // more strange answers than good ones, and it begins again

double thrust(const State& s)
{
    double all = 0;
    for (const EngineState& e : s.engines) all += e.thrust;
    return all;
}

} // namespace

// ---------------------------------------------------------------------------------------------------- where the deck is

void DeckSense::reset(double height)
{
    x_ = {height, 0, 0, 0, 0, 0};
    p_ = {};
    p_[0][0] = 100;
    p_[1][1] = p_[2][2] = 0.05 * 0.05;
    p_[3][3] = 1;
    p_[4][4] = p_[5][5] = 0.01 * 0.01;
    strange_ = 0;
    known_ = false;
    first_.clear();
}

void DeckSense::advance(double dt)
{
    if (!known_) return;
    for (int i = 0; i < 3; ++i) x_[i] += x_[i + 3] * dt;
    // p = f p f' + q, with f the identity but for dt next to the rates
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 6; ++k) p_[i][k] += dt * p_[i + 3][k];
    for (int i = 0; i < 6; ++i)
        for (int k = 0; k < 3; ++k) p_[i][k] += dt * p_[i][k + 3];
    for (int i = 0; i < 3; ++i) {
        const double restless = i == 0 ? kHeaveRestless : kTiltRestless, q = restless * restless * 0.5; // for waves of a few seconds
        p_[i][i] += q * dt * dt * dt / 3;
        p_[i][i + 3] += q * dt * dt / 2, p_[i + 3][i] += q * dt * dt / 2;
        p_[i + 3][i + 3] += q * dt;
    }
}

// One answer alone may be the height of anything, and a slope guessed from it is far out at the ends of the ship. So it begins with the
// plane through many answers that agree, without the few that do not.
bool DeckSense::begin(double right, double ahead, double height)
{
    first_.push_back({right, ahead, height});
    if (first_.size() < kFirst) return false;
    std::vector<std::array<double, 3>> good = std::exchange(first_, {});
    while (good.size() >= kFirst * 2 / 3) {
        // The plane that fits best, by least squares around the middle of the points.
        double r = 0, a = 0, h = 0;
        for (const auto& p : good) r += p[0], a += p[1], h += p[2];
        const double n = double(good.size());
        r /= n, a /= n, h /= n;
        double rr = 0, aa = 0, ra = 0, rh = 0, ah = 0;
        for (const auto& p : good) {
            const double x = p[0] - r, y = p[1] - a, z = p[2] - h;
            rr += x * x, aa += y * y, ra += x * y, rh += x * z, ah += y * z;
        }
        const double whole = rr * aa - ra * ra;
        if (whole < 1e4) return false; // all in one place, or in a row
        const double toRight = (rh * aa - ah * ra) / whole, toAhead = (ah * rr - rh * ra) / whole;
        const auto off = [&](const auto& p) { return std::abs(p[2] - h - toRight * (p[0] - r) - toAhead * (p[1] - a)); };
        const auto worst = std::max_element(good.begin(), good.end(), [&](const auto& p, const auto& q) { return off(p) < off(q); });
        if (off(*worst) > kAgree) {
            good.erase(worst);
            continue;
        }
        x_ = {h - toRight * r - toAhead * a, toRight, toAhead, 0, 0, 0};
        p_ = {};
        const double spread[6] = {0.1, 0.005, 0.002, 1, 0.03, 0.01};
        for (int i = 0; i < 6; ++i) p_[i][i] = spread[i] * spread[i];
        strange_ = 0;
        return known_ = true;
    }
    return false;
}

bool DeckSense::learn(double right, double ahead, double height, double age)
{
    if (!known_) return begin(right, ahead, height);
    const std::array<double, 6> h{1, right, ahead, -age, -age * right, -age * ahead};
    std::array<double, 6> ph{};
    double s = kAnswerError * kAnswerError, expected = 0;
    for (int i = 0; i < 6; ++i) {
        for (int k = 0; k < 6; ++k) ph[i] += p_[i][k] * h[k];
        expected += h[i] * x_[i];
    }
    for (int i = 0; i < 6; ++i) s += h[i] * ph[i];
    const double off = height - expected;
    if (std::abs(off) > std::max(0.12, 5 * std::sqrt(s))) {
        // Something stands there. Unless most answers say so: then it is the deck that is elsewhere, and it begins again.
        if (++strange_ > kStrange) known_ = false, first_.clear();
        return false;
    }
    strange_ = std::max(0, strange_ - 1);
    for (int i = 0; i < 6; ++i) x_[i] += ph[i] / s * off;
    for (int i = 0; i < 6; ++i)
        for (int k = 0; k < 6; ++k) p_[i][k] -= ph[i] * ph[k] / s;
    return true;
}

double DeckSense::error() const { return std::sqrt(std::max(0.0, p_[0][0])); }

// ---------------------------------------------------------------------------------------------------- the ship

ShipPoint Carrier::Catapult::at(double along) const
{
    const double part = along / length();
    return {from.right + part * (to.right - from.right), from.ahead + part * (to.ahead - from.ahead), 0};
}

Carrier::Carrier(std::string name, const GeoPoint& position, double heading, double speed)
    : name_(std::move(name)), position_(position), heading_(wrap2Pi(heading)), speed_(speed), wantedHeading_(heading_), wantedSpeed_(speed)
{
    catapults_[0].from = {18.0, 58.0}, catapults_[0].to = {8.5, 152.5};
    catapults_[1].from = {-3.9, 56.0}, catapults_[1].to = {-8.2, 150.5};
    catapults_[2].from = {-17.9, -46.0}, catapults_[2].to = {-26.4, 48.5};
    catapults_[3].from = {-30.3, -67.0}, catapults_[3].to = {-31.7, 27.5};
    for (std::size_t i = 0; i < wires_.size(); ++i) wires_[i].along = 54 + 12.2 * double(i);
    sense_.reset(position.alt + kDeck);
}

void Carrier::advance(double dt)
{
    time_ += dt;
    silence_ += dt;
    const double before = speed_;
    speed_ = approach(speed_, wantedSpeed_, 0.05 * dt);
    surge_ = (speed_ - before) / dt;
    heading_ = wrap2Pi(heading_ + clamp(wrapPi(wantedHeading_ - heading_), -0.5 * kDeg * dt, 0.5 * kDeg * dt));
    position_ = moved(position_, velocity() * dt);
    sense_.advance(dt);
    // The sea level here, as soon as the deck is measured: what it has on average.
    if (measured()) {
        const double level = sense_.height(0, 0) - kDeck;
        position_.alt = std::abs(level - position_.alt) > 5 ? level : position_.alt + (level - position_.alt) * dt / 15;
    }

    for (Catapult& c : catapults_) {
        c.deflector = approach(c.deflector, c.shield ? 1 : 0, dt / kShieldTime);
        if (c.user.empty()) c.shuttle = approach(c.shuttle, 0, kShuttleBack * dt), c.firing = false;
    }
    for (Wire& w : wires_)
        if (w.user.empty()) w.out = approach(w.out, 0, kWireBack * dt);
    for (std::size_t i = 0; i < elevators_.size(); ++i) elevators_[i] = approach(elevators_[i], elevatorsDown_[i] ? 1 : 0, dt / kElevatorTime);
    for (auto it = asked_.begin(); it != asked_.end();) it = time_ - it->second.time > 1 ? asked_.erase(it) : std::next(it);
}

DeckPlane Carrier::plane() const
{
    DeckPlane d;
    d.middle = position_;
    d.heading = heading_;
    d.velocity = velocity();
    if (!measured()) {
        d.middle.alt = steadyHeight();
        return d;
    }
    const double c = std::cos(heading_), s = std::sin(heading_);
    d.middle.alt = sense_.height(0, 0);
    d.velocity.z = -sense_.rise(0, 0);
    d.north = sense_.slopeAhead() * c - sense_.slopeRight() * s;
    d.east = sense_.slopeAhead() * s + sense_.slopeRight() * c;
    d.northRate = sense_.slopeAheadRate() * c - sense_.slopeRightRate() * s;
    d.eastRate = sense_.slopeAheadRate() * s + sense_.slopeRightRate() * c;
    return d;
}

ShipPoint Carrier::local(const GeoPoint& point) const
{
    const Vec3 off = offsetNed(position_, point);
    const double c = std::cos(heading_), s = std::sin(heading_);
    ShipPoint p{-off.x * s + off.y * c, off.x * c + off.y * s};
    p.above = point.alt - plane().height(off);
    return p;
}

GeoPoint Carrier::place(const ShipPoint& p) const
{
    const double c = std::cos(heading_), s = std::sin(heading_);
    const Vec3 off{p.ahead * c - p.right * s, p.ahead * s + p.right * c, 0};
    GeoPoint at = moved(position_, off);
    at.alt = plane().height(off) + p.above;
    return at;
}

bool Carrier::onDeck(double right, double ahead)
{
    bool inside = false;
    constexpr int n = int(sizeof kEdge / sizeof kEdge[0]);
    for (int i = 0, k = n - 1; i < n; k = i++)
        if ((kEdge[i][1] > ahead) != (kEdge[k][1] > ahead) &&
            right < (kEdge[k][0] - kEdge[i][0]) * (ahead - kEdge[i][1]) / (kEdge[k][1] - kEdge[i][1]) + kEdge[i][0])
            inside = !inside;
    return inside;
}

constexpr double kRampRight = 12.4, kRampAhead = -161.8;

ShipPoint Carrier::landing(const ShipPoint& p)
{
    const double c = std::cos(kAngle), s = std::sin(kAngle), x = p.right - kRampRight, y = p.ahead - kRampAhead;
    return {x * c + y * s, y * c - x * s, p.above};
}

ShipPoint Carrier::fromLanding(double along, double right)
{
    const double c = std::cos(kAngle), s = std::sin(kAngle);
    return {kRampRight + right * c - along * s, kRampAhead + along * c + right * s, 0};
}

const Carrier::Wire* Carrier::wireOf(const std::string& who) const
{
    for (const Wire& w : wires_)
        if (w.user == who) return &w;
    return nullptr;
}

// ---------------------------------------------------------------------------------------------------- measuring it

std::vector<Carrier::Question> Carrier::ask(double seconds, const std::vector<GeoPoint>& wheels)
{
    std::vector<Question> questions;
    const auto add = [&](const ShipPoint& p) {
        Question q;
        q.id = ++questions_;
        // From just above the deck, so that what hangs over it does not count. But from higher up as long as nobody knows where it is.
        q.at = place({p.right, p.ahead, sense_.known() ? 1.0 : 15.0});
        asked_[q.id] = {p.right, p.ahead, time_};
        questions.push_back(q);
    };
    // First how high the sea is there, which tells the deck from the water where no ship is shown yet.
    if ((untilSea_ -= seconds) <= 0) {
        untilSea_ = sea_ ? kSeaRound : kSeaWait;
        Question q;
        q.id = ++questions_;
        q.at = place({-kBeside, 0, kHigh});
        asked_[q.id] = {-kBeside, 0, time_, true};
        questions.push_back(q);
    }
    if (!sea_) return questions;
    for (const GeoPoint& wheel : wheels)
        if (const ShipPoint p = local(wheel); onDeck(p.right, p.ahead)) add(p);
    if ((untilRound_ -= seconds) <= 0) {
        untilRound_ = kRound;
        for (const auto& p : kBare) add({p[0], p[1]});
    }
    return questions;
}

void Carrier::learn(std::uint64_t id, std::optional<double> height)
{
    const auto it = asked_.find(id);
    if (it == asked_.end()) return;
    const Asked asked = it->second;
    asked_.erase(it);
    if (!height) return;
    if (asked.sea) {
        if (!sea_) position_.alt = *height, sense_.reset(*height + kDeck);
        sea_ = height;
        return;
    }
    // That is the sea: there is no ship where somebody measures, or not yet.
    if (*height < *sea_ + 0.5 * kDeck) return;
    if (sense_.learn(asked.right, asked.ahead, *height, std::min(kAnswerTakes, time_ - asked.time))) silence_ = 0;
}

// ---------------------------------------------------------------------------------------------------- its machines

void Carrier::serve(Aircraft& aircraft)
{
    const std::optional<DeckTask> task = aircraft.pilot().deckTask();
    const bool mine = task && task->ship == this;
    for (int i = 1; i <= kCatapults; ++i) {
        Catapult& c = catapult(i);
        const bool wants = mine && task->catapult == i;
        if (c.user == aircraft.name() && !wants) c.user.clear(), c.shield = false;
        else if (wants && c.user.empty()) c.user = aircraft.name();
        if (c.user != aircraft.name()) continue;
        c.shield = task->shield;
        if (task->attached) return launch(aircraft, i);
    }
    if (mine && task->hook) return arrest(aircraft);
    hooks_.erase(aircraft.name());
    bool held = false;
    for (Wire& w : wires_)
        if (w.user == aircraft.name()) w.user.clear(), held = true;
    if (mine || held) aircraft.airframe().haul({}, {});
}

void Carrier::launch(Aircraft& aircraft, int number)
{
    Catapult& c = catapult(number);
    Airframe& a = aircraft.airframe();
    const State& s = a.state();
    // The launch bar, and how it moves over the deck.
    const Vec3 bar{aircraft.model().launchBar, 0, s.wheelsBelow - 0.5};
    const Vec3 arm = s.forward * bar.x + s.down * bar.z;
    const ShipPoint p = local(moved(s.position, arm));
    const Vec3 speed = s.velocity - velocity();
    const double way = heading_ + c.heading();
    const Vec3 along = {std::cos(way), std::sin(way), 0}, right = {-std::sin(way), std::cos(way), 0};
    const double turn = c.heading(), x = p.right - c.from.right, y = p.ahead - c.from.ahead;
    const double done = y * std::cos(turn) + x * std::sin(turn), aside = x * std::cos(turn) - y * std::sin(turn);
    const double v = dot(speed, along), mass = a.mass();

    const DeckTask task = *aircraft.pilot().deckTask();
    if (task.fire) c.firing = true;
    if (c.firing && done >= c.length() - 0.5) { // off it goes
        c.shuttle = c.length();
        c.user.clear();
        c.shield = false;
        a.haul({}, {});
        aircraft.pilot().launched();
        return;
    }
    c.shuttle = clamp(done, 0, c.length());
    double force = 0;
    if (c.firing) force = clamp(mass * (kPull * clamp(0.25 + done / 4, 0, 1)) - thrust(s), 0, kCatapultMost);
    else force = clamp(mass * (-9 * done - 5 * v) - thrust(s) * clamp(1 - done * 4, 0, 1), -400e3, 400e3); // the holdback, at the beginning of the track
    const double side = clamp(mass * (-16 * aside - 8 * dot(speed, right)), -60e3, 60e3);
    a.haul(along * force + right * side + Vec3{0, 0, c.firing ? 0.36 * force : 0}, bar);
}

void Carrier::arrest(Aircraft& aircraft)
{
    Airframe& a = aircraft.airframe();
    const State& s = a.state();
    const Model& m = aircraft.model();
    const Vec3 tip = a.hookPoint(); // NED from the middle
    const ShipPoint p = landing(local(moved(s.position, tip)));
    const Vec3 speed = s.velocity - velocity();
    const double way = landingHeading();
    const Vec3 along = {std::cos(way), std::sin(way), 0}, right = {-std::sin(way), std::cos(way), 0};

    Wire* wire = nullptr;
    for (Wire& w : wires_)
        if (w.user == aircraft.name()) wire = &w;
    if (!wire) {
        const auto last = hooks_.find(aircraft.name());
        if (last != hooks_.end() && p.above < kWireHeight && std::abs(p.right) < kHalfWire && dot(speed, along) > 15)
            for (Wire& w : wires_)
                if (w.user.empty() && w.out < 0.1 && last->second <= w.along && p.ahead > w.along) w.user = aircraft.name(), wire = &w;
        hooks_[aircraft.name()] = p.ahead;
        if (!wire) return a.haul({}, {});
        aircraft.pilot().caught(int(wire - wires_.data()) + 1);
    }
    wire->out = clamp(p.ahead - wire->along, 0, kWireRun);
    const double v = dot(speed, along), left = std::max(1.5, kStop - wire->out), mass = a.mass();
    double force = 0;
    if (v > 0) force = clamp(mass * v * v / (2 * left) * clamp(0.15 + wire->out / 9, 0, 1) + thrust(s) * clamp(wire->out / 9, 0, 1) + (v < 12 ? 2.5 * mass * std::min(1.0, 2 * v) : 0), 0, kWireMost);
    // Two ends that pull towards the middle of the deck.
    const double inward = std::atan2(p.right, std::max(8.0, wire->out));
    a.haul(along * -force * std::cos(inward) + right * (-force * std::sin(inward)), {-m.pivotBehind, 0, m.pivotBelow});
}

} // namespace flight
