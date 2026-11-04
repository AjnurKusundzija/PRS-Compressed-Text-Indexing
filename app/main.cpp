#include "fm_index/fm_index.hpp"

#include <exception>
#include <iostream>
#include <string>

int main() {
    try {
        std::cout << "FM-index: unesite tekst u jednom redu.\nTekst: ";
        std::string text;
        if (!std::getline(std::cin, text)) {
            if (std::cin.eof() && !std::cin.bad()) {
                std::cout << "\nKraj rada.\n";
                return 0;
            }
            std::cerr << "Greska pri citanju teksta.\n";
            return 1;
        }

        const fm_index::FMIndex index(text);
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
