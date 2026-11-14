#include "document_input/document_loader.hpp"

#include "text_normalization.hpp"
#include "txt_reader.hpp"

#include <stdexcept>

namespace document_input {

std::string load_document(const std::filesystem::path& path, const LoadOptions& options) {

    if (options.max_text_bytes == 0) throw std::invalid_argument("Text size limit must be positive");

    // ASCII-only case folding suffices for the supported extension.
    auto extension = path.extension().u8string();
    for (char& value : extension) {
        if (value >= 'A' && value <= 'Z') {
            value = static_cast<char>(value - 'A' + 'a');
        }
    }
    if (extension != ".txt" && extension != ".fa" && extension != ".fasta" && extension != ".fna")
        throw std::runtime_error("Unsupported document format; expected TXT or plain FASTA");

    auto text = detail::read_txt_bytes(path, options.max_text_bytes);
    detail::normalize_utf8_text(text);
    return text;
}

}
