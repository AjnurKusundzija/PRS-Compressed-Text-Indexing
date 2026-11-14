#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace document_input {

struct LoadOptions {
    // Limit input text bytes before normalization, not total index memory. our limit 16 MiB
    std::size_t max_text_bytes = 16U * 1024U * 1024U;
};

// Load a UTF-8 TXT document, removing an initial UTF-8 BOM and converting
// CRLF/CR line endings to LF. Empty text is valid.
// Returns owned text; FMIndex positions refer to bytes in this returned text.
// Throws std::invalid_argument for invalid options and std::runtime_error for
// unsupported formats, I/O errors, invalid UTF-8 or text exceeding the limit.
std::string load_document( const std::filesystem::path& path, const LoadOptions& options = {});

} 
