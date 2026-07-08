#include <iostream>
#include <string>
#include "document_loader.hpp"
#include "search_engine.hpp"
#include <chrono>
#include <vector>



int main(int argc, char* argv[]) {
    std::string docs_dir;
    std::string query;
    std::size_t top_k = 10;

    bool benchmark_enabled = false;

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
        else if (arg == "--benchmark") {
            benchmark_enabled = true;
        }
        else {
            std::cout << "Wrong argument used" << std::endl;
            return 1;
        }
    }

    if (docs_dir.empty() || query.empty()) {
        std::cout << "Wrong argument or missing value" << std::endl;
        std::cout << "Usage: --docs ./data/docs --query \"cache consistency\" --top 5 [--benchmark]\n";        
        
        return 1;
    }   
    

    std::cout << "Mini Search Engine started\n" << std::endl;

    std::vector<Document> files;

    auto load_start = std::chrono::steady_clock::now();
    files = load_documents(docs_dir);
    auto load_end = std::chrono::steady_clock::now();

    auto load_ms = std::chrono::duration<double, std::milli>(load_end - load_start).count();

    if (benchmark_enabled) {
        std::cout << "Loaded documents " << files.size() << " in " << load_ms << " ms\n\n";
    } 
    else {
        std::cout << "Loaded documents " << files.size() << "\n\n";
    }


    SearchEngine engine;

    auto build_start = std::chrono::steady_clock::now();
    engine.build(files);
    auto build_end = std::chrono::steady_clock::now();

    auto build_ms = std::chrono::duration<double, std::milli>(build_end - build_start).count();

    if (benchmark_enabled) {
        std::cout << "Indexing time: " << build_ms << " ms\n\n";
    } 

    
    auto search_start = std::chrono::steady_clock::now();
    auto results = engine.search(query, top_k);
    auto search_end = std::chrono::steady_clock::now();

    auto search_ms = std::chrono::duration<double, std::milli>(search_end - search_start).count();

    if (benchmark_enabled) {
        std::cout << "Query time: " << search_ms << " ms\n";
        std::cout << "Results: " << results.size() << "\n\n";
    } 


    if (results.empty()) {
        std::cout << "No results found\n";
    } 
    else {
        for (const auto& result: results) {
            const auto& doc = engine.get_document(result.doc_id);
            std::cout << doc.title << ' ' << result.score << '\n';
            std::cout << result.snippet << '\n';
        }
    }

    return 0;
}