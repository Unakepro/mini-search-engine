# Encryption

Encryption transforms data into ciphertext so only holders of the correct key can recover the plaintext. It protects documents, credentials, cache entries, backups, and network traffic. Encryption is not a complete security plan, but it is a core layer of defense.

Symmetric encryption uses the same key for encryption and decryption. It is fast and suitable for large amounts of data. Public key cryptography uses a key pair, allowing one party to encrypt or verify data without sharing a private key. Many protocols combine them: public key operations establish trust, then symmetric keys carry the bulk traffic.

Transport encryption protects data moving between clients, load balancers, services, and storage systems. Encryption at rest protects files, database pages, and backup media. In both cases, key management is difficult. Keys need rotation, access control, monitoring, and recovery plans.

Encryption does not replace authentication or authorization. A server still needs to know who is asking and whether that identity can access the requested data. Used together, authentication, encryption, and access control reduce the chance that a search query exposes private documents.
