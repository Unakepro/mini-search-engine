#include <iostream>
#include <string>
#include "document_loader.hpp"
#include "search_engine.hpp"


const std::string path = "./data/docs";



int main() {

    std::cout << "Mini Search Engine started\n" << std::endl;

    auto files = load_documents(path);

    std::cout << "Loaded documents " << files.size() << "\n\n";

    SearchEngine engine;
    engine.build(files);

    auto results = engine.search("cache consistency", 5);

    for(const auto& result: results) {
        const auto& doc = engine.get_document(result.doc_id);
        std::cout << doc.title << ' ' << result.score << std::endl;
    }

    return 0;
}