# Mini Search Engine

A small C++20 search engine that indexes local Markdown and text documents, ranks results with BM25, and returns readable snippets for matched documents.

The project is built from scratch and focuses on the core components of a search engine:

* document loading
* tokenization
* inverted index construction
* BM25 ranking
* top-k search
* result snippets
* command-line interface
* unit tests
* benchmark timing output

## Overview

This project implements a local search engine for `.md` and `.txt` documents.
It recursively loads documents from a directory, tokenizes their content, builds an inverted index, and answers search queries using BM25 scoring.

The goal is to demonstrate how search systems work internally, without relying on external search libraries.

Example query:

```bash
./build/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
```

Example result:

```text
Mini Search Engine started

Loaded documents 20 in 0.700292 ms

Indexing time: 14.396 ms

Query time: 0.951667 ms
Results: 5

database_indexes.md 2.47333
# Database Indexes

A database index is an auxiliary data structure that helps a query fin ...
```

## Features

* Recursive document loading from local directories
* Support for `.md` and `.txt` files
* Text normalization and tokenization
* Stop-word removal
* Inverted index with per-document term frequencies
* BM25 ranking
* Top-k result trimming
* Search result snippets
* Benchmark mode for loading, indexing, and query timing
* Unit tests using CTest
* Sample technical corpus with 20 Markdown documents


## Project Structure

```text
mini-search-engine/
  src/
    main.cpp
    document.hpp
    document_loader.hpp
    document_loader.cpp
    tokenizer.hpp
    tokenizer.cpp
    inverted_index.hpp
    inverted_index.cpp
    search_engine.hpp
    search_engine.cpp

  tests/
    mini_search_tests.cpp

  data/
    docs/
      algorithms/
      systems/
      databases/
      networking/
      security/
      machine_learning/

  CMakeLists.txt
  README.md
```

## Build

Requirements:

* C++20 compiler
* CMake 3.24+

Build the project:

```bash
cmake -S . -B build
cmake --build build
```

## Run

Basic search:

```bash
./build/search_engine --docs ./data/docs --query "cache consistency" --top 5
```

Search with benchmark timing:

```bash
./build/search_engine --docs ./data/docs --query "cache consistency" --top 5 --benchmark
```

Arguments:

```text
--docs       Path to the document directory
--query      Search query
--top        Number of results to return, default is 10
--benchmark  Print loading, indexing, and query timing
```

## Example Queries

```bash
./build/search_engine --docs ./data/docs --query "cache consistency" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "graph shortest path" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "replication consistency latency" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "authentication encryption" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "vector search embeddings" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "memory management cache" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "tcp congestion control" --top 5 --benchmark
```

## Sample Output

Query:

```bash
./build/search_engine --docs ./data/docs --query "graph shortest path" --top 5 --benchmark
```

Example output:

```text
Mini Search Engine started

Loaded documents 20 in 1.3555 ms

Indexing time: 14.8648 ms

Query time: 1.07779 ms
Results: 5

shortest_paths.md 9.7478
# Shortest Paths

Shortest path algorithms find a minimum-cost route through a graph. The ...

graph_algorithms.md 8.22432
... standard tool for finding an unweighted shortest path. Depth-first search follows a branch until it cannot continue ...
```

## Ranking

The search engine uses BM25 instead of raw term frequency.

BM25 considers:

* how often a query term appears in a document;
* how rare the term is across the corpus;
* how long the document is compared to the average document length.

This helps prevent long documents from ranking highly only because they contain more words.

The implementation uses standard BM25 parameters:

```text
k1 = 1.5
b  = 0.75
```

## Snippets

Each search result includes a short snippet from the document body.
The snippet is selected around query terms and is intended to show why the document matched the search query.

Example:

```text
distributed_cache.md 2.21732
# Distributed Cache Systems

A distributed cache stores frequently requested data across multiple m ...
```

Snippet generation is intentionally simple in the current version. It is designed for readability and demonstration, not for full production-grade highlighting.

## Benchmark Mode

Benchmark mode prints three timing measurements:

```text
Loading time   Time spent reading documents from disk
Indexing time  Time spent building the search index
Query time     Time spent ranking results and generating snippets
```

Example:

```text
Loaded documents 20 in 4.41771 ms
Indexing time: 13.6738 ms
Query time: 0.850917 ms
Results: 5
```

The current sample corpus contains 20 Markdown documents. Timing values depend on the machine, compiler, build type, and filesystem cache.

## Sample Corpus

The repository includes a technical sample corpus under `data/docs/`.

Topics include:

* algorithms
* distributed systems
* databases
* networking
* security
* machine learning

The corpus is designed to test overlapping technical vocabulary such as:

```text
cache
index
query
search
replication
consistency
latency
memory
ranking
authentication
encryption
```

This makes BM25 ranking and snippets more meaningful than a tiny two-document demo.

## Testing

The project includes unit tests for the core search pipeline.

Covered areas:

* tokenizer behavior
* inverted index construction
* posting list term frequencies
* BM25 search ranking
* empty query handling
* no-result queries
* top-k result trimming
* snippet generation
* document loader behavior

Run tests:

```bash
cmake --build build
ctest --test-dir build --output-on-failure
```

Expected result:

```text
100% tests passed
```

## Design Notes

### Document Loader

The document loader recursively scans a directory and loads supported files.
Currently supported extensions:

```text
.md
.txt
```

Unsupported files are ignored.

### Tokenizer

The tokenizer:

* converts text to lowercase;
* keeps alphanumeric characters;
* preserves useful programming symbols such as `+`, `#`, and `_`;
* removes common stop words;
* removes very short tokens.

### Inverted Index

The inverted index maps terms to posting lists:

```text
term -> [{ doc_id, term_frequency }]
```

This allows the search engine to quickly find documents containing a query term.

### Search Engine

The search engine:

1. tokenizes the query;
2. looks up posting lists;
3. computes BM25 scores;
4. accumulates document scores;
5. sorts results by score;
6. trims results to top-k;
7. generates snippets.

## Limitations

Current limitations:

* no phrase search;
* no boolean query parser;
* no persistent index storage;
* no incremental indexing;
* no Unicode-aware tokenization;
* snippets can still cut words or include Markdown headings;
* benchmark mode is simple and intended for local comparison only.
