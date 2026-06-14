#include <iostream>
#include <string>
#include "document_loader.hpp"


std::string path = "./data/docs";

int main() {

    std::cout << "Mini Search Engine started" << std::endl;

    auto files = load_documents(path);

    std::cout << "Loaded documents " << files.size() << "\n\n";

    for(const auto& file: files) {
        std::cout << file.id << ' ' << file.title << " body_size = " << file.body.size() << '\n';
    }

    return 0;
}