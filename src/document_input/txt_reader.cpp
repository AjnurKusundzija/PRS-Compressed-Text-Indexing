#include "txt_reader.hpp"

#include <array>
#include <fstream>
#include <stdexcept>

namespace document_input::detail {

std::string read_txt_bytes(const std::filesystem::path& path, std::size_t max_bytes) {

    if (max_bytes == 0)  throw std::invalid_argument("Text size limit must be positive");

    if (!std::filesystem::is_regular_file(path))  throw std::runtime_error("TXT path must point to an existing regular file");

    std::ifstream input(path, std::ios::binary);

    if (!input)  throw std::runtime_error("Cannot open TXT file for reading");
    

    std::string text;
    const auto file_bytes = std::filesystem::file_size(path);
    if (file_bytes > max_bytes || file_bytes > text.max_size()) {
        throw std::runtime_error("TXT file exceeds the configured or addressable text size");
    }
    text.reserve(static_cast<std::size_t>(file_bytes));
    std::array<char, 64 * 1024> buffer;

    while (true) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto bytes_read = static_cast<std::size_t>(input.gcount());

        // text.size() never exceeds max_bytes. Subtraction avoids overflow
        // that could occur in text.size() + bytes_read for extreme limits.
        if (bytes_read > max_bytes - text.size()) {
            throw std::runtime_error("TXT file exceeds the configured text byte limit");
        }
        text.append(buffer.data(), bytes_read);

        if (input.bad() || (input.fail() && !input.eof())) {
            throw std::runtime_error("Error while reading TXT file");
        }
        if (input.eof())  break;
        
    }

    return text;
}

} 
