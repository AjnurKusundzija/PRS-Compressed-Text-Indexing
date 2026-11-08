#include "text_normalization.hpp"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace document_input::detail {
namespace {

void validate_utf8(std::string_view text) {

    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i++]);
        if (first < 0x80U) {
            continue; // ASCII, including newlines, uses one byte.
        }

        unsigned int remaining = 0;
        std::uint32_t codepoint = 0;
        std::uint32_t minimum = 0;

        if (first >= 0xC2U && first <= 0xDFU) {
            remaining = 1;
            codepoint = first & 0x1FU;
            minimum = 0x80U;

        } else if (first >= 0xE0U && first <= 0xEFU) {
            remaining = 2;
            codepoint = first & 0x0FU;
            minimum = 0x800U;

        } else if (first >= 0xF0U && first <= 0xF4U) {
            remaining = 3;
            codepoint = first & 0x07U;
            minimum = 0x10000U;

        } else {
            throw std::runtime_error("TXT is not valid UTF-8; save the file as UTF-8");
        }

        for (unsigned int j = 0; j < remaining; ++j) {
            if (i == text.size()) {
                throw std::runtime_error("TXT ends with an incomplete UTF-8 sequence");
            }
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xC0U) != 0x80U) {
                throw std::runtime_error("TXT contains an invalid UTF-8 continuation byte");
            }
            codepoint = (codepoint << 6U) | (next & 0x3FU);
        }

        // Reject overlong encodings, UTF-16 surrogates and values above Unicode.
        if (codepoint < minimum || codepoint > 0x10FFFFU ||
            (codepoint >= 0xD800U && codepoint <= 0xDFFFU)) {
            throw std::runtime_error("TXT contains an invalid UTF-8 code point");
        }
    }
}

} 

void normalize_utf8_text(std::string& text) {
    validate_utf8(text);

    constexpr std::string_view bom = "\xEF\xBB\xBF";
    const bool has_bom = std::string_view(text).substr(0, bom.size()) == bom;
    std::size_t write_position = 0;
    for (std::size_t read_position = has_bom ? bom.size() : 0;
         read_position < text.size(); ++read_position) {
        char value = text[read_position];
        if (value == '\r') {
            if (read_position + 1 < text.size() && text[read_position + 1] == '\n') {
                ++read_position;
            }
            value = '\n';
        }
        text[write_position++] = value;
    }
    text.resize(write_position);
}

} 
