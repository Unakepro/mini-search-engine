#include <iostream>
#include <string>
#include "document_loader.hpp"
#include "tokenizer.hpp"
#include "inverted_index.hpp"


std::string path = "./data/docs";


void print_postings(const InvertedIndex& index, const std::string& term) {
    
    const auto* postings = index.find(term);

    std::cout << "word " << term  << " found in \n";
    if (postings) {
        
        for (const auto& posting : *postings) {
            std::cout <<  " doc_id=" << posting.doc_id
                    << " frequency=" << posting.term_frequency
                    << "\n";
        }
    } 
    else {
        std::cout << "Term not found\n";
    }

    std::cout << "\n\n";
}


int main() {

    std::cout << "Mini Search Engine started\n" << std::endl;

    auto files = load_documents(path);

    std::cout << "Loaded documents " << files.size() << "\n\n";

    InvertedIndex index;

    for(const auto& file: files) {
        auto tokens = tokenize(file.body);
        index.add_document(file, tokens);
    }

    std::cout << "Unique words " << index.vocabulary_size() << std::endl;

    print_postings(index, "cache");
    print_postings(index, "graph");
    print_postings(index, "systems");


    return 0;
}