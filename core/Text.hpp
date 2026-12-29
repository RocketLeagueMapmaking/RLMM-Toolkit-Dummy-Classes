#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace dummygen {

// All text is Latin-1, one byte per character, like the .uc files. None of this depends on the locale.

std::string lower(std::string_view text);
bool sameText(std::string_view a, std::string_view b);    // Ignores the case, like Unreal does
bool startsWith(std::string_view text, std::string_view start);
bool endsWith(std::string_view text, std::string_view end);

bool isDigit(char c);
bool isWordCharacter(char c);         // A letter, a digit or an underscore
bool isWord(std::string_view text);    // At least one of those, and nothing else

std::string trimmed(std::string_view text);
std::string trimmedEnd(std::string_view text);
std::vector<std::string> splitLines(std::string_view text);
std::string replaced(std::string text, std::string_view from, std::string_view to);
std::string join(const std::vector<std::string>& parts, std::string_view separator);

// The part in front of the first dot, such as the package of a path
std::string firstPart(std::string_view path);

// Breaks a line between words, before it gets longer than 150 characters
std::string wrapped(const std::string& text, const std::string& firstIndent, const std::string& indent);

// Sorted, separated by commas, and wrapped
std::string wrappedNames(std::vector<std::string> names, const std::string& end = {});

}
