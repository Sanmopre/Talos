#include "flight/airports.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace flight {

namespace {

constexpr double kCalm = 2.5; // m/s of difference in the wind along a runway that do not matter

std::string capitals(std::string text)
{
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> parts(1);
    for (const char c : line)
        if (c == '|') parts.emplace_back();
        else if (c != '\r') parts.back() += c;
    return parts;
}

// "9", "09", "27 right" and "27R" as they are written on the ground: "9", "9", "27R", "27R".
std::string painted(const std::string& name)
{
    std::string digits, side;
    for (const char c : capitals(name)) {
        if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
        else if (std::isalpha(static_cast<unsigned char>(c))) side += c;
    }
    if (digits.size() > 1 && digits.front() == '0') digits.erase(0, 1);
    if (side == "LEFT" || side == "RIGHT" || side == "CENTER" || side == "CENTRE") side.resize(1);
    return digits + side;
}

} // namespace

GeoPoint Airport::position() const
{
    if (runways.empty()) return {};
    const auto longest = std::max_element(runways.begin(), runways.end(), [](const Runway& a, const Runway& b) { return a.length() < b.length(); });
    return longest->at(0.5 * longest->length());
}

void AirportBook::load(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read the airports in " + path);
    airports_.clear();
    codes_.clear();
    Airport* airport = nullptr;
    int number = 0;
    for (std::string line; std::getline(file, line);) {
        ++number;
        const std::vector<std::string> p = split(line);
        try {
            if (p[0] == "A" && p.size() == 5) {
                airport = &airports_[p[1]];
                *airport = {p[1], p[2], p[3], p[4], {}};
                if (!p[2].empty()) codes_[p[2]] = p[1];
            } else if (p[0] == "R" && p.size() == 13 && airport) {
                const auto n = [&](std::size_t i) { return std::stod(p[i]); };
                Runway one;
                one.airport = airport->code;
                one.name = p[1];
                one.start = {n(3), n(4), n(5) * kFoot};
                one.end = {n(6), n(7), n(8) * kFoot};
                one.width = std::max(5.0, n(9) * kFoot);
                one.displaced = n(10) * kFoot;
                one.paved = n(12) != 0;
                Runway other = one;
                other.name = p[2];
                std::swap(other.start, other.end);
                other.displaced = n(11) * kFoot;
                for (const Runway& r : {one, other})
                    if (r.plausible()) airport->runways.push_back(r);
            } else if (!line.empty() && line[0] != '#') {
                throw std::invalid_argument("not an airport");
            }
        } catch (const std::logic_error&) {
            throw std::runtime_error("line " + std::to_string(number) + " of " + path + " is not right");
        }
    }
}

const Airport* AirportBook::find(const std::string& code) const
{
    const std::string wanted = capitals(code);
    auto it = airports_.find(wanted);
    if (it == airports_.end())
        if (const auto other = codes_.find(wanted); other != codes_.end()) it = airports_.find(other->second);
    return it == airports_.end() ? nullptr : &it->second;
}

const Airport* AirportBook::search(const std::string& text, const std::optional<GeoPoint>& from, double run) const
{
    if (const Airport* exact = find(text)) return exact;
    std::vector<std::string> words;
    std::string word;
    for (const char c : text + " ") {
        if (std::isalnum(static_cast<unsigned char>(c))) word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!word.empty()) {
            if (word != "airport" && word != "the") words.push_back(word);
            word.clear();
        }
    }
    if (words.empty() && !from) return nullptr;
    const Airport* best = nullptr;
    bool bestFits = false;
    double bestScore = 0;
    for (const auto& [code, a] : airports_) {
        const std::string called = " " + a.words + " ";
        if (a.runways.empty() || !std::all_of(words.begin(), words.end(), [&](const std::string& w) { return called.find(" " + w + " ") != std::string::npos; })) continue;
        double longest = 0;
        for (const Runway& r : a.runways)
            if (r.paved || run < 700) longest = std::max(longest, r.length() - r.displaced);
        const bool fits = longest >= run;
        if (words.empty() && !fits) continue;
        const double score = from ? -distance(*from, a.runways.front().start) : longest;
        if (best && (fits != bestFits ? !fits : score <= bestScore)) continue;
        best = &a, bestFits = fits, bestScore = score;
    }
    return best;
}

std::vector<const Airport*> AirportBook::near(const GeoPoint& point, double range, double runway, std::size_t most) const
{
    std::vector<std::pair<double, const Airport*>> found;
    const double degrees = range / 111000 + 0.1;
    for (const auto& [code, a] : airports_) {
        if (a.runways.empty() || std::abs(a.runways.front().start.lat - point.lat) > degrees) continue;
        const double away = distance(point, a.position());
        if (away <= range && std::any_of(a.runways.begin(), a.runways.end(), [&](const Runway& r) { return r.length() >= runway; })) found.emplace_back(away, &a);
    }
    std::sort(found.begin(), found.end());
    std::vector<const Airport*> list;
    for (std::size_t i = 0; i < std::min(most, found.size()); ++i) list.push_back(found[i].second);
    return list;
}

const Runway* choose(const Airport& airport, const std::string& name, const Vec3& wind, double run)
{
    if (!name.empty()) {
        const auto it = std::find_if(airport.runways.begin(), airport.runways.end(), [&](const Runway& r) { return painted(r.name) == painted(name); });
        return it == airport.runways.end() ? nullptr : &*it;
    }
    // Compared one after the other: long enough, paved, into the wind, long.
    const Runway* best = nullptr;
    const auto ahead = [&](const Runway& r) { return -wind.x * std::cos(r.heading()) - wind.y * std::sin(r.heading()); };
    const auto fits = [&](const Runway& r) { return r.length() - r.displaced >= run; };
    const auto better = [&](const Runway& a, const Runway& b) {
        if (fits(a) != fits(b)) return fits(a);
        if (a.paved != b.paved) return a.paved;
        if (std::abs(ahead(a) - ahead(b)) > kCalm) return ahead(a) > ahead(b);
        return a.length() - a.displaced > b.length() - b.displaced + 1;
    };
    for (const Runway& r : airport.runways)
        if (!best || better(r, *best)) best = &r;
    return best;
}

} // namespace flight
