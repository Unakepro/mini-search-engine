#include "document_loader.hpp"

#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include <fstream>

namespace fs = std::filesystem;


namespace {
    std::string read_file_content(const fs::path& file_path) {
        if(fs::exists(file_path) && fs::is_regular_file(file_path)) {
            std::ifstream file;

            file.open(file_path, std::ios::binary);

            if(!file) {
                throw std::runtime_error("File cannot be opened: " + file_path.string());
            }

            std::string body;
            body.resize(fs::file_size(file_path));

            file.read(body.data(), body.size());

            return body;
        }
        else {
            throw std::runtime_error("File does not exist or is not a file: " + file_path.string());
        }
    }
}


std::vector<Document> load_documents(const std::string& docs_dir) {
    std::vector<fs::path> paths;

    if(fs::exists(docs_dir) && fs::is_directory(docs_dir)) {

        
        for (const auto& entry: fs::recursive_directory_iterator(docs_dir)) {

            if(fs::is_regular_file(entry.path())) {
                if (entry.path().extension() == ".md" || entry.path().extension() == ".txt" ) {
                    paths.push_back(entry.path());
                }
            }

        }
    }
    else {
        throw std::runtime_error("Folder does not exist or is not a directory: " + docs_dir);
    }

    std::sort(paths.begin(), paths.end());
    

    std::size_t counter = 0;

    std::vector<Document> files;
    for(const auto& file_path: paths) {
        auto body = read_file_content(file_path);

        files.push_back({counter++, file_path.string(), file_path.filename().string(), body});

    }


    return files;
}
