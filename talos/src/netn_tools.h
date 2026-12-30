#pragma once

#include "netn/netn-etr.xml.h"

#include <cstdint>
#include <optional>
#include <string>

// What NETN writes its own way: names of 16 bytes, and dates of 18 letters.
namespace talos {

// A UUID, as its 16 bytes. Entities, orders and handovers have one.
using Id = std::string;

// A random one, version 4.
Id makeId();
// As people write it.
std::string toText(const Id& id);

// The FOM has several types for the same thing: UUID, UuidArrayOfHLAbyte16 and TransactionId.
template <typename T>
T idAs(const Id& id)
{
    T bytes;
    for (const char c : id) bytes.push_back(static_cast<std::uint8_t>(c));
    return bytes;
}
template <typename T>
Id toId(const T& bytes)
{
    Id id;
    for (const auto b : bytes) id.push_back(static_cast<char>(b));
    return id;
}

// Seconds since the beginning of 1970, UTC, as YYYYMMDDHHMMSS.SSS.
netn::Datetime18 toDatetime(double unixSeconds);
// 0 if it is all zeros, which stands for no particular time. Nothing if it is no date.
std::optional<double> readDatetime(const netn::Datetime18& text);

} // namespace talos
