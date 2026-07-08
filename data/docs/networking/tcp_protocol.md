# TCP Protocol

Transmission Control Protocol provides reliable byte streams over an unreliable network. Applications write bytes to a socket, and TCP handles segmentation, ordering, retransmission, and flow control. Web servers, databases, distributed caches, and search services depend on TCP because most application protocols prefer reliable delivery to raw packet handling.

A TCP connection begins with a handshake that lets both endpoints agree on sequence numbers and connection state. Sequence numbers allow the receiver to put segments back in order and detect missing data. Acknowledgments tell the sender which bytes have arrived. If data appears to be lost, the sender retransmits it. This reliability is convenient, but it means latency can increase when packets are dropped.

Flow control protects the receiver. The advertised window tells the sender how much data the receiver can currently buffer. Congestion control protects the network. Algorithms such as slow start and congestion avoidance increase the sending rate carefully, then reduce it when loss or delay suggests congestion. This behavior affects throughput for large transfers such as index replication, backup streams, or document downloads.

TCP is a stream protocol, not a message protocol. If an application sends two records, the receiver might read them together or split across several reads. Higher-level protocols therefore need framing, length prefixes, delimiters, or parsing rules. HTTP handles this above TCP, while database clients and cache clients often define their own binary frames.

Performance tuning involves connection reuse, buffer sizing, timeouts, and awareness of head-of-line blocking. A single slow connection can delay dependent queries even when the server has spare CPU. Good networking code measures retransmissions, round-trip time, and connection errors alongside application latency.
