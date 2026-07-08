# Shortest Paths

Shortest path algorithms find a minimum-cost route through a graph. The cost may mean physical distance, network latency, queueing delay, risk, or any other weight assigned to an edge. In a search engine benchmark, shortest path language is also useful because it shares terms such as graph, query, priority queue, and ranking with other technical documents while still describing a distinct problem.

For an unweighted graph, breadth-first search gives the shortest path because every edge has equal cost. The algorithm stores a frontier of nodes to visit next and records the parent of each newly discovered node. That parent map can later reconstruct the actual path rather than only reporting the distance. This is the version used in simple routing exercises and dependency graphs where every step has the same penalty.

Dijkstra's algorithm handles non-negative weights. It keeps the best known distance to each node, repeatedly selects the unsettled node with the smallest tentative distance, and relaxes outgoing edges. A binary heap is often sufficient, although specialized priority queues can improve throughput on very large graphs. Correct implementations must ignore stale heap entries or support decrease-key operations carefully.

Negative weights require more caution because a locally cheap edge can hide a better route discovered later. Bellman-Ford relaxes all edges repeatedly and can detect negative cycles, but its runtime is much higher. In production systems, the choice of algorithm is usually tied to data guarantees: road networks, packet routing, and distributed service placement all have different latency models and failure cases.

Shortest path code should make unreachable nodes visible in its output, avoid integer overflow when adding weights, and separate input parsing from graph traversal. Those details matter in tests because a tiny representation mistake can make a plausible path look correct while silently losing the true optimum.
