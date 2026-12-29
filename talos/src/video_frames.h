#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace talos {

// Takes the pictures out of a stream as Iris sends it: MPEG-TS with one video in it.
class FrameReader {
public:
    // The next bytes, in pieces of any size. Adds each picture that is complete now to `frames`. False if this is not MPEG-TS.
    bool read(const char* bytes, std::size_t size, std::vector<std::string>& frames);

private:
    bool readPacket(const unsigned char* packet, std::vector<std::string>& frames);
    void finish(std::vector<std::string>& frames);

    std::string rest_, frame_;
    int video_ = -1; // the number of its packets
};

enum class FrameKind : std::uint8_t { note = 0, h264 = 1, h264Key = 2, jpeg = 3 };

FrameKind kindOf(const std::string& frame);

} // namespace talos
