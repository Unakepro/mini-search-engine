# Mini Search Engine

A C++20 local search engine with an inverted index, BM25 ranking, snippets, benchmarks, tests, and a sample technical txt files.

[![CI](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml/badge.svg)](https://github.com/Unakepro/mini-search-engine/actions/workflows/ci.yml)

## Demo

<!-- Optional: add a GIF or short video here later. -->
<!-- Example: ![Demo](docs/demo/search_demo.gif) -->

A short demo can show a query, BM25-ranked results, snippets, and benchmark timings.

## Quick Start

Build the project:

```bash
cmake -S . -B build
cmake --build build
```

Run a search:

```bash
./build/search_engine --docs ./data/docs --query "graph shortest path" --top 5
```

Run with benchmark timing:

```bash
./build/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
```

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

- Recursively loads `.md` and `.txt` documents
- Tokenizes and normalizes text
- Builds an in-memory inverted index
- Ranks results with BM25
- Returns top-k results with snippets
- Provides CLI and benchmark timing output
- Includes CTest unit tests and GitHub Actions CI

## How It Works

```text
Document Loader -> Tokenizer -> Inverted Index -> BM25 Ranking -> Top-k Results -> Snippets
```

The document loader walks a directory tree and reads Markdown or text files. The tokenizer normalizes content into searchable terms.

The inverted index maps terms to documents and term frequencies. BM25 scores matching documents, the search engine keeps the top-k results, and snippet generation returns short context around matched terms.

## Benchmark Mode

`--benchmark` prints:

- loading time;
- indexing time;
- query time;
- number of results.

Query time includes ranking and snippet generation.

## Benchmark Harness

The standalone Release benchmark uses deterministic, in-memory synthetic corpora so search
measurements are not mixed with filesystem timing:

```bash
cmake --preset benchmarks
cmake --build --preset benchmarks --parallel 2
./build/benchmarks/search_benchmarks small --warmup 5 --iterations 30
```

Available profiles are `small` (100 documents, 1 MiB), `medium` (1,000 documents, 10 MiB),
and `large` (10,000 documents, 100 MiB). The large profile is intentionally opt-in. The harness
warms up indexing and queries before reporting minimum, median, p95, and maximum latency. Result
checksums verify that every measured query returns equivalent output. Query scenarios cover rare
(1%), moderate-frequency (10%), common (100%), multi-term, and no-match searches at top-k values of
1, 10, and 100.

See the [pre-optimization baseline](docs/benchmarks/pre_optimization_baseline.md) for the complete
small and medium results, environment metadata, and methodology.

The [top-k optimization results](docs/benchmarks/top_k_optimization_results.md) compare that
baseline with partial result selection and deferred snippet generation.

## Sample Corpus

`data/docs` contains 20 Markdown documents across algorithms, systems, databases, networking, security, and machine learning.

The corpus uses overlapping technical vocabulary, such as cache, index, query, replication, latency, memory, ranking, and retrieval, so BM25 ranking can be demonstrated with realistic queries.

Example queries:

```bash
./build/search_engine --docs ./data/docs --query "cache consistency" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "database index query" --top 5 --benchmark
./build/search_engine --docs ./data/docs --query "vector search embeddings" --top 5 --benchmark
```

## Testing

```bash
ctest --test-dir build --output-on-failure
```

Tests cover the tokenizer, inverted index, search ranking, top-k results, snippets, and document loading.

## Limitations

- No phrase search yet
- No persistent index yet
- No boolean query parser yet
- Simple snippet generation
- No Unicode-aware tokenizer yet

## Future Work

- Phrase search with a positional index
- Persistent index save/load
- Query parser
- Improved snippets
- Larger benchmarks
