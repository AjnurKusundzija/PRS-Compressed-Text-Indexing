#include "fm_index/fm_index.hpp"
#include "document_input/document_loader.hpp"

#include <exception>
#include <iostream>
#include <string>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {
// Windows narrow argv may lose characters in document paths. Read the native
// Unicode command line and represent arguments as UTF-8 on every platform.
std::vector<std::string> command_arguments(int argc, char** argv) {
#ifdef _WIN32
    (void)argc;
    (void)argv;
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) throw std::runtime_error("Cannot read command-line arguments");
    std::vector<std::string> arguments;
    try {
        for (int i = 0; i < count; ++i) {
            arguments.push_back(std::filesystem::path(wide[i]).u8string());
        }
    } catch (...) {
        LocalFree(wide);
        throw;
    }
    LocalFree(wide);
    return arguments;
#else
    return {argv, argv + argc};
#endif
}
}

int main(int argc, char** argv) {
    try {
        const auto arguments = command_arguments(argc, argv);
        if (arguments.size() == 2 && arguments[1] == "--help") {
            std::cout << "Usage: fm_index_cli [--file PATH | --load-only PATH]\n"
                         "No arguments: enter one line of text interactively.\n"
                         "--file PATH: load UTF-8 text (.txt, .fa, .fasta, .fna).\n"
                         "--load-only PATH: load the document, print its normalized size and exit.\n"
                         "Enter search patterns after the index is built.\n"
                         "Positions are zero-based byte offsets after BOM/newline normalization.\n";
            return 0;
        }
        const bool load_only = arguments.size() == 3 && arguments[1] == "--load-only";
        const bool file_mode = load_only || (arguments.size() == 3 && arguments[1] == "--file");
        if (arguments.size() != 1 && (!file_mode || arguments[2].empty())) {
            throw std::invalid_argument("Usage: fm_index_cli [--file PATH | --load-only PATH]; see --help");
        }

        std::string text;
        if (file_mode) {
#ifdef _WIN32
            // Applies to interactive console input/output, not redirected pipes.
            SetConsoleCP(CP_UTF8);
            SetConsoleOutputCP(CP_UTF8);
#endif
            text = document_input::load_document(std::filesystem::u8path(arguments[2]));
            if (load_only) {
                std::cout << "Duzina ucitanog teksta: " << text.size() << " bajtova.\n";
                return 0;
            }
            std::cout << "Ucitan tekst: " << text.size() << " bajtova. Izgradnja FM-indeksa je u toku..."
                      << std::endl;
        } else {
            std::cout << "FM-index: unesite tekst u jednom redu.\nTekst: ";
            if (!std::getline(std::cin, text)) {
                if (std::cin.eof() && !std::cin.bad()) {
                    std::cout << "\nKraj rada.\n";
                    return 0;
                }
                std::cerr << "Greska pri citanju teksta.\n";
                return 1;
            }
        }

        const auto show_round = [](std::size_t round, std::size_t maximum) {
            std::cout << "Sortiranje: krug " << round << " (najvise " << maximum << ")." << std::endl;
        };
        const fm_index::FMIndex index(text, 256, file_mode ? +show_round : nullptr);
        // The index owns all query data; release the original text's buffer.
        std::string{}.swap(text);
        std::cout << "Indeks je izgradjen. Duzina teksta: " << index.size() << " bajtova.\n"
                  << "Unesite obrazac u jednom redu. Za izlaz zavrsite ulaz (EOF).\n";

        std::string pattern;
        while (true) {
            std::cout << "Obrazac: ";
            if (!std::getline(std::cin, pattern)) {
                if (std::cin.eof() && !std::cin.bad()) {
                    std::cout << "\nKraj rada.\n";
                    return 0;
                }
                std::cerr << "Greska pri citanju obrasca.\n";
                return 1;
            }
            if (pattern.empty()) {
                std::cout << "Obrazac mora sadrzavati barem jedan bajt.\n";
                continue;
            }

            const auto positions = index.locate(pattern);
            std::cout << "Broj pojavljivanja: " << positions.size() << "\nPozicije: [";
            for (std::size_t i = 0; i < positions.size(); ++i) {
                if (i != 0) {
                    std::cout << ", ";
                }
                std::cout << positions[i];
            }
            std::cout << "]\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "Greska: " << error.what() << '\n';
        return 1;
    }
}
