# Graph Algorithms

Graph algorithms describe how to explore and reason about data made of vertices and edges. A graph might represent roads between cities, calls between services, dependencies between packages, or references between documents in a search collection. The same vocabulary appears in distributed systems, databases, and networking because many engineering problems are really questions about reachability, connectivity, and path cost.

Breadth-first search visits a graph in layers and is the standard tool for finding an unweighted shortest path. Depth-first search follows a branch until it cannot continue, which makes it useful for cycle detection, topological ordering, and connected component discovery. Both algorithms are simple, but their performance depends on representing adjacency lists compactly and avoiding repeated work.

Weighted graph problems usually need more structure. Dijkstra's algorithm uses a priority queue to expand the currently cheapest path, while algorithms such as Bellman-Ford tolerate negative edges at a higher cost. Minimum spanning tree algorithms choose edges that connect all nodes with low total weight, which is useful when designing networks or storage layouts with redundant links.

Graphs also show up inside search systems. A crawler has to avoid revisiting the same document, a ranking pipeline may interpret links as evidence, and a query planner can model joins as a graph of tables. Good graph code keeps node identifiers separate from array offsets, handles unreachable nodes explicitly, and makes traversal order deterministic when tests need stable output.
