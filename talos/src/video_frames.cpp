#include "video_frames.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace talos {

namespace {

constexpr std::size_t kPacket = 188;
constexpr std::size_t kLargest = 32 << 20; // bytes of one picture
constexpr unsigned char kKlvKey[] = {0x06, 0x0e, 0x2b, 0x34}; // that every KLV starts with (SMPTE 336M)

} // namespace

bool FrameReader::read(const char* bytes, std::size_t size, std::vector<Frame>& frames)
{
    rest_.append(bytes, size);
    std::size_t at = 0;
    for (; rest_.size() - at >= kPacket; at += kPacket)
        if (!readPacket(reinterpret_cast<const unsigned char*>(rest_.data()) + at, frames)) return false;
    rest_.erase(0, at);
    return picture_.size() < kLargest;
}

bool FrameReader::readPacket(const unsigned char* p, std::vector<Frame>& frames)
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
        const std::size_t start = kPacket - at > 9 ? at + 9 + pes[8] : kPacket;
        // KLV that belongs to a picture. It comes in front of that one, so the picture before is complete.
        if (id != video_ && start + sizeof kKlvKey <= kPacket && pes[0] == 0 && pes[1] == 0 && pes[2] == 1 &&
            (pes[3] == 0xbd || pes[3] == 0xfc) && std::equal(std::begin(kKlvKey), std::end(kKlvKey), p + start)) {
            const std::size_t length = pes[4] << 8 | pes[5], header = 3u + pes[8];
            if (length <= header) return true;
            finish(frames);
            data_ = id;
            missing_ = length - header;
            klv_.clear();
            readKlv(p + start, kPacket - start);
            return true;
        }
        const bool video = kPacket - at > 9 && pes[0] == 0 && pes[1] == 0 && pes[2] == 1 && ((pes[3] & 0xf0) == 0xe0 || pes[3] == 0xbd || pes[3] == 0xfd);
        if (!video || (video_ != -1 && id != video_)) return true;
        finish(frames);
        video_ = id;
        at += 9 + pes[8];
        if (at > kPacket) return false;
    } else if (id == data_) {
        readKlv(p + at, kPacket - at);
        return true;
    } else if (id != video_) {
        return true;
    }
    picture_.append(reinterpret_cast<const char*>(p) + at, kPacket - at);
    if (filled) finish(frames);
    return true;
}

void FrameReader::readKlv(const unsigned char* bytes, std::size_t size)
{
    size = std::min(size, missing_);
    klv_.append(reinterpret_cast<const char*>(bytes), size);
    missing_ -= size;
}

void FrameReader::finish(std::vector<Frame>& frames)
{
    if (picture_.empty()) return;
    const FrameKind kind = kindOf(picture_);
    if (missing_) klv_.clear(); // a part of it was lost
    frames.push_back({kind, std::exchange(picture_, {}), std::exchange(klv_, {})});
    missing_ = 0;
}

FrameKind kindOf(const std::string& picture)
{
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(picture[i]); };
    if (picture.size() > 2 && byte(0) == 0xff && byte(1) == 0xd8) return FrameKind::jpeg;
    // A picture that needs no other one before it has a unit of type 5.
    for (std::size_t i = 0; i + 3 < picture.size(); ++i)
        if (byte(i) == 0 && byte(i + 1) == 0 && byte(i + 2) == 1 && (byte(i + 3) & 0x1f) == 5) return FrameKind::h264Key;
    return FrameKind::h264;
}

} // namespace talos
