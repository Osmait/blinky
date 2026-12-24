# Threads and snapshots

One thread at a time uses a document, with its editors and its views. It does not have to be always the same one, and the
library has no locks: if two of them may meet, the app has the lock.

A **snapshot** is the text as it was in one moment. Taking it costs the same for any size, because nothing is copied. Any
thread can read it, without waiting for anybody, while another one writes in the document. So saving, searching in many
files or asking a parser do not stop who is typing.

```c
#include "app.h"

#include <pthread.h>

// In another thread. It only touches the snapshot.
static void *lines_count(void *given) {
    blk_snapshot *snapshot = given;
    const blk_text *text = blk_snapshot_text(snapshot);
    uint64_t lines = 0;
    for (uint64_t at = 0;;) {
        const uint8_t *letters = NULL;
        uint64_t bytes = 0;
        check(blk_text_chunk(text, at, &letters, &bytes), "read");
        if (bytes == 0) break; // The end.
        for (uint64_t one = 0; one < bytes; one += 1) lines += letters[one] == '\n' ? 1 : 0;
        at += bytes;
    }
    (void)printf("the snapshot has %llu lines\n", (unsigned long long)lines);
    blk_snapshot_release(snapshot); // From any thread too.
    return NULL;
}
```

`blk_text_chunk` gives the letters where they are, without copying, and they are good as long as the snapshot.

```c
int main(void) {
    blk_document *document = document_open("one\ntwo\n");
    blk_snapshot *snapshot = NULL;
    check(blk_snapshot_take(document, &snapshot), "take a snapshot");
    pthread_t thread;
    if (pthread_create(&thread, NULL, lines_count, snapshot) != 0) return 1;

    // Meanwhile, this one goes on writing.
    const blk_edit edit = {
        .start = 0, .end = 0, .text = (const uint8_t *)"zero\n", .text_bytes = 5};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    check(blk_document_edit(document, &command, NULL), "edit");

    (void)pthread_join(thread, NULL);
    text_print(blk_document_text(document));
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
the snapshot has 2 lines
zero
one
two
```

## What to know

- **Release them.** What a snapshot holds cannot be used for new text. An edit that finds no room because of the oldest one
  answers `BLK_SNAPSHOT_HOLDS_MEMORY`: wait for that thread, or reserve `missing_bytes`.
- There are 16 at once for each document. `blk_document_destroy` answers `BLK_BUSY` while there is one.
- A search (`blk_search_open`) works over the text of a snapshot, so it can look at many documents in another thread.
- `blk_languages` never changes, so every document and every thread can use the same one.
- The allocator is only called by the thread that writes in the document. Two documents in two threads need one that both
  can call.
- What comes from another thread is about an old text. `version` of `blk_document_info` says whether it is still the same
  one, and `blk_document_changes` how to move a place from one to the other.
