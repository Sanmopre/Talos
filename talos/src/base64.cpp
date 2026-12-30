#include "base64.h"

#include <cstring>

namespace talos {

namespace {

constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

} // namespace

std::string toBase64(const std::string& bytes)
{
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const auto byte = [&](std::size_t k) { return k < bytes.size() ? static_cast<unsigned char>(bytes[k]) : 0u; };
        const unsigned three = byte(i) << 16 | byte(i + 1) << 8 | byte(i + 2);
        for (std::size_t k = 0; k < 4; ++k) text += i + k > bytes.size() ? '=' : kLetters[three >> (18 - 6 * k) & 63];
    }
    return text;
}

std::optional<std::string> fromBase64(const std::string& text)
{
    if (text.size() % 4 != 0) return {};
    std::size_t length = text.size();
    while (length > 0 && text.size() - length < 2 && text[length - 1] == '=') --length;
    std::string bytes;
    bytes.reserve(length * 3 / 4);
    unsigned bits = 0;
    int count = 0;
    for (std::size_t i = 0; i < length; ++i) {
        const char* at = text[i] ? std::strchr(kLetters, text[i]) : nullptr;
        if (!at) return {};
        bits = bits << 6 | static_cast<unsigned>(at - kLetters);
        if ((count += 6) >= 8) bytes += static_cast<char>(bits >> (count -= 8) & 255);
    }
    return bytes;
}

} // namespace talos
