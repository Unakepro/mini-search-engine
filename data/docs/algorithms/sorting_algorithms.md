# Sorting Algorithms

Sorting algorithms arrange records into a predictable order, which makes later search, merge, and comparison operations easier. A database sorts rows during query execution, a search engine sorts posting lists by document identifier, and a benchmark harness often sorts results by score before printing snippets. Even when sorting is not the main feature, it quietly affects latency and throughput.

Quicksort is popular because it performs well in memory and has good cache locality when partitions are balanced. Its worst case is poor, so production implementations usually combine it with safeguards such as randomized pivots or an introspective fallback to heap sort. Merge sort offers stable ordering and predictable O(n log n) behavior, but it often needs extra storage for temporary buffers.

Insertion sort looks primitive, yet it is excellent for tiny or nearly sorted ranges. Many real libraries switch to insertion sort for small partitions because simple loops can beat more complex algorithms once branch prediction and memory traffic are considered. Counting sort and radix sort can be faster still when keys are integers with a bounded range.

The most important design question is not only asymptotic complexity. Stability, memory usage, predictable performance, and data layout all matter. A ranking system that sorts equal scores inconsistently may make tests flaky, while a sort that allocates large buffers can distort memory benchmarks.
