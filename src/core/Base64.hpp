#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace rgui
{

// Standard base64 (RFC 4648, with padding).
std::string base64Encode(std::string_view data);
// Empty when `text` is not valid base64. Whitespace is ignored.
std::optional<std::string> base64Decode(std::string_view text);

} // namespace rgui
