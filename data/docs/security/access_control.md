# Access Control

Access control decides whether an authenticated identity may perform an action on a resource. The resource might be a document, database row, cache key, search index, or administrative endpoint. A clear access control model prevents accidental data exposure.

Role-based access control assigns permissions through roles such as reader, editor, or operator. Attribute-based access control evaluates properties of the user, resource, and request context. For example, a policy may allow a user to search documents only inside their tenant and only from a trusted network.

Search systems need access control close to retrieval. Filtering only after ranking can leak counts, snippets, or timing signals. Filtering too early can reduce ranking quality if permissions are complex. A practical design records permission metadata in the index and verifies sensitive results before display.

Policies should be testable and auditable. Logs need to show denied requests and policy changes, but should not reveal private document contents. Access control works best when it is treated as application logic, not as a final patch after storage and query features are complete.
