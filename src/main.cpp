#include "console_view.hpp"
#include "windows_storage.hpp"

#include <filesystem>
#include <iostream>
#include <string_view>

using namespace std;

int main(int argc, char* argv[]) {
    try {
        if (argc > 3 || (argc > 1 && (string_view(argv[1]) != "--data-dir" || argc != 3))) {
            cerr << "Usage: personal_assistant [--data-dir DIRECTORY]\n";
            return 2;
        }
        const auto directory = argc == 3 ? filesystem::path(argv[2]) :
            filesystem::path("assistant-data");
        pa::CsvRepository repository(directory);
        pa::CngPasswordHasher passwords;
        pa::AssistantController controller(repository, passwords);
        pa::ConsoleView view(controller);
        view.run();
    } catch (const exception& error) {
        cerr << "Startup error: " << error.what() << '\n';
        return 1;
    }
}
