#include <iostream>
#include <string>
#include "document_loader.hpp"
#include "search_engine.hpp"



int main(int argc, char* argv[]) {
    std::string docs_dir;
    std::string query;
    std::size_t top_k = 10;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--docs" && i+1 < argc) {
            docs_dir = std::string(argv[++i]);
        } 
        else if (arg == "--query" && i+1 < argc) {
            query = std::string(argv[++i]);
        } 
        else if (arg == "--top" && i+1 < argc) {
            top_k = static_cast<std::size_t>(std::stoul(argv[++i]));
        }
        else {
            std::cout << "Wrong argument used" << std::endl;
            return 1;
        }
    }

    if (docs_dir.empty() || query.empty()) {
        std::cout << "Wrong argument or missing value" << std::endl;
        std::cout << "Usage: --docs ./data/docs --query \"cache consistency\" --top 5\n";        
        
        return 1;
    }   
    

    std::cout << "Mini Search Engine started\n" << std::endl;

    auto files = load_documents(docs_dir);

    std::cout << "Loaded documents " << files.size() << "\n\n";

    SearchEngine engine;
    engine.build(files);

    auto results = engine.search(query, top_k);

    if (results.empty()) {
        std::cout << "No results found\n";
    } 
    else {
        for (const auto& result : results) {
            const auto& doc = engine.get_document(result.doc_id);
            std::cout << doc.title << ' ' << result.score << '\n';
            std::cout << result.snippet << '\n';
        }
    }

    return 0;
}