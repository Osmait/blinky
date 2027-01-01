// Written by `tools/rust` from `include/blinky_together.h`. Do not edit it.
use crate::prelude::*;

#[repr(C)]
pub struct blk_together {
    _inside: [u8; 0],
    _alone: Alone,
}
/// Its limits. Zero is the usual one. All the memory comes when it is created, and more of it only
/// with `blk_together_reserve`.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_together_limits {
    /// sizeof(blk_together_limits)
    pub size: u32,
    /// Letters in a row of one person, also the ones that were deleted: 65,536, of 64 bytes.
    pub runs_max: u32,
    /// Texts, deletions and undos that do not go on from the one before: 65,536, of 32 bytes.
    pub edits_max: u32,
    /// Letters that somebody deleted, once each: 1 MiB. What this person writes at once has to fit
    /// too, as its undo keeps it.
    pub kept_bytes_max: u32,
    /// Messages that wait: 1 MiB.
    pub inbox_bytes_max: u32,
    /// How many of them: 1,024.
    pub messages_max: u32,
    /// The places that are written at once: 16,384, of 40 bytes. A command of this person, and the
    /// undo of a step, may not have more.
    pub writes_max: u32,
    /// Who ever wrote: 256. No more than 65,000. Each time that somebody opens the session and
    /// writes is one more, so one that is kept in a file gets there: see `blk_together_reserve`.
    pub people_max: u32,
    /// Whose cursors there are: 32.
    pub present_max: u32,
    /// Of each one: 64. The others are left out.
    pub selections_max: u32,
}
sized!(blk_together_limits);
/// The text that the document has starts the session. Without it, the document is empty, and the
/// text comes from the others.
pub const BLK_TOGETHER_STARTS: u32 = 1;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_together_options {
    /// sizeof(blk_together_options)
    pub size: u32,
    /// BLK_TOGETHER_...
    pub flags: u32,
    pub allocator: blk_allocator,
    /// It lives longer. Nobody else is its author.
    pub document: *mut blk_document,
    /// NULL is the usual ones.
    pub limits: *const blk_together_limits,
    /// The number of this document for everybody who edits it. Messages of another are refused.
    pub session: u64,
    /// The number of who writes here, never zero. It is a new one each time that a session is
    /// opened, at random: two copies with the same one break the text of all.
    pub person: u64,
}
sized!(blk_together_options);
extern "C" {
    /// What there was to undo is forgotten. BLK_INVALID if the document has text without
    /// BLK_TOGETHER_STARTS, and BLK_BUSY in the middle of a sequence of an editor. BLK_LIMIT_REACHED if
    /// that text has no room in the limits.
    pub fn blk_together_create(options: *const blk_together_options, together: *mut *mut blk_together) -> blk_result;
}
extern "C" {
    /// The document stays with its text, and with nothing to undo. BLK_BUSY in the middle of a sequence.
    pub fn blk_together_destroy(together: *mut blk_together) -> blk_result;
}
extern "C" {
    /// Asks for a larger block, takes everything there, and gives the old one back. A limit of zero
    /// stays as it is. BLK_INVALID if one is smaller than now, and BLK_BUSY in the middle of an undo.
    /// BLK_OUT_OF_MEMORY if the app has no such block, and then it goes on with the one that it has.
    pub fn blk_together_reserve(together: *mut blk_together, limits: *const blk_together_limits) -> blk_result;
}
/// Which limit something reached.
pub const BLK_TOGETHER_FULL_NONE: u32 = 0;
pub const BLK_TOGETHER_FULL_RUNS: u32 = 1;
pub const BLK_TOGETHER_FULL_EDITS: u32 = 2;
pub const BLK_TOGETHER_FULL_KEPT: u32 = 3;
pub const BLK_TOGETHER_FULL_PEOPLE: u32 = 4;
pub const BLK_TOGETHER_FULL_INBOX: u32 = 5;
pub const BLK_TOGETHER_FULL_MESSAGES: u32 = 6;
/// One command, or the undo of a step, with more places.
pub const BLK_TOGETHER_FULL_WRITES: u32 = 7;
/// `blk_document_reserve` makes room.
pub const BLK_TOGETHER_FULL_DOCUMENT: u32 = 8;
/// Somebody did 4,294,967,295 things, or that much was written. Only a new session helps.
pub const BLK_TOGETHER_FULL_COUNT: u32 = 9;
pub const BLK_TOGETHER_FULL_PRESENT: u32 = 10;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_together_info {
    /// sizeof(blk_together_info)
    pub size: u32,
    /// BLK_TOGETHER_FULL_...: of the last thing that was refused.
    pub full: u32,
    pub runs: u32,
    pub runs_max: u32,
    pub edits: u32,
    pub edits_max: u32,
    pub kept_bytes: u32,
    pub kept_bytes_max: u32,
    pub inbox_bytes: u32,
    pub inbox_bytes_max: u32,
    /// That wait.
    pub messages: u32,
    pub messages_max: u32,
    pub people: u32,
    pub people_max: u32,
    pub present: u32,
    pub present_max: u32,
    /// Something for `blk_together_send`.
    pub has_unsent: u32,
    /// Something that is not in the document yet, or only a part of an undo.
    pub has_unseen: u32,
    pub reserved_bytes: u64,
    /// How the text is saved, for everybody: see `blk_together_mark_set`.
    /// BLK_NEWLINE_..., as in the document.
    pub newline: u32,
    /// With a byte order mark: BLK_SAVE_MARK.
    pub has_mark: u32,
    /// Places that are written at once.
    pub writes_max: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_together_info);
extern "C" {
    pub fn blk_together_info_get(together: *const blk_together, info: *mut blk_together_info) -> blk_result;
}
extern "C" {
    /// How the lines end and whether the file has a byte order mark are of the session too, so everybody
    /// saves the same bytes. The last person who changes one of them decides, and both start as the ones
    /// of the document with BLK_TOGETHER_STARTS. The document of who joins gets how its lines end from
    /// the others, and before that they end with `\n`.
    ///
    /// To change how the lines end, the app calls `blk_document_newline_set` as always, and the next
    /// call of this module sees it. A document has no way to change its mark, so it is this one: whoever
    /// saves reads `has_mark` of the info, and not the one of the document. BLK_NOTHING_TO_DO if it is
    /// so already, and BLK_LIMIT_REACHED if it was changed 4,294,967,295 times.
    pub fn blk_together_mark_set(together: *mut blk_together, has_mark: u32) -> blk_result;
}
/// The least room that a message may be given.
pub const BLK_TOGETHER_MESSAGE_BYTES_MIN: u32 = 1024;
/// Or of another session.
pub const BLK_TOGETHER_MESSAGE_WRONG: u32 = 0;
pub const BLK_TOGETHER_MESSAGE_EDITS: u32 = 1;
pub const BLK_TOGETHER_MESSAGE_SEEN: u32 = 2;
pub const BLK_TOGETHER_MESSAGE_CURSORS: u32 = 3;
/// How the text is saved. A version from before it was here answers BLK_UNSUPPORTED to it, and
/// takes all the others.
pub const BLK_TOGETHER_MESSAGE_SAVING: u32 = 4;
extern "C" {
    /// What a message is, BLK_TOGETHER_MESSAGE_... It looks at all of its form.
    pub fn blk_together_message_kind(together: *const blk_together, message: *const u8, message_bytes: u64) -> u32;
}
extern "C" {
    /// What this person did and was not sent yet, as much as fits. BLK_NOTHING_TO_DO if there is
    /// nothing. The app calls it until then. Nobody asks it again for what it gave: if a message may be
    /// lost, `blk_together_seen` finds it.
    pub fn blk_together_send(together: *mut blk_together, message: *mut u8, message_max: u64, message_bytes: *mut u64) -> blk_result;
}
extern "C" {
    /// Takes a message of edits, of cursors or of how the text is saved, which is copied. What changes
    /// the document waits for `blk_together_step`.
    /// BLK_NOTHING_TO_DO if all of it is here already. BLK_LIMIT_REACHED if there is no room:
    /// `blk_together_step` makes it, and the app gives the same message again after that.
    /// BLK_UNSUPPORTED if a later version wrote it: the app goes on without it. BLK_INVALID if it is
    /// wrong, or if it says that this person did what they did not.
    pub fn blk_together_receive(together: *mut blk_together, message: *const u8, message_bytes: u64, tag: u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_together_answer {
    /// sizeof(blk_together_answer)
    pub size: u32,
    /// There is more to do now.
    pub is_more: u32,
    /// How many messages need others that did not come.
    pub waiting: u32,
    /// BLK_TOGETHER_FULL_...: with BLK_LIMIT_REACHED, and with BLK_SNAPSHOT_HOLDS_MEMORY and
    /// BLK_OUT_OF_MEMORY, that are always of the document.
    pub full: u32,
    /// With BLK_INVALID: the one of the message that was wrong.
    pub tag: u32,
    /// The text changed, or how its lines end.
    pub changed: u32,
    /// For the document to grow. With a snapshot, so as not to wait for it.
    pub missing_bytes: u64,
}
sized!(blk_together_answer);
extern "C" {
    /// Joins what came, and writes it in the document. `work` is how much it does at most: an edit is
    /// two, and 100 of them take less than a millisecond. Zero is 100. BLK_LIMIT_REACHED if there is no
    /// room: nothing is lost, and after a reserve it goes on. BLK_SNAPSHOT_HOLDS_MEMORY if the document
    /// would have room without its snapshots: it goes on after they are released, or after a reserve of
    /// `missing_bytes` in the document. BLK_INVALID if a message made no sense: it is dropped, and the
    /// others go on. BLK_BUSY while an editor is in the middle of a sequence.
    pub fn blk_together_step(together: *mut blk_together, work: u32, answer: *mut blk_together_answer) -> blk_result;
}
extern "C" {
    /// Drops the messages that wait for others. The app asks for what is missing with
    /// `blk_together_seen`.
    pub fn blk_together_forget_waiting(together: *mut blk_together);
}
extern "C" {
    /// How much of what each one did is here. It goes to another copy, which answers with
    /// `blk_together_missing`. BLK_LIMIT_REACHED if it may not fit, and `message_bytes` is the room that
    /// is always enough: some bytes more than what it writes then.
    pub fn blk_together_seen(together: *const blk_together, message: *mut u8, message_max: u64, message_bytes: *mut u64) -> blk_result;
}
extern "C" {
    /// Writes the edits that another copy does not have, by the message with what it has seen, as much
    /// as fits. With an empty one it is all of them, for somebody who comes, or to keep the session in a
    /// file, each message after its size: to open it, the app gives them to `blk_together_receive` one
    /// by one, with a step when there is no room. One that is larger than `inbox_bytes_max` is never
    /// taken. How the text is saved goes last, and always if somebody said it, as `seen` does not have
    /// it. `*from` starts at zero, and it is called until BLK_NOTHING_TO_DO. BLK_INVALID if `seen` is
    /// wrong.
    pub fn blk_together_missing(together: *mut blk_together, seen: blk_piece, from: *mut u64, message: *mut u8, message_max: u64, message_bytes: *mut u64) -> blk_result;
}
pub const BLK_TOGETHER_NAME_BYTES_MAX: u32 = 64;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_together_cursors {
    /// sizeof(blk_together_cursors)
    pub size: u32,
    /// Of the selections.
    pub count: u32,
    pub selections: *const blk_selection,
    /// To paint with them. BLK_TOGETHER_NAME_BYTES_MAX at most.
    pub name: *const u8,
    pub name_bytes: u64,
}
sized!(blk_together_cursors);
extern "C" {
    /// Writes a message with the selections of this person. The next one that the others get takes its
    /// place. Its places are of the text of now, so what this person did goes before, with
    /// `blk_together_send`. The selections that do not fit, or that nobody would keep, are left out.
    /// BLK_LIMIT_REACHED if the name is longer than BLK_TOGETHER_NAME_BYTES_MAX.
    pub fn blk_together_cursors_write(together: *mut blk_together, cursors: *const blk_together_cursors, message: *mut u8, message_max: u64, message_bytes: *mut u64) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_together_present {
    /// sizeof(blk_together_present)
    pub size: u32,
    pub name_bytes: u32,
    pub person: u64,
    /// Until the next `blk_together_receive`, `blk_together_reserve`, `blk_together_gone` or
    /// `blk_together_destroy`. No other call moves it.
    pub name: *const u8,
    /// How many there are.
    pub selections: u64,
}
sized!(blk_together_present);
extern "C" {
    /// Whose cursors there are, from zero on. BLK_NOTHING_TO_DO after the last one.
    pub fn blk_together_present_get(together: *const blk_together, index: u32, present: *mut blk_together_present) -> blk_result;
}
extern "C" {
    /// The selections of one of them, in the text of now. The ones next to letters that did not come
    /// yet are left out. What somebody else writes at an end of a selection is not in it, as in the
    /// editor of its owner. Answers how many there are.
    pub fn blk_together_selections(together: *const blk_together, index: u32, selections: *mut blk_selection, selections_max: u32) -> u32;
}
extern "C" {
    /// Somebody left. Their edits stay. BLK_NOTHING_TO_DO if there are no cursors of them.
    pub fn blk_together_gone(together: *mut blk_together, person: u64) -> blk_result;
}

/// The size of each struct and the place of each field, for the tests.
#[doc(hidden)]
pub const LAYOUT: &[Layout] = &[
    ("blk_together_limits", size_of::<blk_together_limits>(), &[
        ("size", offset_of!(blk_together_limits, size)),
        ("runs_max", offset_of!(blk_together_limits, runs_max)),
        ("edits_max", offset_of!(blk_together_limits, edits_max)),
        ("kept_bytes_max", offset_of!(blk_together_limits, kept_bytes_max)),
        ("inbox_bytes_max", offset_of!(blk_together_limits, inbox_bytes_max)),
        ("messages_max", offset_of!(blk_together_limits, messages_max)),
        ("writes_max", offset_of!(blk_together_limits, writes_max)),
        ("people_max", offset_of!(blk_together_limits, people_max)),
        ("present_max", offset_of!(blk_together_limits, present_max)),
        ("selections_max", offset_of!(blk_together_limits, selections_max)),
    ]),
    ("blk_together_options", size_of::<blk_together_options>(), &[
        ("size", offset_of!(blk_together_options, size)),
        ("flags", offset_of!(blk_together_options, flags)),
        ("allocator", offset_of!(blk_together_options, allocator)),
        ("document", offset_of!(blk_together_options, document)),
        ("limits", offset_of!(blk_together_options, limits)),
        ("session", offset_of!(blk_together_options, session)),
        ("person", offset_of!(blk_together_options, person)),
    ]),
    ("blk_together_info", size_of::<blk_together_info>(), &[
        ("size", offset_of!(blk_together_info, size)),
        ("full", offset_of!(blk_together_info, full)),
        ("runs", offset_of!(blk_together_info, runs)),
        ("runs_max", offset_of!(blk_together_info, runs_max)),
        ("edits", offset_of!(blk_together_info, edits)),
        ("edits_max", offset_of!(blk_together_info, edits_max)),
        ("kept_bytes", offset_of!(blk_together_info, kept_bytes)),
        ("kept_bytes_max", offset_of!(blk_together_info, kept_bytes_max)),
        ("inbox_bytes", offset_of!(blk_together_info, inbox_bytes)),
        ("inbox_bytes_max", offset_of!(blk_together_info, inbox_bytes_max)),
        ("messages", offset_of!(blk_together_info, messages)),
        ("messages_max", offset_of!(blk_together_info, messages_max)),
        ("people", offset_of!(blk_together_info, people)),
        ("people_max", offset_of!(blk_together_info, people_max)),
        ("present", offset_of!(blk_together_info, present)),
        ("present_max", offset_of!(blk_together_info, present_max)),
        ("has_unsent", offset_of!(blk_together_info, has_unsent)),
        ("has_unseen", offset_of!(blk_together_info, has_unseen)),
        ("reserved_bytes", offset_of!(blk_together_info, reserved_bytes)),
        ("newline", offset_of!(blk_together_info, newline)),
        ("has_mark", offset_of!(blk_together_info, has_mark)),
        ("writes_max", offset_of!(blk_together_info, writes_max)),
        ("reserved", offset_of!(blk_together_info, reserved)),
    ]),
    ("blk_together_answer", size_of::<blk_together_answer>(), &[
        ("size", offset_of!(blk_together_answer, size)),
        ("is_more", offset_of!(blk_together_answer, is_more)),
        ("waiting", offset_of!(blk_together_answer, waiting)),
        ("full", offset_of!(blk_together_answer, full)),
        ("tag", offset_of!(blk_together_answer, tag)),
        ("changed", offset_of!(blk_together_answer, changed)),
        ("missing_bytes", offset_of!(blk_together_answer, missing_bytes)),
    ]),
    ("blk_together_cursors", size_of::<blk_together_cursors>(), &[
        ("size", offset_of!(blk_together_cursors, size)),
        ("count", offset_of!(blk_together_cursors, count)),
        ("selections", offset_of!(blk_together_cursors, selections)),
        ("name", offset_of!(blk_together_cursors, name)),
        ("name_bytes", offset_of!(blk_together_cursors, name_bytes)),
    ]),
    ("blk_together_present", size_of::<blk_together_present>(), &[
        ("size", offset_of!(blk_together_present, size)),
        ("name_bytes", offset_of!(blk_together_present, name_bytes)),
        ("person", offset_of!(blk_together_present, person)),
        ("name", offset_of!(blk_together_present, name)),
        ("selections", offset_of!(blk_together_present, selections)),
    ]),
];

/// Each number of the header, for the tests.
#[doc(hidden)]
pub const NUMBERS: &[(&str, i64)] = &[
    ("BLK_TOGETHER_STARTS", BLK_TOGETHER_STARTS as i64),
    ("BLK_TOGETHER_FULL_NONE", BLK_TOGETHER_FULL_NONE as i64),
    ("BLK_TOGETHER_FULL_RUNS", BLK_TOGETHER_FULL_RUNS as i64),
    ("BLK_TOGETHER_FULL_EDITS", BLK_TOGETHER_FULL_EDITS as i64),
    ("BLK_TOGETHER_FULL_KEPT", BLK_TOGETHER_FULL_KEPT as i64),
    ("BLK_TOGETHER_FULL_PEOPLE", BLK_TOGETHER_FULL_PEOPLE as i64),
    ("BLK_TOGETHER_FULL_INBOX", BLK_TOGETHER_FULL_INBOX as i64),
    ("BLK_TOGETHER_FULL_MESSAGES", BLK_TOGETHER_FULL_MESSAGES as i64),
    ("BLK_TOGETHER_FULL_WRITES", BLK_TOGETHER_FULL_WRITES as i64),
    ("BLK_TOGETHER_FULL_DOCUMENT", BLK_TOGETHER_FULL_DOCUMENT as i64),
    ("BLK_TOGETHER_FULL_COUNT", BLK_TOGETHER_FULL_COUNT as i64),
    ("BLK_TOGETHER_FULL_PRESENT", BLK_TOGETHER_FULL_PRESENT as i64),
    ("BLK_TOGETHER_MESSAGE_BYTES_MIN", BLK_TOGETHER_MESSAGE_BYTES_MIN as i64),
    ("BLK_TOGETHER_MESSAGE_WRONG", BLK_TOGETHER_MESSAGE_WRONG as i64),
    ("BLK_TOGETHER_MESSAGE_EDITS", BLK_TOGETHER_MESSAGE_EDITS as i64),
    ("BLK_TOGETHER_MESSAGE_SEEN", BLK_TOGETHER_MESSAGE_SEEN as i64),
    ("BLK_TOGETHER_MESSAGE_CURSORS", BLK_TOGETHER_MESSAGE_CURSORS as i64),
    ("BLK_TOGETHER_MESSAGE_SAVING", BLK_TOGETHER_MESSAGE_SAVING as i64),
    ("BLK_TOGETHER_NAME_BYTES_MAX", BLK_TOGETHER_NAME_BYTES_MAX as i64),
];
