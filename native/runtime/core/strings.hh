#pragma once
// ASCII string helpers shared by the CSS parser, the DOM and the snapshots.
#include <string>
#include <vector>

namespace appservice {

bool EndsWith(const std::string& value, const std::string& suffix);
bool StartsWith(const std::string& value, const std::string& prefix);
// `value` as the body of a JSON string literal (no surrounding quotes).
std::string JsonEscapeString(const std::string& value);
std::string LowerAscii(const std::string& value);
std::string TrimAscii(const std::string& value);
// Splits at every `separator` and trims each part; empty parts are kept.
std::vector<std::string> SplitChar(const std::string& value, char separator);
// The non-empty whitespace-separated words.
std::vector<std::string> SplitWhitespace(const std::string& value);

}  // namespace appservice
