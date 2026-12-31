#include "linux_tree_watch.hpp"

#include <cstdlib>
#include <iostream>

int main() {
    try {
        const char* home = std::getenv("HOME");
        if (!home) throw std::runtime_error("HOME is not set.");
        const auto root = std::filesystem::path(home) / "term-project-sync";
        if (!std::filesystem::is_directory(std::filesystem::symlink_status(root))) {
            throw std::runtime_error("term-project-sync is not a directory.");
        }
        change_events::LinuxTreeWatch watch(root);
        std::cout << "READY\n" << std::flush;
        watch.wait(STDIN_FILENO, [] { std::cout << "CHANGE\n" << std::flush; });
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
