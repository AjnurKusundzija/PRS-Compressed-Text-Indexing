#include "document_input/document_loader.hpp"
#include "fm_index/fm_index.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Exception, class Function>
void rejects(Function operation) {
    try { operation(); }
    catch (const Exception&) { return; }
    throw std::runtime_error("Expected exception was not thrown");
}

struct Fixture {
    std::filesystem::path directory;
    std::filesystem::path file;
    Fixture() {
        directory = std::filesystem::current_path() /
            ("txt-fixture-" + std::to_string(std::random_device{}()));
        require(std::filesystem::create_directory(directory), "Cannot create fixture directory");
        file = directory / std::filesystem::u8path(u8"tekst č sa razmacima.TXT");
    }
    ~Fixture() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
    void write(const std::string& bytes) const {
        std::ofstream output(file, std::ios::binary);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        require(static_cast<bool>(output), "Cannot write test input");
    }
};
}

int main() {
    try {
        Fixture fixture;
        fixture.write(std::string("\xEF\xBB\xBF") + u8"BANANA\r\nč\rANA\n");
        const auto text = document_input::load_document(fixture.file);
        require(text == u8"BANANA\nč\nANA\n", "BOM/newline normalization failed");
        const fm_index::FMIndex index(text);
        require(index.locate("ANA") == std::vector<std::size_t>({1, 3, 10}), "Wrong multiline positions");
        require(index.locate(u8"č") == std::vector<std::size_t>({7}), "Wrong UTF-8 byte position");

        for (const auto& bytes : std::vector<std::string>{"", "\r", "\r\n", "\n", "A\r\r\nB",
                 u8"čćšđž € 😀", std::string("a\0b", 3), "\xEF\xBB\xBF"}) {
            fixture.write(bytes);
            (void)document_input::load_document(fixture.file);
        }
        fixture.write("A\r\r\nB");
        require(document_input::load_document(fixture.file) == "A\n\nB", "Consecutive line breaks");
        fixture.write(std::string(8191, 'a') + u8"č\r\nB");
        require(document_input::load_document(fixture.file) == std::string(8191, 'a') + u8"č\nB",
                "UTF-8 spanning read buffers");
        fixture.write(std::string(8192, 'a'));
        require(document_input::load_document(fixture.file).size() == 8192, "Exact buffer length");

        for (const auto& bytes : std::vector<std::string>{"\x80", "\xC0\xAF", "\xE2\x82",
                 "\xE2\x28\xA1", "\xE0\x80\x80", "\xED\xA0\x80",
                 "\xF0\x80\x80\x80", "\xF4\x90\x80\x80", "\xFF\xFE"}) {
            fixture.write(bytes);
            rejects<std::runtime_error>([&] { document_input::load_document(fixture.file); });
        }
        document_input::LoadOptions options;
        fixture.file.replace_extension(".FASTA");
        const std::string genome = ">sample\n" + std::string(16U * 1024U * 1024U, 'A');
        fixture.write(genome);
        require(document_input::load_document(fixture.file) == genome, "Large FASTA text changed");
        options.max_text_bytes = 4;
        fixture.write("ABCD");
        require(document_input::load_document(fixture.file, options) == "ABCD", "Exact limit");
        fixture.write("ABCDE");
        rejects<std::runtime_error>([&] { document_input::load_document(fixture.file, options); });
        fixture.write("\xEF\xBB\xBF" "AB");
        rejects<std::runtime_error>([&] { document_input::load_document(fixture.file, options); });
        options.max_text_bytes = 0;
        rejects<std::invalid_argument>([&] { document_input::load_document(fixture.file, options); });
        rejects<std::runtime_error>([&] { document_input::load_document(fixture.directory / "missing.txt"); });
        rejects<std::runtime_error>([&] { document_input::load_document(fixture.directory / "file.docx"); });
        std::cout << "TXT loading, UTF-8, normalization, limits and FMIndex integration passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
