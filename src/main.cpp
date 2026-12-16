#include "console_view.hpp"
#include "windows_storage.hpp"

#include <filesystem>
#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    try {
        if (argc > 3 || (argc > 1 && (std::string_view(argv[1]) != "--data-dir" || argc != 3))) {
            std::cerr << "Usage: personal_assistant [--data-dir DIRECTORY]\n";
            return 2;
        }
        const auto directory = argc == 3 ? std::filesystem::path(argv[2]) :
            std::filesystem::path("assistant-data");
        pa::CsvRepository repository(directory);
        pa::CngPasswordHasher passwords;
        pa::AssistantController controller(repository, passwords);
        pa::ConsoleView view(controller);
        view.run();
    } catch (const std::exception& error) {
        std::cerr << "Startup error: " << error.what() << '\n';
        return 1;
    }
}
