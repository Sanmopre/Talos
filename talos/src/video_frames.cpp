#include "video_frames.h"

#include <utility>

namespace talos {

namespace {

constexpr std::size_t kPacket = 188;
constexpr std::size_t kLargest = 32 << 20; // bytes of one picture

} // namespace

bool FrameReader::read(const char* bytes, std::size_t size, std::vector<std::string>& frames)
{
    rest_.append(bytes, size);
    std::size_t at = 0;
    for (; rest_.size() - at >= kPacket; at += kPacket)
        if (!readPacket(reinterpret_cast<const unsigned char*>(rest_.data()) + at, frames)) return false;
    rest_.erase(0, at);
    return frame_.size() < kLargest;
}

bool FrameReader::readPacket(const unsigned char* p, std::vector<std::string>& frames)
{
    if (p[0] != 0x47) return false;
    const bool first = p[1] & 0x40;
    const int id = (p[1] & 0x1f) << 8 | p[2];
    std::size_t at = 4;
    bool filled = false; // up to its end, which is only done where a picture ends
    if (p[3] & 0x20) {
        const std::size_t length = p[4];
        const unsigned flags = length ? p[5] : 0;
        at = 5 + length;
        // One byte of flags, and the two clocks. Whatever else it holds is not looked at: then the next picture ends this one.
        filled = !(flags & 0x07) && length != 1u + (flags & 0x10 ? 6 : 0) + (flags & 0x08 ? 6 : 0);
    }
    if (!(p[3] & 0x10) || at >= kPacket) return true;

    if (first) {
        const unsigned char* pes = p + at;
        const bool video = kPacket - at > 9 && pes[0] == 0 && pes[1] == 0 && pes[2] == 1 && ((pes[3] & 0xf0) == 0xe0 || pes[3] == 0xbd || pes[3] == 0xfd);
        if (!video || (video_ != -1 && id != video_)) return true;
        finish(frames);
        video_ = id;
        at += 9 + pes[8];
        if (at > kPacket) return false;
    } else if (id != video_) {
        return true;
    }
    frame_.append(reinterpret_cast<const char*>(p) + at, kPacket - at);
    if (filled) finish(frames);
    return true;
}

void FrameReader::finish(std::vector<std::string>& frames)
{
    if (!frame_.empty()) frames.push_back(std::exchange(frame_, {}));
}

FrameKind kindOf(const std::string& frame)
{
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(frame[i]); };
    if (frame.size() > 2 && byte(0) == 0xff && byte(1) == 0xd8) return FrameKind::jpeg;
    // A picture that needs no other one before it has a unit of type 5.
    for (std::size_t i = 0; i + 3 < frame.size(); ++i)
        if (byte(i) == 0 && byte(i + 1) == 0 && byte(i + 2) == 1 && (byte(i + 3) & 0x1f) == 5) return FrameKind::h264Key;
    return FrameKind::h264;
}

} // namespace talos
