#include "fm_index/fm_index.hpp"
#include "fm_index/backward_search.hpp"
#include "fm_index/bwt.hpp"
#include "fm_index/c_table.hpp"
#include "fm_index/checkpoint_rank.hpp"
#include "fm_index/locate.hpp"
#include "fm_index/suffix_array.hpp"
#include "document_input/document_loader.hpp"

#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string>
#include <stdexcept>
#include <utility>
#include <vector>
#ifdef _OPENMP
#include <omp.h>
#endif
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

// Actual team size of a parallel region (respects OMP_NUM_THREADS); 1 when
// the program is built without OpenMP.
int openmp_threads() {
#ifdef _OPENMP
    int threads = 1;
#pragma omp parallel default(none) shared(threads)
    {
#pragma omp single
        threads = omp_get_num_threads();
    }
    return threads;
#else
    return 1;
#endif
}

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

void print_phase(const char* name, double seconds) {
    std::cout << std::left << std::setw(18) << name << std::right << std::fixed
              << std::setprecision(3) << std::setw(9) << seconds << " s\n";
}

// Builds the index phases in the same order as FMIndex and reports the
// wall-clock time of each phase. The BWT is moved into the rank structure,
// so peak memory matches the normal build.
//
// With a pattern, the query phases are timed too: backward search (count) and
// locate (extract SA rows + sort positions) for that pattern.
void run_timing(const std::filesystem::path& path, const std::string& pattern) {
    std::cout << "Niti (OpenMP): " << openmp_threads() << '\n';

    auto start = Clock::now();
    const std::string text = document_input::load_document(path);
    print_phase("Ucitavanje:", seconds_since(start));

    const auto build_start = Clock::now();
    start = build_start;
    const auto suffix_array = fm_index::build_suffix_array(text);
    print_phase("Sufiksni niz:", seconds_since(start));

    start = Clock::now();
    auto bwt = fm_index::build_bwt(text, suffix_array);
    print_phase("BWT:", seconds_since(start));

    start = Clock::now();
    const auto c_table = fm_index::build_c_table(bwt);
    print_phase("C tabela:", seconds_since(start));

    start = Clock::now();
    const fm_index::CheckpointRank rank(std::move(bwt));
    print_phase("Rank (Occ):", seconds_since(start));

    print_phase("Ukupno izgradnja:", seconds_since(build_start));
    std::cout << "Duzina teksta: " << text.size() << " bajtova, BWT: " << rank.size()
              << " simbola, abeceda: " << rank.alphabet_size() << " simbola.\n";

    if (!pattern.empty()) {
        start = Clock::now();
        const auto matches = fm_index::backward_search(pattern, c_table, rank);
        print_phase("Backward search:", seconds_since(start));

        start = Clock::now();
        const auto positions = fm_index::locate(suffix_array, matches);
        print_phase("Locate:", seconds_since(start));
        std::cout << "Pojavljivanja: " << positions.size() << '\n';
    }
}
}

int main(int argc, char** argv) {
    try {
        const auto arguments = command_arguments(argc, argv);
        if (arguments.size() == 2 && arguments[1] == "--help") {
            std::cout << "Usage: fm_index_cli [--file PATH | --load-only PATH | --timing PATH [PATTERN]]\n"
                         "No arguments: enter one line of text interactively.\n"
                         "--file PATH: load UTF-8 text (.txt, .fa, .fasta, .fna).\n"
                         "--load-only PATH: load the document, print its normalized size and exit.\n"
                         "--timing PATH [PATTERN]: build the index, print the time of each phase and exit.\n"
                         "  With PATTERN, also time backward search and locate for it.\n"
                         "  The thread count follows OMP_NUM_THREADS in OpenMP builds.\n"
                         "Enter search patterns after the index is built.\n"
                         "Positions are zero-based byte offsets after BOM/newline normalization.\n";
            return 0;
        }
        const bool load_only = arguments.size() == 3 && arguments[1] == "--load-only";
        const bool timing = (arguments.size() == 3 || arguments.size() == 4) && arguments[1] == "--timing";
        const bool file_mode =
            load_only || timing || (arguments.size() == 3 && arguments[1] == "--file");
        if (arguments.size() != 1 && (!file_mode || arguments[2].empty())) {
            throw std::invalid_argument(
                "Usage: fm_index_cli [--file PATH | --load-only PATH | --timing PATH [PATTERN]]; see --help");
        }
#ifdef _OPENMP
        // Use exactly the requested number of threads, as in the lab examples.
        omp_set_dynamic(0);
#endif
        if (timing) {
            run_timing(std::filesystem::u8path(arguments[2]), arguments.size() == 4 ? arguments[3] : std::string());
            return 0;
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
