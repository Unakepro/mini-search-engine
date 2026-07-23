# Mini Search Engine

A small local search engine written in C++20. It can search `.md` and `.txt` files, show short
snippets, and save its index for later use.

[![CI](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml)

## Demo

<!-- Optional: add a GIF or short video here later. -->
<!-- Example: ![Demo](docs/demo/search_demo.gif) -->

A short demo can show a query, the best results, snippets, and search time.

## Quick Start

Build the project:

```bash
cmake --preset dev
cmake --build --preset dev --parallel 2
```

Run a search:

```bash
./build/dev/search_engine --docs ./data/docs --query "graph shortest path" --top 5
```

Run with benchmark timing:

```bash
./build/dev/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
```

Save the index:

```bash
./build/dev/search_engine --docs ./data/docs --save-index ./data/search.mse
```

Search with the saved index:

```bash
./build/dev/search_engine --index ./data/search.mse --query "database index query" --top 5
```

The first command reads the documents and creates `search.mse`. The second command opens that file
directly, so it does not need to build the index again.

## Example Output

```text
Mini Search Engine started

Loaded documents 20 in 4.77588 ms

Indexing time: 17.947 ms

Query time: 0.865958 ms
Results: 3

shortest_paths.md 9.7478
# Shortest Paths Shortest path algorithms find a minimum-cost route through a graph. The cost ...

graph_algorithms.md 8.22432
... standard tool for finding an unweighted shortest path. Depth-first search follows a branch until it cannot continue ...
```

## Features

- Loads `.md` and `.txt` files from folders and subfolders
- Splits text into searchable words
- Builds an inverted index, which connects words to documents
- Gives matching documents a BM25 score
- Shows the best results with short snippets
- Saves and loads the search index
- Checks saved index files before using them
- Provides CLI and benchmark timing output
- Includes CTest unit tests and GitHub Actions CI

## How It Works

```text
Read Files -> Find Words -> Build Index -> Score Matches -> Show Results
```

The program reads Markdown and text files from a folder. It splits their text into words and
remembers which documents contain each word.

When you search, the program gives every matching document a score. It shows the documents with the
highest scores and a short piece of matching text.

The built index can be saved to one file. That file also stores the document text needed for search
results and snippets. Loading it is faster than reading and indexing all documents again.

## Benchmark Mode

`--benchmark` prints:

- document or index loading time;
- indexing time when using `--docs`;
- index saving time when using `--save-index`;
- query time;
- number of results.

Query time includes ranking and snippet generation.

## Benchmark Harness

The separate benchmark uses the same generated documents on every run. This makes different runs
easier to compare:

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
./build/benchmarks/search_benchmarks large --warmup 5 --iterations 30 --cold-load
```

Profiles:

- `small`: 100 documents, 1 MiB;
- `medium`: 1,000 documents, 10 MiB;
- `large`: 10,000 documents, 100 MiB.

The benchmark runs a few warm-ups before measuring. It checks that search results stay the same. It
also measures index build, save, and load time.

The [first benchmark report](docs/benchmarks/pre_optimization_baseline.md) contains the old speed
results.

The [search speed report](docs/benchmarks/top_k_optimization_results.md) shows the results after
making search faster.

The [saved index report](docs/benchmarks/persistent_index_results.md) compares opening a saved index
with building it again.

The [large saved index report](docs/benchmarks/large_persistence_results.md) includes durable save,
warm load, and cold-load results for the 100 MiB profile.

## Sample Corpus

`data/docs` contains 20 Markdown documents across algorithms, systems, databases, networking, security, and machine learning.

The corpus uses overlapping technical vocabulary, such as cache, index, query, replication, latency, memory, ranking, and retrieval, so BM25 ranking can be demonstrated with realistic queries.

Example queries:

```bash
./build/dev/search_engine --docs ./data/docs --query "cache consistency" --top 5 --benchmark
./build/dev/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
./build/dev/search_engine --docs ./data/docs --query "vector search embeddings" --top 5 --benchmark
```

## Testing

```bash
ctest --preset dev
```

Tests cover document loading, tokenization, ranking, snippets, index saving and loading, bad index
files, and CLI commands.

## Limitations

- No phrase search yet
- No `AND` or `OR` queries yet
- Simple snippet generation
- Word splitting does not fully support every language yet

## Future Work

- Search for exact phrases
- `AND` and `OR` queries
- Better snippets
- Larger speed tests
