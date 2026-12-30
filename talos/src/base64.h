#pragma once

#include <optional>
#include <string>

// Bytes as text and back. The page talks JSON with sen, which has no bytes.
namespace talos {

std::string toBase64(const std::string& bytes);
// Nothing if the text is not base64.
std::optional<std::string> fromBase64(const std::string& text);

} // namespace talos
