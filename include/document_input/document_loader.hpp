#pragma once

#include <cstddef>
#include <filesystem>
#include <limits>
#include <string>

namespace document_input {

struct LoadOptions {
    // Callers can set a smaller limit on raw bytes before normalization.
    std::size_t max_text_bytes = (std::numeric_limits<std::size_t>::max)();
};

// Load a UTF-8 TXT document, removing an initial UTF-8 BOM and converting
// CRLF/CR line endings to LF. Empty text is valid.
// Returns owned text; FMIndex positions refer to bytes in this returned text.
// Throws std::invalid_argument for invalid options and std::runtime_error for
// unsupported formats, I/O errors, invalid UTF-8 or text exceeding the limit.
std::string load_document( const std::filesystem::path& path, const LoadOptions& options = {});

} 
