#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// SHA-256 as 64 lowercase hexadecimal digits.
std::string sha256(std::string_view data);

// sha256File is empty when the file cannot be read.
std::optional<std::string> sha256File(const std::filesystem::path& file);
