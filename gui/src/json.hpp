#pragma once

#include <map>
#include <optional>
#include <string>

// topLevelStrings returns the string members of a JSON object, unescaped.
// Members of nested objects are skipped, so a "name" inside "author" is never
// mistaken for the object's own. Nothing when the text is not a JSON object.
std::optional<std::map<std::string, std::string>> topLevelStrings(const std::string& json);
