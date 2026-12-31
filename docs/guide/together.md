# Several people in one document

`blinky_together` is a library of its own, with its header `blinky_together.h`. Each person has a copy of the document,
edits it as always, and never waits for the others. What each one does goes to the others in messages, and all the
copies end with the same text, whatever comes late, repeated or in another order.

It has no network. It gives bytes and takes bytes, so the app chooses: a server that only passes them on, or two
computers alone. Nobody has to put the messages in order, and nobody has to be always there.

## Starting

One person starts the session with the text of the file. The others open an empty document, and get the text as the
first messages. `session` is the number of this document for all of them. `person` is a new number at random **each time
that somebody opens it**: two copies with the same number break the text of all.

So who opens a text on three days and writes in it is three people, and each one of them stays for ever. A session
that is kept grows in people, in edits and in letters, and sooner or later it gets to any limit that it was opened
with: an app has to make room, as `desk_reserve` does. There is one end. A session has 65,000 people at most, and
after them somebody has to start a new one from the text.

```c
#define BLK_UNSTABLE
#include "app.h"

#include <blinky_together.h>

typedef struct desk {
    blk_document *document;
    blk_together *together;
} desk;

static desk desk_open(const char *text, uint64_t person, uint32_t flags) {
    desk self = {.document = document_open(text)};
    const blk_together_options options = {.size = sizeof(options),
        .flags = flags,
        .allocator = app_allocator,
        .document = self.document,
        .session = 1234,
        .person = person};
    check(blk_together_create(&options, &self.together), "share the document");
    return self;
}

// Twice as much of what is full, so that it does not ask again soon. It ends the program if no room
// would help.
static void desk_reserve(const desk *self, uint32_t full, uint64_t missing_bytes) {
    if (full == BLK_TOGETHER_FULL_DOCUMENT) {
        const uint64_t bytes = blk_text_end(blk_document_text(self->document)).byte;
        check(blk_document_reserve(self->document, bytes + missing_bytes), "reserve");
        return;
    }
    blk_together_info info = {.size = sizeof(info)};
    check(blk_together_info_get(self->together, &info), "look at the limits");
    blk_together_limits limits = {.size = sizeof(limits)}; // A zero leaves that one as it is.
    if (full == BLK_TOGETHER_FULL_RUNS) {
        limits.runs_max = 2 * info.runs_max;
    } else if (full == BLK_TOGETHER_FULL_EDITS) {
        limits.edits_max = 2 * info.edits_max;
    } else if (full == BLK_TOGETHER_FULL_KEPT) {
        limits.kept_bytes_max = 2 * info.kept_bytes_max;
    } else if (full == BLK_TOGETHER_FULL_PEOPLE && info.people_max < 65000) {
        limits.people_max = info.people_max < 32500 ? 2 * info.people_max : 65000;
    } else if (full == BLK_TOGETHER_FULL_WRITES) {
        limits.writes_max = 2 * info.writes_max;
    } else {
        check(BLK_LIMIT_REACHED, "share");
    }
    check(blk_together_reserve(self->together, &limits), "reserve");
}

// Room for what was refused. It is the document that has none if it says how much is missing.
static void desk_more(const desk *self, const blk_answer *answer) {
    blk_together_info info = {.size = sizeof(info)};
    check(blk_together_info_get(self->together, &info), "look at the limits");
    const uint32_t full = answer->missing_bytes > 0 ? BLK_TOGETHER_FULL_DOCUMENT : info.full;
    desk_reserve(self, full, answer->missing_bytes);
}

static void desk_do(const desk *self, const blk_command *command) {
    blk_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_document_edit(self->document, command, &answer);
    while (result == BLK_LIMIT_REACHED) {
        desk_more(self, &answer);
        result = blk_document_edit(self->document, command, &answer);
    }
    check(result, "edit");
}

// It may need more room than the command that it takes back.
static void desk_undo(const desk *self) {
    blk_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_document_undo(self->document, &answer);
    while (result == BLK_LIMIT_REACHED) {
        desk_more(self, &answer);
        result = blk_document_undo(self->document, &answer);
    }
    check(result, "undo");
}

static void desk_edit(const desk *self, uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {.start = start,
        .end = end,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    desk_do(self, &command);
}
```

## After each key, and after each message

What this person did waits in the module until the app asks for it. An app does it after each key, or a few times each
second to send less. What comes from the others is copied when it is received, and `blk_together_step` writes it in the
document. It does a little each time, so an app that was away for hours still draws: it goes on in the next frame while
`is_more` is 1.

```c
static void desk_step(const desk *self) {
    blk_together_answer answer = {.is_more = 1};
    while (answer.is_more != 0) {
        answer = (blk_together_answer){.size = sizeof(answer)};
        const blk_result result = blk_together_step(self->together, 0, &answer);
        if (result == BLK_OK) continue;
        if (answer.full == BLK_TOGETHER_FULL_NONE) check(result, "join");
        desk_reserve(self, answer.full, answer.missing_bytes);
        answer.is_more = 1;
    }
}

// What waits has a limit, and only a step makes room in it.
static void desk_receive(const desk *self, const uint8_t *message, uint64_t size) {
    blk_result result = blk_together_receive(self->together, message, size, 0);
    if (result == BLK_LIMIT_REACHED) {
        desk_step(self);
        result = blk_together_receive(self->together, message, size, 0);
    }
    // A later version may say more than this one knows. The text does not need it.
    if (result != BLK_NOTHING_TO_DO && result != BLK_UNSUPPORTED) check(result, "receive");
}

// Here the network is a call. In an app, these bytes go to a socket, and come from another one.
static void desk_send(const desk *from, const desk *to) {
    uint8_t message[4096];
    uint64_t size = 0;
    while (blk_together_send(from->together, message, sizeof(message), &size) == BLK_OK) {
        desk_receive(to, message, size);
    }
    desk_step(to);
}
```

`BLK_LIMIT_REACHED` never loses anything. From an edit, `blk_together_info_get` says in `full` what has no room, and
`blk_together_reserve` gives more: the same as with the document. From `blk_together_step`, `full` is in the answer.
The usual limits are 256 people, 65,536 edits and as many runs of letters, 1 MiB of letters that were deleted, and 16,384
places in one command. A replace of all may have more places, and its undo too. A command of an editor is refused in the
same way, and an app that has one does there what `desk_do` and `desk_undo` do here. It may be `BLK_SNAPSHOT_HOLDS_MEMORY`
too, as any edit of a document with snapshots. From `blk_together_receive`, the message was not taken: what makes room is
`blk_together_step`, so the app calls it and gives the same message again, as `desk_receive` does. Waiting alone does not
help. If it is refused again, the ones that are there wait for others that did not come: the app asks for those, or drops
all with `blk_together_forget_waiting`.

No room helps with two of them. `BLK_TOGETHER_FULL_PEOPLE` with 65,000 people, and `BLK_TOGETHER_FULL_COUNT`, when somebody
did 4,294,967,295 things: somebody has to start a new session from the text.

`BLK_INVALID` is a message that nobody of this session could write. The `tag` that the app gave to it says who it came
from. The module does not know who sends a message, and a person who may write may delete all the text: who comes in is
for the app.

## What did not arrive, and who comes later

`blk_together_seen` writes how much of each person is here. Who gets it answers with `blk_together_missing`, which has
only what is not there. It is the same for somebody new, for somebody who was away, and for a message that was lost. An
app does it when a connection opens, and when messages wait for a while: `waiting` of the answer says so.

It is some 10 bytes for each person who ever wrote, so no room is enough for ever. Without any, `blk_together_seen`
says how much is enough, which is some bytes more than what it writes.

```c
static void desk_ask(const desk *self, const desk *other) {
    uint64_t seen_bytes = 0;
    (void)blk_together_seen(self->together, NULL, 0, &seen_bytes);
    uint8_t *seen = malloc((size_t)seen_bytes);
    if (seen == NULL) check(BLK_OUT_OF_MEMORY, "say what is here");
    check(blk_together_seen(self->together, seen, seen_bytes, &seen_bytes), "say what is here");
    const blk_piece piece = {.text = seen, .text_bytes = seen_bytes};
    uint8_t message[4096];
    uint64_t size = 0;
    uint64_t from = 0;
    while (blk_together_missing(
               other->together, piece, &from, message, sizeof(message), &size) == BLK_OK) {
        desk_receive(self, message, size);
    }
    free(seen);
    desk_step(self);
}
```

A text of more than 1 MiB does not fit in the messages that wait, nor in the document of who comes, which was opened
empty. `desk_receive` and `desk_step` make room for both, so there is nothing else to do:

```c
static void long_text_open(void) {
    static char text[5000001];
    for (uint32_t at = 0; at < 5000000; at += 1) text[at] = at % 50 == 49 ? '\n' : 'a';
    const desk first = desk_open(text, 71, BLK_TOGETHER_STARTS);
    const desk second = desk_open("", 42, 0);
    desk_ask(&second, &first);
    const uint64_t bytes = blk_text_end(blk_document_text(second.document)).byte;
    (void)printf("%llu bytes came\n", (unsigned long long)bytes);
    check(blk_together_destroy(first.together), "stop sharing");
    check(blk_together_destroy(second.together), "stop sharing");
    check(blk_document_destroy(first.document), "close");
    check(blk_document_destroy(second.document), "close");
}
```

The same code goes on however many people came before. Here somebody new opens the text each time and writes one
letter, and who was there gets it and leaves:

```c
static void many_people_open(void) {
    desk now = desk_open("", 1000, BLK_TOGETHER_STARTS);
    for (uint64_t person = 1001; person <= 1400; person += 1) {
        const desk next = desk_open("", person, 0);
        desk_ask(&next, &now);
        desk_edit(&next, 0, 0, "a");
        desk_ask(&now, &next);
        check(blk_together_destroy(now.together), "stop sharing");
        check(blk_document_destroy(now.document), "close");
        now = next;
    }
    const uint64_t bytes = blk_text_end(blk_document_text(now.document)).byte;
    (void)printf("%llu people wrote a letter\n", (unsigned long long)bytes);
    check(blk_together_destroy(now.together), "stop sharing");
    check(blk_document_destroy(now.document), "close");
}
```

One command may write in more places than the usual limit, as when all of something is replaced. Its undo comes to the
others too:

```c
#define PLACES 20000

static uint32_t desk_count(const desk *self, char letter) {
    static uint8_t text[2 * PLACES];
    uint64_t size = 0;
    check(blk_text_read(blk_document_text(self->document), 0, text, sizeof(text), &size), "read");
    uint32_t count = 0;
    for (uint64_t at = 0; at < size; at += 1) count += text[at] == (uint8_t)letter ? 1 : 0;
    return count;
}

static void many_places_change(void) {
    static char text[2 * PLACES + 1];
    static blk_edit edits[PLACES];
    for (uint32_t at = 0; at < PLACES; at += 1) {
        text[2 * at] = 'a';
        text[2 * at + 1] = '\n';
        edits[at] = (blk_edit){.start = 2 * (uint64_t)at,
            .end = 2 * (uint64_t)at + 1,
            .text = (const uint8_t *)"b",
            .text_bytes = 1};
    }
    const desk first = desk_open(text, 71, BLK_TOGETHER_STARTS);
    const desk second = desk_open("", 42, 0);
    desk_ask(&second, &first);
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = PLACES};
    desk_do(&first, &command);
    desk_send(&first, &second);
    (void)printf("%u letters changed\n", desk_count(&second, 'b'));
    desk_undo(&first);
    desk_send(&first, &second);
    (void)printf("%u letters are back\n", desk_count(&second, 'a'));
    check(blk_together_destroy(first.together), "stop sharing");
    check(blk_together_destroy(second.together), "stop sharing");
    check(blk_document_destroy(first.document), "close");
    check(blk_document_destroy(second.document), "close");
}
```

With an empty piece, `blk_together_missing` writes all of it. That is how a session is saved in a file, and how it is
opened again: the file is given to `blk_together_receive`. Saving only the text ends the session, as nobody could join
it any more.

## Saving the file

How the lines of a file end, and whether it starts with a byte order mark, are not letters, but they are of the session too.
Everybody has the ones of who started it, and who saves the text writes the same bytes. The app takes both from
`blk_together_info_get`: the document of who came later was opened empty, so its own `has_mark` says nothing.

```c
static uint64_t desk_save(const desk *self, uint8_t *file, uint64_t file_max) {
    blk_together_info info = {.size = sizeof(info)};
    check(blk_together_info_get(self->together, &info), "look at how it is saved");
    blk_save save = {.size = sizeof(save),
        .newline = info.newline,
        .flags = info.has_mark != 0 ? BLK_SAVE_MARK : 0};
    uint64_t size = 0;
    uint64_t written = 0;
    do { // An app writes each part in its file, and needs no room for all of it.
        check(blk_text_save(blk_document_text(self->document), &save, &file[size], file_max - size,
                  &written),
            "save");
        size += written;
    } while (written > 0);
    return size;
}

static void windows_file_open(void) {
    static const char text[] = "\xEF\xBB\xBFone\r\ntwo\r\n";
    const desk first = desk_open(text, 71, BLK_TOGETHER_STARTS);
    const desk second = desk_open("", 42, 0);
    desk_ask(&second, &first);
    uint8_t file[64];
    uint64_t size = desk_save(&second, file, sizeof(file));
    const int is_same = size == strlen(text) && memcmp(file, text, strlen(text)) == 0;
    (void)printf("The second one saves %s\n", is_same ? "the same file" : "another file");

    // One of them changes it for both.
    check(blk_document_newline_set(second.document, BLK_NEWLINE_LF, 0, NULL), "change the lines");
    check(blk_together_mark_set(second.together, 0), "take the mark away");
    desk_send(&second, &first);
    size = desk_save(&first, file, sizeof(file));
    (void)printf("Now the first one saves %u bytes\n", (uint32_t)size);
    check(blk_together_destroy(first.together), "stop sharing");
    check(blk_together_destroy(second.together), "stop sharing");
    check(blk_document_destroy(first.document), "close");
    check(blk_document_destroy(second.document), "close");
}
```

The last person who changes one of them decides, for each one apart. If two do it at once, all of them end with the same.
`blk_document_newline_set` is the one of always, with its step of undo. The mark has a call of its own, as a document cannot
change it, and no undo: the app may offer both in the same menu.

A copy with a version of Blinky from before this was so answers `BLK_UNSUPPORTED` to the message that has them, and takes
all the others. A session that was saved in a file before opens as always, and ends its lines with `\n` until somebody
changes it.

## Cursors

The cursors of the others are letters and not places, so they go with the text and nobody has to move them. The app
sends its own when they move, and paints the ones that there are, each one with the person and a name.

```c
static void desk_shows_cursors(const desk *self) {
    blk_together_present present = {.size = sizeof(present)};
    for (uint32_t index = 0;
        blk_together_present_get(self->together, index, &present) == BLK_OK; index += 1) {
        blk_selection selections[8];
        const uint32_t count = blk_together_selections(self->together, index, selections, 8);
        for (uint32_t at = 0; at < count && at < 8; at += 1) {
            printf("%.*s is at %u\n", (int)present.name_bytes, (const char *)present.name,
                (uint32_t)selections[at].cursor);
        }
    }
}

int main(void) {
    const desk first = desk_open("A list:\n", 71, BLK_TOGETHER_STARTS);
    const desk second = desk_open("", 42, 0);
    desk_ask(&second, &first);

    // Both write at once, without knowing of the other one.
    desk_edit(&first, 8, 8, "- bread\n");
    desk_edit(&second, 8, 8, "- milk\n");
    desk_edit(&second, 0, 1, "The");
    desk_send(&first, &second);
    desk_send(&second, &first);
    text_print(blk_document_text(first.document));

    // Undo takes back what the first one did, and nothing of the second one.
    desk_undo(&first);
    desk_send(&first, &second);
    text_print(blk_document_text(second.document));

    const blk_selection selection = {.anchor = 10, .cursor = 10};
    const blk_together_cursors cursors = {.size = sizeof(cursors),
        .count = 1,
        .selections = &selection,
        .name = (const uint8_t *)"Second",
        .name_bytes = 6};
    uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t size = 0;
    check(blk_together_cursors_write(second.together, &cursors, message, sizeof(message), &size),
        "write the cursors");
    check(blk_together_receive(first.together, message, size, 0), "receive the cursors");
    desk_edit(&first, 0, 0, "1. ");
    desk_shows_cursors(&first);

    check(blk_together_destroy(first.together), "stop sharing");
    check(blk_together_destroy(second.together), "stop sharing");
    check(blk_document_destroy(first.document), "close");
    check(blk_document_destroy(second.document), "close");
    long_text_open();
    many_people_open();
    many_places_change();
    windows_file_open();
    return 0;
}
```

It prints:

```output
The list:
- bread
- milk
The list:
- milk
Second is at 13
5000000 bytes came
400 people wrote a letter
20000 letters changed
20000 letters are back
The second one saves the same file
Now the first one saves 8 bytes
```

`blk_together_gone` takes away the cursors of somebody who left. Their text stays.

What somebody writes at an end of a selection is not in it, for its owner and for all who see it. There is one place where
they may differ until the owner sends their cursors again: when another person replaces the text where a cursor is, its
owner has it before the new text, and the others may see it after it. So the app sends the cursors also after a step that
moved them, and not only after a key.

A copy with a version of Blinky from before this was so does not take the message of a selection with letters, and answers
`BLK_INVALID`. It takes the edits as always, and a session that was saved in a file opens in both.

## Undo

Undo and redo are the ones of the document and of the editor, with the same steps: a word that is typed is one step,
also if somebody writes in the middle of it. They take back only what the person of this copy did. A letter that two
people deleted comes back when both undo it. What there was to undo before sharing is forgotten, and so is what there is
when it ends.

After somebody else writes, the selections that undo would give back are of another text, so the cursor goes to what
changed.

## What it takes

With the usual limits it asks for some 9 MiB, once. A session of typing and deleting adds some 18 bytes for each key.
The letters that somebody deletes stay in the module, as a person who is away may still write next to them: they are in
`kept_bytes_max`, and a text that is written at once has to fit there too, so that it can be undone. To start again, one
person makes a new session from the text once all have the same.
