#include "sound.h"

#include <algorithm>

namespace talos {

std::uint8_t toMuLaw(std::int16_t sample)
{
    constexpr int kBias = 0x84, kMost = 32635;
    const int sign = sample < 0 ? 0x80 : 0;
    const int size = std::min(sample < 0 ? -static_cast<int>(sample) : static_cast<int>(sample), kMost) + kBias;
    int exponent = 7;
    for (int mask = 0x4000; exponent > 0 && !(size & mask); mask >>= 1) --exponent;
    return static_cast<std::uint8_t>(~(sign | exponent << 4 | (size >> (exponent + 3) & 0x0f)));
}

std::optional<std::string> toMuLaw(const rpr::AudioDataTypeStruct& audio)
{
    using Code = rpr::EncodingTypeEnum32;
    // The length is in bits, and the rest of the last byte is padding.
    const std::size_t length = std::min<std::size_t>(audio.data.size(), (static_cast<unsigned>(audio.dataLength) + 7) / 8);
    std::string sound;
    switch (audio.encodingType) {
    case Code::encoding8BitMuLaw:
        sound.assign(audio.data.begin(), audio.data.begin() + static_cast<std::ptrdiff_t>(length));
        return sound;
    case Code::encoding8BitLinearPcm:
        for (std::size_t i = 0; i < length; ++i) sound += static_cast<char>(toMuLaw(static_cast<std::int16_t>((static_cast<int>(audio.data[i]) - 128) * 256)));
        return sound;
    case Code::encoding16BitLinearPcm:
    case Code::encoding16BitLinearPCM2SComplementLittleEndian: {
        const std::size_t high = audio.encodingType == Code::encoding16BitLinearPcm ? 0 : 1;
        for (std::size_t i = 0; i + 1 < length; i += 2)
            sound += static_cast<char>(toMuLaw(static_cast<std::int16_t>(audio.data[i + high] << 8 | audio.data[i + 1 - high])));
        return sound;
    }
    default: return {};
    }
}

} // namespace talos
