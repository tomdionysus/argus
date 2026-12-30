# Argus principles and laws

Argus's principles, and the stack's laws and disciplines as they apply to a
single process that answers questions about code. Cited by number.

## Principles

1. **An answer an engineer cannot comfortably read has failed.** Output is plain
   text in a fixed, compact layout: path, line, the enclosing symbol, the line.
2. **An answer is smaller than the grep and Read calls it replaces.** Every tool
   takes a token budget (default 800), stops at it, and ends with one line naming
   how many results it left out and how to narrow the query.
3. **No daemon.** Each session runs its own process. If it starts, every tool
   works; nothing waits on another process being alive.
4. **Never stale.** An answer given after an edit sees the edit: the process
   catches the index up with the changes it has been told of, or has found by
   stat, before it answers.
5. **Argus reads.** It writes nothing into a repository it indexes. Its index
   is a cache under `~/.cache/argus/`, and deleting it loses nothing but time.
6. **Say how sure.** A reference is marked resolved or matched by name only; a
   result is never presented as more certain than it is.

## Laws

From the stack's scheduling laws, the two that bind Argus:

- **Law 2, do not make the foreground wait.** A query is the foreground. Indexing
  work is bounded so that a query waits for at most the catch-up of what changed,
  never for a full rebuild it does not need.
- **Law 4, do not shoot thyself in the foot.** Nothing Argus does may leave it
  unable to start or to answer on its own. The index is written by atomic rename
  under an advisory lock, so a crash leaves the previous manifest whole; a
  segment that fails its check is dropped and rebuilt, not trusted.

## Disciplines

1. **Re-derive, don't assert.** A file's size, mtime and content hash are checked
   against the index before a span is shown; the index never wins over the file.
2. **One work-item policy.** Every wait has a deadline: the lock, a `git` run, the
   catch-up before an answer. A wait that expires says so in the answer. The
   MCP server's wait for its client's next request is not a work item: it is
   the session, which ends when the client closes the stream.
3. **Recover by resolving.** A missing or corrupt segment, a manifest from an
   older format or from walks of another structure version, a lock file left
   by a dead process: each is resolved, logged once, and counted in
   `argus status`.
4. **Compact history out of the hot path.** Small segments are merged and
   superseded ones removed, so a query's cost follows the size of the tree, not
   the number of edits made to it.
5. **A bound smaller than one unit of its own work is not a bound.** The token
   budget has a floor of 50 tokens so an answer always holds at least one result
   line, and its ceiling is 20000.
