# Load Balancing

Load balancing spreads requests across multiple servers so a service can improve availability, latency, and throughput. A load balancer may sit at the network layer, route HTTP requests, or operate inside a client library that chooses among replicas.

Round-robin routing is simple, but it assumes every backend has similar capacity and similar work. Least-connections routing reacts to long-lived requests. Latency-aware routing sends traffic toward faster replicas, although it must avoid overloading the current winner. Consistent hashing is useful when requests should land near cached data, such as document snippets or query results.

Health checks are part of the design. A server that accepts TCP connections but cannot reach storage should not receive normal traffic. Good checks reflect real dependencies without becoming so expensive that they create load themselves.

Load balancing interacts with consistency. Sending a read query to a nearby replica can reduce latency, but that replica may lag behind the primary. For systems with strict freshness requirements, routing policy must understand replication state as well as availability.
