# Dynamic Programming

Dynamic programming solves problems that contain overlapping subproblems and an optimal substructure. Instead of running the same recursive search again and again, the algorithm stores intermediate answers in a table or cache. That reuse can turn an exponential brute-force procedure into a polynomial-time computation.

Memoization is the top-down style. A recursive function checks whether the answer for a state is already present and returns it immediately if it is. Tabulation is bottom-up: the program fills a table in an order that guarantees every dependency has already been computed. Both approaches need a clear state definition, careful base cases, and transitions that match the problem statement.

Classic examples include edit distance, longest common subsequence, knapsack, matrix chain multiplication, and sequence alignment. Edit distance is especially relevant to search systems because fuzzy matching, spelling correction, and query suggestions often compare strings by counting insertions, deletions, and substitutions. The algorithm is not a ranking model by itself, but it can feed retrieval features.

Performance depends heavily on memory layout. A two-dimensional DP table may be easy to understand, while a rolling array can reduce storage when only the previous row is needed. In low-latency systems, that difference can improve cache behavior and avoid allocating memory proportional to the full input size.
