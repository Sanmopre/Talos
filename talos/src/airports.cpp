#include "airports.h"

#include <algorithm>
#include <utility>

namespace talos {

namespace {

constexpr double kPatience = 2; // s

flight::Runway toRunway(const std::string& airport, const ig_interface::Runway& r, bool second)
{
    const auto point = [](const ig_interface::GeodeticPosition& p) { return flight::GeoPoint {p.lat.get(), p.lon.get(), p.alt.get()}; };
    const auto& from = second ? r.second : r.first;
    const auto& to = second ? r.first : r.second;
    flight::Runway runway;
    runway.airport = airport;
    runway.name = from.name;
    runway.start = point(from.start);
    runway.end = point(to.start);
    if (r.width.get() >= 5) runway.width = r.width.get();
    runway.displaced = from.displaced.get();
    runway.paved = r.paved;
    if (r.measured)
        for (const auto& height : r.profile) runway.profile.push_back(height.get());
    if (second) std::reverse(runway.profile.begin(), runway.profile.end());
    return runway;
}

flight::Airport toAirport(const ig_interface::Airport& a)
{
    flight::Airport airport {a.code, a.iata, a.name, {}, {}};
    for (const auto& r : a.runways)
        for (const bool second : {false, true})
            if (flight::Runway runway = toRunway(a.code, r, second); runway.plausible()) airport.runways.push_back(std::move(runway));
    return airport;
}

} // namespace

Airports::Airports(sen::kernel::KernelApi& api, sen::NativeObject& owner, const std::string& bus, const std::string& file)
    : owner_(owner), managers_(api.selectAllFrom<ig_interface::AirportManagerInterface>(bus))
{
    book_.load(file);
}

void Airports::ask(const std::string& code, Then then)
{
    if (!connected()) return then(book_.find(code));
    const auto question = std::make_shared<Question>(Question {code, std::move(then), kPatience});
    questions_.push_back(question);
    auto* iris = *managers_->list.getObjects().begin();
    iris->getAirport(code, {&owner_, [this, question](const sen::MethodResult<ig_interface::MaybeAirport>& answer) {
        if (!question->then) return; // too late
        const Then then = std::exchange(question->then, nullptr);
        if (answer.isOk() && answer.getValue()) {
            const flight::Airport airport = toAirport(*answer.getValue());
            then(&airport);
        } else {
            then(book_.find(question->code));
        }
    }});
}

void Airports::update(double seconds)
{
    // An answer can lead to the next question.
    for (const auto& question : std::vector(questions_))
        if (question->then && (question->left -= seconds) <= 0) std::exchange(question->then, nullptr)(book_.find(question->code));
    questions_.erase(std::remove_if(questions_.begin(), questions_.end(), [](const auto& q) { return !q->then; }), questions_.end());
}

} // namespace talos
