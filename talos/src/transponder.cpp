#include "transponder.h"

#include "convert.h"

#include <algorithm>
#include <cmath>

namespace talos {

namespace {

constexpr double kIdent = 18;        // s that the ident lasts
constexpr double kSilence = 2;       // s without any engine before it is an emergency
constexpr std::uint32_t kEmergency = 7700;
constexpr double kNoAltitude = -10000;
constexpr std::uint16_t kMode1 = 012;

// Every aircraft gets a code of its own, from 1000 to 5777, which leaves out the ones with a meaning.
std::uint32_t firstCode(std::uint16_t number) { return toDigits(static_cast<std::uint16_t>(01000 + number % 05000)); }

std::string text(std::uint32_t digits)
{
    const std::string s = std::to_string(digits);
    return std::string(4 - std::min<std::size_t>(4, s.size()), '0') + s;
}

} // namespace

std::uint16_t fromDigits(std::uint32_t digits)
{
    return static_cast<std::uint16_t>(digits / 1000 % 10 << 9 | digits / 100 % 10 << 6 | digits / 10 % 10 << 3 | digits % 10);
}

std::uint32_t toDigits(std::uint16_t code)
{
    return (code >> 9 & 7u) * 1000 + (code >> 6 & 7u) * 100 + (code >> 3 & 7u) * 10 + (code & 7u);
}

TransponderEntity::TransponderEntity(const std::string& aircraft, Team team, std::uint16_t number, const SecretCodes& codes)
    : NatoIFFTransponderBase(aircraft + "_iff", identifier(number), aircraft,
                             team == Team::neutral ? rpr::IffSystemNameEnum16::modeS : rpr::IffSystemNameEnum16::markXII,
                             team == Team::neutral ? rpr::IffSystemTypeEnum16::modeSTransponder : rpr::IffSystemTypeEnum16::markTransponder),
      military_(team != Team::neutral),
      ordered_(firstCode(number))
{
    state_.fitted = true;
    state_.mode = TransponderMode::on;
    state_.squawk = ordered_;
    state_.altitudeFt = kNoAltitude;
    state_.identity = team == Team::blue ? Identity::friendly : Identity::unknown;
    setNextSystemIsOperational(true);
    setNextMode3AEnabled(true);
    setNextMode5CEnabled(true);
    setNextModeSEnabled(!military_);
    setNextMode1Enabled(military_);
    setNextMode2Enabled(military_);
    setNextMode4Enabled(military_);
    if (military_) {
        setNextMode1Code(kMode1);
        setNextMode2Code(fromDigits(ordered_));
        setNextMode4PseudoCryptoAvailable(true);
        setNextMode4PseudoCrypto(team == Team::blue ? codes.blue : codes.red);
    }
    tell();
}

void TransponderEntity::show(const flight::Aircraft& aircraft)
{
    const flight::State& s = aircraft.state();
    time_ = s.time;
    const bool silent = !s.engines.empty() && !aircraft.pilot().onGround() && std::none_of(s.engines.begin(), s.engines.end(), [](const auto& e) { return e.running; });
    if (!silent) dead_ = 0;
    else if (dead_ == 0) dead_ = time_;
    const bool emergency = aircraft.systems().burning() || (silent && time_ - dead_ > kSilence);
    if (emergency != state_.emergency) state_.squawk = emergency ? kEmergency : ordered_;
    state_.emergency = emergency;
    state_.ident = state_.mode == TransponderMode::on && time_ < identUntil_;
    // Mode C goes in steps of 100 ft.
    state_.altitudeFt = state_.mode == TransponderMode::on ? 100 * std::round(s.position.alt / flight::kFoot / 100) : kNoAltitude;
    tell();
}

void TransponderEntity::tell()
{
    const bool on = state_.mode == TransponderMode::on;
    setNextSystemIsOn(state_.mode != TransponderMode::off);
    setNextSystemMode(state_.mode == TransponderMode::off       ? rpr::IffSystemModeEnum8::off
                      : state_.mode == TransponderMode::standby ? rpr::IffSystemModeEnum8::standby
                      : state_.emergency                        ? rpr::IffSystemModeEnum8::emergency
                                                                : rpr::IffSystemModeEnum8::normal);
    setNextMode3AIsOn(on);
    setNextMode5CIsOn(on);
    setNextModeSIsOn(on && !military_);
    setNextMode1IsOn(on && military_);
    setNextMode2IsOn(on && military_);
    setNextMode4IsOn(on && military_);
    setNextMode3ACode(fromDigits(state_.squawk));
    setNextEmergencyOn(on && state_.emergency);
    setNextIdentSquawkFlashOn(state_.ident);
    const bool altitude = state_.altitudeFt > kNoAltitude;
    setNextMode5CAltitudeAvailable(altitude);
    if (altitude) setNextMode5CAltitude(static_cast<i16>(state_.altitudeFt / 100));
}

Reply TransponderEntity::switchTo(TransponderMode mode)
{
    state_.mode = mode;
    tell();
    return {true, mode == TransponderMode::on ? "squawking " + text(state_.squawk) : mode == TransponderMode::standby ? "transponder on standby" : "transponder off"};
}

Reply TransponderEntity::squawk(std::uint32_t digits)
{
    for (std::uint32_t rest = digits; rest > 0; rest /= 10)
        if (rest % 10 > 7) return {false, "a transponder only has the digits 0 to 7"};
    if (digits > 7777) return {false, "a transponder code has four digits"};
    ordered_ = state_.squawk = digits;
    tell();
    return {true, "squawking " + text(digits) + (state_.mode == TransponderMode::on ? "" : " once the transponder is on")};
}

Reply TransponderEntity::ident()
{
    if (state_.mode != TransponderMode::on) return {false, "the transponder is not on"};
    identUntil_ = time_ + kIdent;
    state_.ident = true;
    tell();
    return {true, "squawking ident"};
}

bool ForeignTransponder::is(const sen::Object& iff)
{
    return iff.getClass()->isSameOrInheritsFrom("rpr.NatoIFFTransponder") || iff.getClass()->isSameOrInheritsFrom("rpr.SovietIFFTransponder");
}

template <typename T>
T ForeignTransponder::get(const char* property) const
{
    const sen::Property* found = iff_->getClass()->searchPropertyByName(property);
    return found ? sen::toValue<T>(iff_->getPropertyUntyped(found)) : T {};
}

std::string ForeignTransponder::host() const { return get<std::string>("hostObjectIdentifier"); }
rpr::EntityIdentifierStruct ForeignTransponder::entity() const { return get<rpr::EntityIdentifierStruct>("entityIdentifier"); }

Transponder ForeignTransponder::read(std::uint16_t friendly) const
{
    // A mode answers when it is on and works.
    const auto answers = [this](const std::string& mode) {
        return get<bool>((mode + "IsOn").c_str()) && !get<bool>((mode + "IsDamaged").c_str()) && !get<bool>((mode + "IsMalfunctioning").c_str());
    };
    Transponder t;
    t.fitted = true;
    t.altitudeFt = kNoAltitude;
    const auto mode = get<rpr::IffSystemModeEnum8>("systemMode");
    if (!get<bool>("systemIsOn") || !get<bool>("systemIsOperational") || mode == rpr::IffSystemModeEnum8::off) return t;
    if (mode == rpr::IffSystemModeEnum8::standby) {
        t.mode = TransponderMode::standby;
        return t;
    }
    t.mode = TransponderMode::on;
    if (answers("mode3A")) t.squawk = toDigits(get<rpr::UnsignedInteger16>("mode3ACode"));
    if (answers("mode5C") && get<bool>("mode5CAltitudeAvailable")) t.altitudeFt = 100.0 * get<i16>("mode5CAltitude");
    t.ident = get<bool>("identSquawkFlashOn");
    t.emergency = get<bool>("emergencyOn") || mode == rpr::IffSystemModeEnum8::emergency || t.squawk == kEmergency;
    if (answers("mode4")) {
        // Some programs say themselves whether the answer is right.
        const bool right = get<bool>("mode4PseudoCryptoAvailable") ? get<rpr::UnsignedInteger16>("mode4PseudoCrypto") == friendly
                                                                   : get<rpr::IffAlternateMode4Enum8>("alternateMode4") == rpr::IffAlternateMode4Enum8::valid;
        if (right) t.identity = Identity::friendly;
    }
    return t;
}

} // namespace talos
