# HTTP Protocol

HTTP is a request response protocol used by browsers, APIs, proxies, and many internal services. A client sends a request containing a method, target, headers, and optionally a body. The server returns a response with a status code, headers, and a body. This simple shape supports documents, search endpoints, authentication flows, cache validation, and file downloads.

Methods describe intent. GET retrieves a representation and should be safe to repeat. POST submits data or triggers processing. PUT replaces a resource, while PATCH modifies part of one. DELETE asks the server to remove a resource. Good APIs use methods consistently because proxies, clients, and monitoring tools make assumptions based on them.

Headers carry metadata such as content type, authorization credentials, accepted encodings, cache directives, and tracing identifiers. Caching is built into the protocol through validators and freshness rules. A server can return an entity tag, and a later request can ask whether the cached copy is still valid. This reduces latency and bandwidth when documents have not changed.

HTTP status codes make failures machine-readable. A 404 response means the resource was not found, 401 means authentication is required, 403 means access is denied, and 500 indicates a server error. Search services often expose query endpoints over HTTP, so meaningful status codes and response bodies make debugging easier.

Modern HTTP versions improve performance through connection reuse, multiplexing, and better handling of head-of-line blocking. The application model remains request response, but transport details affect throughput under many concurrent queries.
