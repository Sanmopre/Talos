#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace talos {

enum class FrameKind : std::uint8_t { note = 0, h264 = 1, h264Key = 2, jpeg = 3, klv = 4 };

struct Frame {
    FrameKind kind;
    std::string picture;
    std::string klv; // what Iris says about this picture: where the camera is and where it looks. Empty if it says nothing.
};

// Takes the pictures out of a stream as Iris sends it: MPEG-TS with one video in it, and perhaps KLV next to that.
class FrameReader {
public:
    // The next bytes, in pieces of any size. Adds each picture that is complete now to `frames`. False if this is not MPEG-TS.
    bool read(const char* bytes, std::size_t size, std::vector<Frame>& frames);

private:
    bool readPacket(const unsigned char* packet, std::vector<Frame>& frames);
    void readKlv(const unsigned char* bytes, std::size_t size);
    void finish(std::vector<Frame>& frames);

    std::string rest_, picture_, klv_;
    std::size_t missing_ = 0;    // bytes of the KLV that are still to come
    int video_ = -1, data_ = -1; // the numbers of their packets
};

FrameKind kindOf(const std::string& picture);

} // namespace talos
