#pragma once

#include <string>

namespace document_input::detail {

// Validate UTF-8, remove an initial BOM, and convert CRLF/CR to LF in place.
void normalize_utf8_text(std::string& text);

} 
