#include "netn_tools.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace talos {

namespace {

// Days since the beginning of 1970, and back, in the Gregorian calendar (Howard Hinnant's algorithms).
std::int64_t daysOf(std::int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const auto yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    return era * 146097 + static_cast<std::int64_t>(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}

void dateOf(std::int64_t z, std::int64_t& y, unsigned& m, unsigned& d)
{
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = static_cast<std::int64_t>(yoe) + era * 400 + (m <= 2);
}

} // namespace

Id makeId()
{
    static std::mt19937 random {std::random_device {}()};
    Id id;
    for (int i = 0; i < 16; ++i) id.push_back(static_cast<char>(random() & 0xff));
    id[6] = static_cast<char>((id[6] & 0x0f) | 0x40);
    id[8] = static_cast<char>((id[8] & 0x3f) | 0x80);
    return id;
}

std::string toText(const Id& id)
{
    std::string text;
    for (std::size_t i = 0; i < id.size(); ++i) {
        char two[3];
        std::snprintf(two, sizeof two, "%02x", static_cast<unsigned>(static_cast<std::uint8_t>(id[i])));
        if (i == 4 || i == 6 || i == 8 || i == 10) text += '-';
        text += two;
    }
    return text;
}

netn::Datetime18 toDatetime(double unixSeconds)
{
    const auto ms = static_cast<std::int64_t>(std::floor(unixSeconds * 1000 + 0.5));
    const std::int64_t day = (ms >= 0 ? ms : ms - 86399999) / 86400000, left = ms - day * 86400000;
    std::int64_t year = 0;
    unsigned month = 0, date = 0;
    dateOf(day, year, month, date);
    char text[40];
    std::snprintf(text, sizeof text, "%04d%02u%02u%02d%02d%02d.%03d", static_cast<int>(year), month, date, static_cast<int>(left / 3600000),
                  static_cast<int>(left / 60000 % 60), static_cast<int>(left / 1000 % 60), static_cast<int>(left % 1000));
    netn::Datetime18 datetime;
    for (int i = 0; i < 18; ++i) datetime.push_back(static_cast<std::uint8_t>(text[i]));
    return datetime;
}

std::optional<double> readDatetime(const netn::Datetime18& text)
{
    // One that was never filled in says as little as one full of zeros.
    if (std::all_of(text.begin(), text.end(), [](auto c) { return c == 0 || c == '0' || c == '.'; })) return 0;
    if (text.size() != 18 || text[14] != '.') return {};
    const auto number = [&](std::size_t from, std::size_t count) {
        int n = 0;
        for (std::size_t i = from; i < from + count; ++i) {
            if (text[i] < '0' || text[i] > '9') return -1;
            n = 10 * n + (text[i] - '0');
        }
        return n;
    };
    const int year = number(0, 4), month = number(4, 2), day = number(6, 2), hour = number(8, 2), minute = number(10, 2), second = number(12, 2), ms = number(15, 3);
    if (year < 1 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60 || ms < 0) return {};
    return static_cast<double>(daysOf(year, static_cast<unsigned>(month), static_cast<unsigned>(day))) * 86400 + hour * 3600 + minute * 60 + second + ms / 1000.0;
}

} // namespace talos
