# Authentication

Authentication verifies who is making a request. A system may authenticate a human user with a password and second factor, or authenticate a service with a certificate, signed token, or shared secret. The result is an identity that later authorization and access control decisions can use.

Passwords require careful handling. A server should store password hashes produced by a slow, salted password hashing function rather than store raw passwords or fast hashes. Multi-factor authentication reduces risk when a password is reused or stolen. Session cookies and bearer tokens must be protected with encryption in transit because possession is often enough to make a request.

Authentication is different from authorization. A user can prove identity and still lack permission to read a document, update an index, or query an administrative endpoint. Search systems need this separation because retrieval may find a relevant result that the current user is not allowed to see.

Audit logs should record authentication events, failures, token refreshes, and unusual patterns. The logs must avoid exposing secrets while still giving operators enough detail to investigate abuse.
