#include "document_loader.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
std::string read_file_content(const fs::path& file_path) {
    if (fs::exists(file_path) && fs::is_regular_file(file_path)) {
        std::ifstream file;

        file.open(file_path, std::ios::binary);

        if (!file) {
            throw std::runtime_error("File cannot be opened: " + file_path.string());
        }

        const auto file_size = fs::file_size(file_path);

        if (file_size > std::numeric_limits<std::size_t>::max() ||
            file_size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
            throw std::runtime_error("File is too large to read: " + file_path.string());
        }

        std::string body(static_cast<std::size_t>(file_size), '\0');

        if (!body.empty()) {
            file.read(body.data(), static_cast<std::streamsize>(body.size()));

            if (!file) {
                throw std::runtime_error("File could not be read completely: " +
                                         file_path.string());
            }
        }

        return body;
    } else {
        throw std::runtime_error("File does not exist or is not a file: " + file_path.string());
    }
}
} // namespace

std::vector<Document> load_documents(const std::string& docs_dir) {
    std::vector<fs::path> paths;

    if (fs::exists(docs_dir) && fs::is_directory(docs_dir)) {

        for (const auto& entry : fs::recursive_directory_iterator(docs_dir)) {

            if (fs::is_regular_file(entry.path())) {
                if (entry.path().extension() == ".md" || entry.path().extension() == ".txt") {
                    paths.push_back(entry.path());
                }
            }
        }
    } else {
        throw std::runtime_error("Folder does not exist or is not a directory: " + docs_dir);
    }

    std::sort(paths.begin(), paths.end());

    std::vector<Document> files;
    for (const auto& file_path : paths) {
        auto body = read_file_content(file_path);

        files.push_back({file_path.string(), file_path.filename().string(), body});
    }

    return files;
}
