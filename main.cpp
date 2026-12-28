#include "console/fingerprint_console.hpp"
#include "console/transport_console.hpp"
#include "audio/loading/stem_loader.hpp"

#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string_view>

int main(int argc, char* argv[]) {
    if (argc == 1) {
        std::cout << "Hello PlaySet!\n";
        return 0;
    }
    const auto command = std::string_view(argv[1]);
    const bool valid_arguments =
        ((command == "--inspect" || command == "--fingerprint") && argc == 3) ||
        (command == "--transport" && (argc == 3 || argc == 4)) ||
        (command == "--relink" && argc == 4);
    if (!valid_arguments) {
        std::cerr << "Usage: PlaySet --inspect|--fingerprint <stem-folder>\n"
                     "       PlaySet --transport <stem-folder|project-folder|song.plsong|set.als> [set-file]\n"
                     "       PlaySet --relink <song.plsong> <replacement-folder>\n";
        return 1;
    }
    try {
        if (command == "--relink") {
            playset::run_relink_console(argv[2], argv[3], std::cin, std::cout, std::cerr);
            return 0;
        }
        if (command == "--fingerprint") {
            playset::inspect_stem_fingerprints(argv[2], std::cout);
            return 0;
        }
        if (command == "--transport") {
            const auto selected_set = argc == 4
                ? std::optional<std::filesystem::path>(argv[3]) : std::nullopt;
            playset::run_transport_console(std::filesystem::path(argv[2]), std::cin, std::cout, std::cerr,
                selected_set);
            return 0;
        }
        auto song = playset::prepare_stems(argv[2]);
        std::cout << "Prepared " << song.stems.size() << " stems at " << song.sample_rate
                  << " Hz; duration " << song.duration_seconds << " seconds.\n";
        for (const auto& stem : song.stems) {
            const auto& info = stem.info();
            std::cout << info.path.filename().string() << ": " << info.channels << " channels, "
                      << info.sample_rate << " Hz, " << info.frames << " source frames\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "PlaySet: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
