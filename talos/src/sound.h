#pragma once

#include "rpr/rpr-communication_v2.0.xml.h"

#include <cstdint>
#include <optional>
#include <string>

// The voice on the radio, one byte for each sample (8-bit mu-law, ITU-T G.711).
namespace talos {

constexpr unsigned char kMuLawSilence = 0xff;

std::uint8_t toMuLaw(std::int16_t sample);

// The sound of a signal of another program, or nothing if it is in a code that we cannot read.
std::optional<std::string> toMuLaw(const rpr::AudioDataTypeStruct& audio);

} // namespace talos
