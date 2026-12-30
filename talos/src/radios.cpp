#include "radios.h"

#include "base64.h"
#include "convert.h"
#include "sound.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <utility>

namespace talos {

namespace {

constexpr double kLeastMHz = 2, kMostMHz = 400;
constexpr double kApart = 12500;       // Hz: half of the 25 kHz between two channels
constexpr unsigned kRate = 8000;       // samples a second that we send
constexpr std::size_t kPacket = 160;   // samples in one signal, 20 ms
constexpr double kPacketTime = static_cast<double>(kPacket) / kRate;
constexpr double kLongestPiece = 10;   // s
constexpr double kMostWaiting = 60;    // s of calls that wait for one radio
constexpr double kNoPiece = 2;         // s after which a call that nobody ended is over
constexpr double kRemember = 60;       // s for which a call is not said again
constexpr double kMoved = 500;         // m after which the FOM wants a new position
constexpr double kPiece = 0.2;         // s of sound that is passed on at once
constexpr double kStopped = 0.5;       // s without a signal after which somebody has stopped speaking
constexpr double kStationPeriod = 0.2; // s
constexpr unsigned kLeastRate = 4000, kMostRate = 48000;

std::mt19937_64& dice()
{
    static std::mt19937_64 random {std::random_device {}()};
    return random;
}

rpr::RadioTypeStruct typeOfRadio()
{
    rpr::RadioTypeStruct type;
    type.entityKind = 7; // a radio
    type.domain = 2;     // of an aircraft
    type.category = 1;   // for voices
    return type;
}

std::uint64_t toHertz(double megahertz) { return static_cast<std::uint64_t>(std::llround(megahertz * 1e6)); }

template <typename T>
T read(const sen::Object& object, const sen::Property* property)
{
    return property ? sen::toValue<T>(object.getPropertyUntyped(property)) : T {};
}

} // namespace

class RadioEntity final : public rpr::RadioTransmitterBase<> {
    SEN_NOCOPY_NOMOVE(RadioEntity)

public:
    RadioEntity(const std::string& name, const std::string& host, std::uint16_t number, double frequencyMHz)
        : RadioTransmitterBase(name, identifier(number), host, 1, typeOfRadio()), tag_(dice()())
    {
        setNextFrequencyBandwidth(25000);
        setNextRFModulationSystemType(rpr::RFModulationSystemTypeEnum16::generic);
        setNextRFModulationType(rpr::AmplitudeModulationTypeEnum16::amplitudeModulation);
        setNextRadioInputSource(host.empty() ? rpr::RadioInputSourceEnum8::other : rpr::RadioInputSourceEnum8::pilot);
        setNextTransmittedPower(40); // 10 W
        setNextStreamTag(tag_);
        setNextTransmitterOperationalStatus(rpr::TransmitterOperationalStatusEnum8::onButNotTransmitting);
        tune(frequencyMHz);
    }
    ~RadioEntity() override = default;

    void tune(double megahertz) { setNextFrequency(toHertz(megahertz)); }
    void speak(bool on)
    {
        setNextTransmitterOperationalStatus(on ? rpr::TransmitterOperationalStatusEnum8::onAndTransmitting : rpr::TransmitterOperationalStatusEnum8::onButNotTransmitting);
    }
    void place(const flight::GeoPoint& position)
    {
        if (placed_ && flight::distance(at_, position) < kMoved && std::abs(at_.alt - position.alt) < kMoved) return;
        placed_ = true;
        at_ = position;
        setNextWorldLocation(locationOf(position));
    }
    void send(const std::string& sound)
    {
        rpr::AudioDataTypeStruct audio;
        audio.streamTag = tag_;
        audio.encodingType = rpr::EncodingTypeEnum32::encoding8BitMuLaw;
        audio.sampleRate = kRate;
        audio.dataLength = static_cast<u16>(8 * sound.size());
        audio.sampleCount = static_cast<u32>(sound.size());
        audio.data.assign(sound.begin(), sound.end());
        encodedAudioRadioSignal(audio);
    }

private:
    std::uint64_t tag_;
    flight::GeoPoint at_ {};
    bool placed_ = false;
};

struct Radios::Radio {
    struct Piece {
        std::string sound;
        double seconds = 0; // without sound
    };

    std::uint16_t number = 0;
    std::shared_ptr<RadioEntity> entity;
    std::deque<Piece> waiting;
    std::string open;   // the call that more pieces will come of
    double silent = 0;  // s since its last piece was said
    double due = 0;     // s that should be on the air by now

    double length() const
    {
        double sum = 0;
        for (const Piece& p : waiting) sum += p.seconds + static_cast<double>(p.sound.size()) / kRate;
        return sum;
    }
};

struct Radios::Heard {
    std::shared_ptr<sen::Object> object;
    const sen::Property *host, *frequency, *status, *crypto;
    std::optional<sen::ConnectionGuard> guard;
    Station station;
    std::string sound;
    unsigned rate = 0;
    double silent = 0; // s since the last signal
    bool playing = false;
};

Radios::Radios(const std::string& name, sen::kernel::KernelApi& api, const std::string& signalBus, double frequencyMHz)
    : RadioManagerBase(name),
      bus_(api.getSource(signalBus)),
      transmitters_(api.selectFrom<sen::Object>(signalBus, "SELECT rpr.RadioTransmitter FROM " + signalBus))
{
    if (!(frequencyMHz >= kLeastMHz && frequencyMHz <= kMostMHz)) throw std::runtime_error("radioFrequencyMHz has to be between 2 and 400");
    setNextFrequencyMHz(frequencyMHz);
    // Two TALOS on one network each have a room.
    static constexpr char kHex[] = "0123456789abcdef";
    room_ = "talos_";
    for (int i = 0; i < 6; ++i) room_ += kHex[dice()() % 16];
    room_ += "_radio";
}

Radios::~Radios() = default;

Reply Radios::tuneImpl(f64 frequencyMHz)
{
    if (!(frequencyMHz >= kLeastMHz && frequencyMHz <= kMostMHz)) return {false, "the radios go from 2 to 400 MHz"};
    setNextFrequencyMHz(frequencyMHz);
    for (auto& [name, radio] : radios_) radio.entity->tune(frequencyMHz);
    return {true, "all radios have changed frequency"};
}

Reply Radios::transmitImpl(const std::string& from, const std::string& call, f64 seconds, const std::string& sound, bool last)
{
    const auto it = radios_.find(from);
    if (it == radios_.end()) return {false, from.empty() ? "the radio of the room is not on the air" : "there is no radio of " + from};
    if (call.empty() || call.size() > 500) return {false, "the call needs a name, of at most 500 letters"};
    Radio& radio = it->second;
    if (said_.count(call)) return {false, "that has been said already"};
    if (!radio.open.empty() && radio.open != call) return {false, "somebody else is speaking on this radio"};
    Radio::Piece piece;
    if (!sound.empty()) {
        auto bytes = fromBase64(sound);
        if (!bytes) return {false, "that is no sound"};
        piece.sound = std::move(*bytes);
        if (piece.sound.size() > kLongestPiece * kRate) return {false, "a piece can be 10 s long"};
    } else {
        if (!(seconds >= 0 && seconds <= kMostWaiting)) return {false, "a call can take up to 60 s"};
        piece.seconds = seconds;
    }
    if (radio.length() + piece.seconds + static_cast<double>(piece.sound.size()) / kRate > kMostWaiting) return {false, "too much is waiting to be said on this radio"};
    if (!piece.sound.empty() || piece.seconds > 0) radio.waiting.push_back(std::move(piece));
    radio.open = last ? std::string() : call;
    radio.silent = 0;
    if (last) said_[call] = time_;
    return {true, "on the air"};
}

void Radios::update(const std::map<std::string, RadioPlace>& flying, bool here, double passed)
{
    time_ += passed;
    for (auto it = said_.begin(); it != said_.end();) it = time_ - it->second > kRemember ? said_.erase(it) : std::next(it);
    keep(flying, here);
    for (auto& [name, radio] : radios_) speak(radio, passed);
    listen(passed);
}

// One radio for everybody who is there. The room has no place of its own, so its radio is where the first aircraft is.
void Radios::keep(const std::map<std::string, RadioPlace>& flying, bool here)
{
    for (auto it = radios_.begin(); it != radios_.end();) {
        const auto who = flying.find(it->first);
        if (here && (it->first.empty() || (who != flying.end() && who->second.number == it->second.number))) {
            ++it;
            continue;
        }
        bus_->remove(it->second.entity);
        it = radios_.erase(it);
    }
    if (!here) return;
    const auto have = [this](const std::string& name, const std::string& radio, std::uint16_t number, const flight::GeoPoint* position) {
        const auto [it, fresh] = radios_.try_emplace(name);
        Radio& r = it->second;
        if (fresh) {
            r.number = number;
            r.entity = std::make_shared<RadioEntity>(radio, name, number, getNextFrequencyMHz());
        }
        if (position) r.entity->place(*position);
        if (fresh) bus_->add(r.entity);
    };
    have({}, room_, 0, flying.empty() ? nullptr : &flying.begin()->second.position);
    for (const auto& [name, place] : flying) have(name, name + "_radio", place.number, &place.position);
}

// Sends as much of what waits as time has passed.
void Radios::speak(Radio& radio, double passed)
{
    if (radio.waiting.empty()) {
        radio.due = 0;
        if (!radio.open.empty() && (radio.silent += passed) > kNoPiece) {
            said_[radio.open] = time_;
            radio.open.clear();
        }
        radio.entity->speak(!radio.open.empty());
        return;
    }
    radio.entity->speak(true);
    radio.silent = 0;
    for (radio.due += passed; radio.due > 0 && !radio.waiting.empty();) {
        Radio::Piece& next = radio.waiting.front();
        if (next.sound.empty()) {
            const double part = std::min(radio.due, next.seconds);
            next.seconds -= part;
            radio.due -= part;
            if (next.seconds <= 1e-6) radio.waiting.pop_front();
            continue;
        }
        const std::size_t size = std::min(kPacket, next.sound.size());
        radio.entity->send(next.sound.substr(0, size));
        next.sound.erase(0, size);
        radio.due -= kPacketTime;
        if (next.sound.empty()) radio.waiting.pop_front();
    }
}

void Radios::listen(double passed)
{
    const auto& there = transmitters_->list.getUntypedObjects();
    std::map<const sen::Object*, std::unique_ptr<Heard>> now;
    for (const auto& object : there) {
        if (dynamic_cast<const RadioEntity*>(object.get())) continue; // one of our own
        if (const auto it = heard_.find(object.get()); it != heard_.end()) {
            now.insert(heard_.extract(it));
            continue;
        }
        auto heard = std::make_unique<Heard>();
        const auto type = object->getClass();
        heard->object = object;
        heard->host = type->searchPropertyByName("hostObjectIdentifier");
        heard->frequency = type->searchPropertyByName("frequency");
        heard->status = type->searchPropertyByName("transmitterOperationalStatus");
        heard->crypto = type->searchPropertyByName("cryptoSystem");
        heard->station.name = object->getName();
        // Not every program sends sound.
        if (const auto* event = type->searchEventByName("encodedAudioRadioSignal"))
            heard->guard.emplace(object->onEventUntyped(event, {this, [this, h = heard.get()](const sen::VarList& arguments) { hear(*h, arguments); }}));
        now.emplace(object.get(), std::move(heard));
    }
    for (auto& [object, gone] : heard_)
        if (gone->playing) pass(*gone, true);
    heard_ = std::move(now);

    StationList stations;
    for (auto& [object, h] : heard_) {
        Station& s = h->station;
        s.host = read<std::string>(*object, h->host);
        const auto hertz = read<std::uint64_t>(*object, h->frequency);
        s.frequencyMHz = static_cast<double>(hertz) / 1e6;
        const bool encrypted = read<rpr::CryptographicSystemTypeEnum16>(*object, h->crypto) != rpr::CryptographicSystemTypeEnum16::other;
        s.heard = !encrypted && std::abs(static_cast<double>(hertz) - getNextFrequencyMHz() * 1e6) <= kApart;
        h->silent += passed;
        s.speaking = read<rpr::TransmitterOperationalStatusEnum8>(*object, h->status) == rpr::TransmitterOperationalStatusEnum8::onAndTransmitting;
        if (h->playing && (h->silent > kStopped || !s.heard)) pass(*h, true);
        else if (h->playing && static_cast<double>(h->sound.size()) >= kPiece * h->rate) pass(*h, false);
        stations.push_back(s);
    }
    if ((sinceStations_ += passed) < kStationPeriod) return;
    sinceStations_ = 0;
    std::sort(stations.begin(), stations.end(), [](const Station& a, const Station& b) { return a.name < b.name; });
    if (!(stations == getNextStations())) setNextStations(stations);
}

void Radios::hear(Heard& heard, const sen::VarList& arguments)
{
    if (!heard.station.heard || arguments.empty()) return;
    const auto audio = sen::toValue<rpr::AudioDataTypeStruct>(arguments.front());
    const auto rate = static_cast<unsigned>(audio.sampleRate);
    const auto sound = toMuLaw(audio);
    if (!sound || sound->empty() || rate < kLeastRate || rate > kMostRate) return;
    if (heard.playing && heard.rate != rate) pass(heard, false);
    heard.playing = true;
    heard.rate = rate;
    heard.silent = 0;
    heard.sound += *sound;
}

void Radios::pass(Heard& h, bool last)
{
    heard(h.station.name, h.rate, toBase64(h.sound), last);
    h.sound.clear();
    h.playing = !last;
}

} // namespace talos
