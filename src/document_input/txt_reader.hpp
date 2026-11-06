#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace document_input::detail {

// Read raw file bytes up to max_bytes. UTF-8 validation and normalization
// are handled separately before the text is passed to FMIndex.
std::string read_txt_bytes(const std::filesystem::path& path, std::size_t max_bytes);

} 
