# Changes

Versions 0.x may break the API. Each one says how to move to it.

## Not out yet

- `kotlin/` is a package for Kotlin and Java, in the JVM from Java 11 on: Gradle takes it from the repository and compiles it with CMake
  ([how](docs/guide/kotlin.md)). A place counts what `String` counts, a frame is a copy, and what an app may do wrong is an exception. `Raw`
  has all the functions of the headers. The build for Android is there too, and nobody has tried it yet.
- `python/` is a package for Python 3.11 or later: `pip install "blinky-editor @ git+https://github.com/Osmait/blinky#subdirectory=python"` compiles it with
  the C compiler that is there, and nothing else ([how](docs/guide/python.md)). A place counts what `str` counts, a frame is a copy, and
  what an app may do wrong is an exception. `blinky.raw` has all the functions of the headers.
- There is a package for Swift, for macOS, iOS and Linux: `import Blinky` has a document, an editor, its view and the box to find, as classes that need no
  care with memory nor threads ([how](docs/guide/swift.md)). `CBlinky` is the header as it is, and the modules are products of their own.
- There is a package for Go, with cgo: `go get github.com/Osmait/blinky/go/blinky` has a document, an editor, its view and the box to find. A frame is a copy, two
  goroutines at once panic, and what nobody closes goes with the garbage collector ([how](docs/guide/go.md)).
- The package for the web has an editor that is ready, `@osmait/blinky/editor`: `create(element, { text, language })` puts it in an element, with its
  colours as variables of CSS, the keyboard, input methods, telephones, the clipboard, a box to find and a screen reader
  ([how](docs/guide/page.md)). The web site and `examples/web/` use it. The core alone is `@osmait/blinky`.
  That is its name in npm, where it is not yet.
- `@osmait/blinky/react` is a component of React over that editor: `<Blinky text={text} onChange={setText} />`. React is an optional peer dependency
  ([how](docs/guide/page.md)).
- Setting `text` of an editor of the package changes only what is not the same, and the cursors stay in their text.
- In that editor, an app may show another file, change the text or move the cursors while an input method writes a word, or while a letter is held
  for its accent. The next letter of the word **deleted letters of the other file**, or the ones before the new cursor. Who paints their own page or
  app has to look for the same ([in a page](docs/guide/web.md), [in C](docs/guide/person.md)).
- In that editor, in Safari, a word that an input method is still writing stays when the focus goes away, as in any field. It **was lost**, and
  undo did not have it.
- In that editor, a drag of the mouse that leaves the text takes the text along, as in Monaco: faster when it is farther, and also if the mouse is still.
  It **selected lines that nobody saw**, and the screen stayed where it was. Who paints their own page or app has to do the same
  ([how](docs/guide/person.md)).
- The examples of a terminal, in C and in Rust, and the one of a window do the same: they selected no more than a screen, or lines that nobody saw.
  Who started an app from one of them has to take it.
- The package has both builds of its module, and `@osmait/blinky/fast` is the address of the second one. `load` reads its module in node too, without
  being given its bytes, and says what came when an address gives something that is not a module.
- An app in Rust has two crates in `rust/`: `blinky`, which is safe, and `blinky-sys`, with the raw declarations, which compiles the library with
  the compiler of the system. A language is a feature, and so is each module ([how](docs/guide/rust.md)). They are not published yet:
  cargo takes them from git, or from a folder.
- The example of Rust for a terminal, `rust/blinky/examples/terminal.rs`, keeps the file as it was when a save fails, says why and stays open. It
  **cut the file** and ended, without what was written. A long paste arrives whole, where one with letters that are not ASCII could be dropped,
  and Ctrl+Q asks when something is not saved. Who started an app from it has to take the same.
- `site/` has the web site, https://osmait.github.io/blinky/: a home page with a Blinky to try, all the documentation with a search, and
  `llms.txt` for agents. The preset `wasm` makes it, or `node site/build.mjs` after it ([how](site/README.md)). Nothing of it goes in an app.
- In an editor without the focus (`blk_editor_focus_set`), a proposal that is refused after its other edits went in, and a paste that is
  cancelled while it waits for colours (`BLK_DO_SEQUENCE_CANCEL`), leave the cursors where they were. They ended some letters away.
- An app that builds Blinky with its own code does not get our warnings: they are only for who works on Blinky (`BLK_DEVELOPER`). With the
  clang of Apple there were 501.
- The package for the web has `LICENSE` and `THIRD_PARTY_NOTICES.md`, which an app that carries it has to keep. What an app has to say is
  in the second one.
- The lines that stay at the top (`blk_sticky_frame`) have the height that `blk_view_tall_add` gave to their row, and the ones below them
  start after it. They had the usual one, so the letters of a larger font were cut there.
- A next edit that a source offers (`blk_next_edit_offer`) after the width, the settings or the text changed, and before the next
  frame, does not **stop the program** any more. It happened when the lines wrap in another way now and the screen was not at the
  start, for an edit that comes after another one that was accepted, or with `BLK_OFFER_ASKED`. In other cases the Tab went to an
  edit that was already on the screen, or accepted one that was not.
- The small window of a next edit that is out of the screen has the letters that change also when they are far away in a long line, after its
  first `row_bytes_max` bytes. For a deletion, or a place to go to, it had **other letters** of that line.
- What an app asks a view after a change, and before the next frame, is as after that frame. If the width, the settings, the hints
  or the text above had changed, the rows on the screen were only a guess until somebody painted them: a click went to another
  line (`blk_view_hit_get`), and `blk_view_box_get`, `blk_view_letters`, `blk_view_runs`, `blk_view_boxes`, `blk_view_reader_page` and
  `blk_view_ruler` answered about other rows, or `blk_view_scroll_set` left the screen some rows away. They cost the same. With
  `BLK_VIEW_MEASURES_LETTERS`, they may say BLK_NEEDS_WIDTHS for any letter on the screen, as `blk_view_frame`, and not only for the
  ones of their row.
- `BLK_FINDING_REPLACE_ALL` that stops in the middle, because the editor became read-only or its word separators changed, leaves
  all the cursors where they were. Only the first one was left, and without the focus (`blk_editor_focus_set`) it stayed where the
  edits had taken it.
- The lines that had no colours because the text was inside of too many things, more than 4,096 ways, have them again when there
  is room. After deleting what took it, code and texts stayed with the wrong colours, and `lines_known` said that they were right,
  until each line was edited or the language was set. It is what happens with 10 MB of another language in a file that is Ruby.
- A fold that had no room in its view (`hidden_left_out`) is hidden by the next `blk_folds_step` once there is room again, as after
  `blk_view_lines_show` or without some zones. Its lines were seen until the folds changed.
- The lines of a fold are not left hidden for ever when another one could not be hidden (`hidden_left_out`), because there was no
  room or because no line would be seen. After an edit that added or took lines away, opening every fold did not show some of them,
  and neither did `blk_folds_destroy`: nobody could read that text on the screen.
- `blk_folds_step` does not **stop the program** when an editor has another view (`blk_view_create`) with nothing folded, after its folds
  hid lines in the one of before.
- `blk_document_brackets_run` reads no more lines than it is told, also after a command in thousands of lines, as replacing in all
  of a file. It read every line that the command changed in one call: 350 ms with 20,000 places in 10 MB of C, and 2.4 ms now with
  1,000 lines for each call. While it answers 0 there is more, as before. A frame did the same if the brackets have no colours or
  have the tokens of the app: 58 ms, and 3.2 ms now. It says `is_late` meanwhile.
- The headers said less than what is so about the memory of three objects: `blk_document_indents_create` takes 100 KiB besides its
  lines, the colours 2.5 MiB and not 2.3, and the completion 1.9 MiB and not 1.8. BLK_BRACKET_BESIDE only finds a pair that is
  closed, and `blk_together_seen` says how much room is always enough, which is some bytes more than what it writes.
- `BLK_DO_MARK_SET` in a document without room for one more place says BLK_FULL_ANCHORS in `limit_full`: a larger `anchors_max` helps.
  It said BLK_FULL_FIXED, that nothing does.
- **Several people**: accepting a proposal leaves what another person wrote at the cursor while the list was open, and only takes the
  rest of the word if nobody else changed it. It **deleted their text for everybody**. When they move the word itself, with text
  before it in its line, the list closes, also if a letter comes before the app says anything: it wrote over other letters. And also
  when they change letters of the word before the cursor and it is as long as before: accepting one **took their correction out**.
  With `BLK_ACCEPT_INSTEAD`, if they deleted a letter that the first proposal had replaced, the next one **deleted others in its
  place**. Now it says BLK_NOTHING_TO_DO, and the first one stays.
- **Several people**: a proposal that has no room after its other edits went in, or a BLK_FINDING_REPLACE_ALL that stops in the
  middle, when the last thing that another person did changed nothing in this text, as deleting what was deleted here too. It
  **stopped the program**. Now it is as if nobody had asked for it, and the cursors are where they were.
- **Vim**: a `[` that nobody closed is a letter in a pattern, whatever comes after it, so `/a[i-1` finds `a[i-1]` as in Vim. It ended with
  E944, as `i-1` was read as a range. `\_[` too, which was E769.
- **Three pages of the guide left out a step, and an app that follows them loses text.** The library is the same: look at your app.
  - **`large.md`, saving**: if a person may type while the file is copied, look at `edits` again **before** the function reads the new
    file, and copy all again if it is another number. The new file had parts of two moments, and after `BLK_LARGE_CHANGED` from
    `blk_large_saved` nothing could be saved any more.
  - **`together.md`, a session in a file**: write the size of each message before it. A message does not say where it ends, so a file
    with several of them, from some hundreds of edits on, was `BLK_INVALID` when it was opened. The same through TCP.
  - **`memory.md`, `command_run`**: use `blk_editor_command_next` to run a command again. A long text that is typed with
    `BLK_HOW_KEYBOARD` goes in letter by letter, and the ones that had gone in were typed twice.
- **Vim**: after a command that shows another file, the rest of a mapping, of a macro or of a line goes on in that file, as in Vim. With
  `:nnoremap gn :edit notes.txt<CR>Go`, the `Go` **wrote in the file that the person had left**, which nobody saw. For this the app says the
  window that it shows in `window_number`, which is new at the end of `blk_vim_reply`: **set it in the answer to every command and
  action that may show another window**. With zero they go on in the window that asked, as before. The guide says how.
- **Vim**: a command of `:` that the app did not define with `blk_vim_command_define`, as `:edit`, `:split` or `:w`, **waits for its answer**
  (`BLK_VIM_EVENT_WAITS`) if something comes after it: `:w|d` and a mapping with `:w<CR>x` changed the text before the app could save it. An
  app that answered only some of the requests with that flag has to answer all of them. One that it defined waits only with
  `BLK_VIM_COMMAND_WAITS`, as before.
- **Vim**: when the app says that a command that waited has failed (`is_failed`), the rest of its line is not done, and a `:g` that has it
  ends, as in Vim. After `:silent!` both go on. And the insert of a CTRL-O goes on after a command that waited, whose next keys
  were taken as commands.
- **Vim**: `blk_vim_escape` forgets a CTRL-\ that waited for its second key. It took the next key that was typed.
- `blk_pattern_find_after` looks for a pattern in a document as if another text was before one of its places: a look behind, `^` and
  `\b` see it. It is for who writes several changes at once and wants the next match as after the ones that wait. It is under
  `BLK_UNSTABLE`.
- **Vim**: `:s` that joins lines goes on as Vim does. The rest of a line that was joined does not start again: `:%s/^ *\|\n//g` took
  the blanks of all the lines, where Vim leaves the ones after a line that was joined, and `:%s/^\s*\n/-/` made one line of several
  empty ones, where Vim makes one of each two. `\<`, `\>` and a look behind see there what was written, and a look behind over the end
  of a line sees the one above as it is by then. The same with the flag `c`.
- **Vim**: a class of control letters takes no line break. `:g/[[:cntrl:]]/d` **deleted every line of the file**, `:%s/[[:cntrl:]]//g` and
  `:%s/[\x00-\x1f]//g` joined them all, and `:g/a/s/[[:cntrl:]]/x/` stopped the program. The same for any range that goes over the letter
  10, as `[\t- ]`, for `\%x0a` and `\%d10`, and for `\k` with such an `'iskeyword'`. As in Vim that letter is a zero byte of the line,
  and only `\n` and `\_` take the end of one.
- **Vim**: `U` takes back only what the keys did. If another person, or the app, had written in that line since then, `U`
  **took that away**, in every copy of the text, and brought back what they had deleted. Now such a change forgets the line,
  as one that adds lines does, and `U` rings the bell until the next change. What is accepted at the cursor of an insert is of
  the insert, as before.
- **Vim**: a mapping whose right side starts with the first key of its left one, and not with all of it, as
  `:nmap <leader>a <leader>b`, runs the mapping that it names. Its keys were done **as if nobody had mapped them**.
- **Vim**: CTRL-A and CTRL-X in an empty line do nothing and are no error, as in Vim. They **ended the macro**, the mapping or the
  `:normal` that they were in, so `qa<C-a>jq9@a` stopped at the first empty line. In a line with letters and no number they
  end it, also as in Vim.
- **Vim**: `H` and `L` with a count go over a closed fold as over one line, as `j` and `k` do, also after an operator: `d3L`
  **deleted other lines** than in Vim. If something is folded they stay on the screen. `L` alone goes to the first line of a
  fold that is the last thing on the screen, and not inside of it, where an app opened it.
- **Vim**: a text that `blk_vim_text` gives over an argument of a snippet, as what an input method writes in `foo(${1:b})`,
  leaves the cursor after it. **What came next went inside of it**: `foo(h!ello)` in the place of `foo(hello!)`.
- **Vim**: a key of a window is done also when the keys that wait in another window for the rest of a mapping do not fit
  there. It **was lost**, and `blk_vim_keys` answered `BLK_LIMIT_REACHED` for the other ones.
- **Vim**: `blk_vim_command` takes a `:setlocal` also while a command waits for its answer in another window. An app that opens
  a file for `:edit b.py` got `BLK_BUSY` when it said how that file is indented, so the keys that went on there **used the
  options of the module**: `:e b.py | >` shifted a line with a tab.
- **Vim**: `BLK_SETTING_READ_ONLY` is for the keys of Vim too. They **wrote in an editor that was read-only**: `dd`, `:s`, `u`, and
  all the others. Now a command that would change the text changes nothing, no register either, and fails with `E21: Cannot make
  changes, 'modifiable' is off`, so it ends a macro, a mapping or a `:g`. No insert starts. With a snippet open, the keys wrote
  nothing and nobody said why. An app that wrote with the keys of Vim in such an editor has to take the setting away before.
- **Vim**: what a person types after `<C-o>.` while the app looks for its clipboard, if the change took something from it, as
  `"+p`. The keys were **done as commands**, as `dd`, and not typed in the insert, and some of them stopped the program. Now they do
  the same whenever the answer comes.
- **Vim**: a macro that calls itself and asks something of the app in each turn, as `qa"+p@aq@a`, **had no end**: an app that
  answers at once stayed there, and the text grew. It ends with `E169: Command too recursive` after a million keys, as the others.
- **Vim**: a click in Insert mode while the app looks for its clipboard. The answer **stopped the program** if the insert had a
  count, as `3i<C-r><C-o>+`, and without one it wrote the letter `+`. The register goes where the click was now, and a count ends
  there. After an app that says it has no clipboard, the first letter that was typed was lost.
- **Vim**: a snippet of the app, as a proposal that is accepted with the mouse, while an insert with a count is written again and
  waits for the clipboard. The answer **stopped the program**. The count ends there, as with a click. And a snippet whose first
  place starts at the cursor ends the count of an insert as any other one does.
- **Vim**: a `.` whose keys leave no area this time, as `:'[,']normal! v` before a `d`, and a count for the motion that its operator
  waits for, as `2w`. It **stopped the program**.
- **Vim**: CTRL-T and CTRL-D in the insert of a block, as `<C-v>jcone<Home><C-d>`, with the cursor before the end of what was typed, or
  after a `0` or a `^`. The other lines got **letters that nobody typed**, or the program stopped.
- **Vim**: keys that are typed in a window while a command of the app, as `:Save`, waits for its answer in another one. They were
  done **in the document of that other one**: a `:%d` took away the text that nobody was looking at. Now they get `BLK_BUSY`, as while
  the clipboard waits.
- **Vim**: `blk_vim_text` answers the question of `:s///c`, and it is the letter that `<C-r>`, `<C-v>` or `<C-k>` waits for in a line of
  commands. The question stayed there, or the letters went into the line.
- **Vim**: an edit of one window, as `dd`, while another window of the same document asks the question of a `:s///c` that was
  answered with `y` before. It **stopped the program**.
- **Vim**: keys with `BLK_VIM_KEYS_FIRST` while a command waits for the clipboard or for room. They went **in the middle of that
  command**, and with an insert with a count they stopped the program. They go after it, and before what was typed later.
- **Vim**: `p` and `P` over an area, as `<C-v>jly` and then `jlvp`, in a document with little room left. The area **went away and
  nothing took its place**, and the app was not asked for room. Now it is asked for all that both need, before anything goes.
- An undo or a redo writes in no other linked range (`blk_editor_link`). If the step was of before the link, `BLK_DO_UNDO` copied what it
  left to the others, so `<div>x</div>` ended as `<>x</>`, and there was **nothing to redo**.
- **Vim**: with the place of a snippet open, `u` takes back the same after a command of `<C-o>` with any room of the document. When the
  command goes out of the place and comes back, as `:1normal cwx`, it left **one step or two**, and the snippet ended or not.
- **Vim**: `<C-o>` goes at once to the next line when a deletion or `J` left two jumps in one line, and a count goes as far as in Vim, also
  if the line where it starts is in the list already. It stopped **twice in the same line**, and `3<C-o>` could go nowhere.
- **Web**: tabs are a piece by themselves, with their `width` in pixels, and any other piece has `width: null`. A page that left them to the
  `tab-size` of the browser painted what comes after a tab a whole tab stop **away from its cursor** and from the mouse, after letters of
  East Asia and in a row that goes on with an indentation. `examples/web` paints them so, and `docs/guide/web.md` says how.
- An edit of a server that the client cannot read makes `blk_lsp_edits_get` answer BLK_INVALID. It **left that one out and gave the others**,
  so a format or a rename was half done: a file could end with its old text and the new one. A line or a column that is larger than any
  text, as the `Number.MAX_SAFE_INTEGER` of a server in JavaScript, is the end now, and it was one of those that nobody could read.
- After `letters_max` different letters (16,384), a view that measures its letters gave each new one a wrong width **for good**, and the
  page of the guide had a line for that which never ran. A frame says how many of its letters are so in `widths_left_out`, and then an app
  calls `blk_view_widths_clear` and asks for the frame again: `docs/guide/frame.md` has the loop. The package for the web does it by itself.
  What a command had just shown is shown again with the right widths, and the screen stays as far to the right as it was.
- To leave a place of a snippet that changes what another one has, as the `${1/(.*)/${1:/capitalize}/}` of `useState`, after an edit of the
  app is a step of undo of its own. It went **in the step of the app**, with its `tag`: an undo of a rename in several documents took it back.
- `BLK_DO_UNUSUAL_BREAKS` after an edit of the app is a step of undo of its own. It went **in the step of the app**, with its `tag`: an undo
  of a rename in several documents put the line breaks back.
- **Vim**: a jump to a line that was cut keeps its column when a command as `:%s` waits for room, as when it does not. `<C-o>` went to the
  end of the short line, also after it grew again.
- **Vim**: `g;` after an insert in a block, as `<C-v>jjIx<Esc>`, keeps the place of an older change of its second row, as Vim does, and it is
  the same if the insert waited for room.
- **Vim**: the message of before stays after an `:earlier 9s` that waited for room in the middle, as when it does not wait.
- **Vim**: `gv`, `` `< `` and `` `> `` keep their column when the line of the area goes away, as in Vim: after `wVd`, `gv` selects from the
  second word of the line that comes there. It went to the start of that line.
- `blk_editor_pairs_count` says how many of the pairs that closed by themselves the editor remembers, for an app that writes the letters by
  itself. With zero it has no need to say where the cursor is between two of them.
- **Vim**: with `BLK_VIM_CLOSES_PAIRS`, a count, a `.`, a macro and a mapping write the same as their keys one by one. `2.` over `o"x<Esc>` went
  over the quote of the copy before, and left its own **without the one that closes it**, unless the document had little room.
- **Vim**: an app that answers `BLK_VIM_REQUEST_ROOM` with `is_failed` is asked once for each key that a person types. `<C-r>"` in Insert
  mode, `<C-r>.`, `<C-a>`, a macro and a mapping asked again **for each letter** that they type, a thousand times in a document that is
  almost full. And `<C-r>"` asks for the room of all of its letters at once, as `<C-r>a` does.
- **Vim**: `]p` over a block with the cursor in its first row, as `<C-v>k`, asks for the room of the indentation that it writes, which is
  the one of that row. In a document with little room left the block **went away and nothing took its place**.
- A snippet that goes inside of another one and changes one of its places at once, as `${1/(.*)/${1:/upcase}/}`, is one
  step of undo. After what another window or the app wrote it was two, and an undo in the other window **stopped the
  program**.
- A `}` or a `)` that takes the indentation of the line that it closes goes in no step of undo of the app. After a rename
  in several documents, `blk_document_undo` of the rename **took the bracket away** too.
- `blk_lsp_document_hold`, which is new, keeps the text that a server has until it answers a request. rust-analyzer says what a
  proposal imports only when it is asked for it (`completionItem/resolve`), and only while it has the text of when it gave the
  proposals. The guide says how to ask ([Proposals and language servers](docs/guide/servers.md)). `examples/terminal.c` and
  `examples/window` did not, and **`HashMap` went in without its `use`**. Now they do.
- `BLK_ACCEPT_LATE` with a pointer in `edits` and zero in `edits_count`, as the empty list of many languages is, waits for the late
  edits as with NULL. `blk_completion_late_edits` answered `BLK_NOTHING_TO_DO`, and **the import never went in**. In the same way
  `blk_editor_snippet` takes a `text` with an empty list of `edits`, which was `BLK_INVALID`.
- The late edits of a proposal (`BLK_ACCEPT_LATE`, `blk_completion_late_edits`) are a step of undo of their own if the app changed the
  document after the proposal. They went **in the step of that change**, with its `tag`: one undo took back both, and the undo of a
  rename in several documents took the import out.
- **Vim**: `gv`, `` `< `` and `` `> `` after an undo are the ones of before the step that it takes back, as in Vim, and a redo gives the
  other ones. After `Vjjd` and `u`, `gv` selected **the line after the area**, or a part of it, so one more command changed a line that
  nobody had selected. How much room the document had changed it too.
- **Vim**: a put over an area, and other commands that take something away and write in its place, are done whole or not at all also
  when the memory that lacks is of a snapshot, as the one that `blk_lsp` keeps of each document. If the app said that there was no
  more, the area **went away** and nothing was written. In the package for the web, replacing all asks for more memory then too.
- **Vim**: what is typed in an insert after a change of the app, as a format that answers late, or of another window of the document. It
  went **in the step of undo of that change**, with its `tag`: one undo took back both, and the undo of a rename in several documents
  took away what was typed later. Now it is a step of its own.
- **Vim**: a snippet of the app while the line of `<C-o>:` is open, if the command takes text away, as `:normal cc`. The program
  **stopped** when the command ended.
- **Vim**: CTRL-G `j` and `k` after an arrow that took away the indentation of `cc`, `S`, `o` or Enter. They went to the column of
  another line, and in the last line they **stopped the program**.
- **Vim**: lines that are put over an area in a text of one empty line, as `cc<Esc>Vp`, leave that line below, as in Neovim. After
  `<C-o>`, as `cc<C-o>vgp`, the insert goes on in it: the program **stopped** there. It takes no line only if none was left, as
  after `dG`.
- **Vim**: an insert over a block after an arrow, as `<C-v>jjI<End>;<Esc>`, when a line of the block is shorter and the document
  asked for more room: another line **got the text twice**.
- **Vim**: `:put :` and `@:` in a document that asked for more room took the line that was typed now as the last one, and not the
  one before it.
- **Vim**: `:put :` when no line was typed before, and `:put /` when nobody has searched, say `E30` and `E35` and put nothing. They
  put an empty line. So do `":p`, `"/p` and CTRL-R with them, which said nothing, and end a macro or a mapping.
- **Vim**: `<C-o>2u` in an insert, also with CTRL-R, `g-` or `:earlier 2`, when the second step asks for more room. It **wrote `1u`
  in the text** and undid one step. And in the same case the `''` after a `2u` went to another line.
- **Vim**: what a `:normal` changes after an undo, as `:normal uAZ`: `u` goes to where that change starts, and not to where the
  line was typed.
- **Vim**: an operator whose motion is a line that undoes, as `g~:undo<CR>` or `>:earlier 2<CR>`, asks for its own room after it. In
  a document without it the operator was not done, or older steps of undo were forgotten, and the app was not asked to reserve. And
  `u` after it goes to where the text of the operator starts.
- **Vim**: a macro, a `.` or a `:normal` that waits for room in its middle leaves the screen where it was until it has it. The
  screen went to where the cursor was then, and at the end it showed other rows than with room from the start.
- **Vim**: CTRL-R CTRL-O, or CTRL-R CTRL-P, of an empty register in Replace mode, as after `qaq`. The next Tab over blanks, or the next line
  that `'textwidth'` breaks, **stopped the program**. And Backspace gives back what was there before the register, as Neovim does.
- **Vim**: a letter in Replace mode over a longer one, in an insert of a block that had gone back before its start with CTRL-U,
  CTRL-W or Backspace, as `<C-v>I<C-u><Insert><C-v>065`. The next key **stopped the program** in the last line.
- **Vim**: the marks `A` to `Z` of a line that goes away. If the document refused the edit after it said that there was room, as its
  author may, a mark that was not in the first column **stopped the program**. And after `dd` in the only line of a text the mark
  was in twice its column.
- **Vim**: with a snippet open, `u` after an arrow, a click or `<C-g>u` in the middle of an insert also took away what was typed
  before it. It takes only what came after, as without a snippet, and `.` types only that again after a click. A Tab to the next
  place is no new step, as before.
- **Vim**: after an insert longer than `insert_bytes_max`, which is 64 KiB, `<C-a>`, `".p`, `<C-r>.`, `:put .` and `@.` wrote only
  a part of it, and said nothing. They write nothing now and say that it was too long, and `blk_vim_register_get` has nothing for
  `.`. An app where people insert more at once makes the limit larger. Without any insert, `<C-a>` and `<C-r>.` say E29.
- **Vim**: an error with a message inside of the keys of `:g/x/normal`, as `"zp` of a register that nobody wrote or `:foo`, ends the
  `:g`, as in Neovim. It went on with the next lines, each one with its error. What only rings, as `fQ`, does not end it.
- **Vim**: undo and redo are jumps, as in Neovim 0.13: ``` `` ``` and `<C-o>` go back to where the cursor was before them. And `<C-o>`
  in the line of the last place of the list goes to the one before it, also after another `<C-o>` that went nowhere.
- **Vim**: an operator up to a mark that is after the last letter of its line, as `` d`a `` after `$max0`, leaves the last
  letter, as in Neovim. It took it too.
- **Vim**: an `<Esc>` in the `:` line that a mapping, a macro or a `:normal` opens runs that line, as in Vim: `:nmap Q :d<Esc>x`
  deletes a line. It left the line, and what came after it ran alone. `<C-c>` leaves it, and so does who types Escape.
- **Vim**: `:q!`, `:undo`, `:bnext`, `:split` and the others that take no lines are `E16: Invalid range` from a selection, as in
  Neovim. An app that defines its own `:q` without `BLK_VIM_COMMAND_RANGE` had E481 there, and one that does not was asked to
  close.
- **Vim**: after `<C-o>gp` at the end of a line, and `` <C-o>`a `` to a mark there, what is typed goes after the last letter, as
  in Neovim. It went **before it**. And after `<C-o>$`, `<C-o>~` or `<C-o>x` there, `<C-w>` and `<C-u>` take all that is before
  the cursor.
- **Vim**: after `:let @/ = 'x'`, `n` goes forward, as in Vim. It went backward if the last search did. `:let @/ .= 'x'` adds to
  the pattern, and it took its place. And that pattern is not among the ones that Up gives.
- **Vim**: a letter of control that is written as itself in a mapping, as the `^M` of `nmap Q :w^M` in many a `vimrc`, is its
  key, as in Vim. It was typed as a letter, so the line stayed open. A CTRL-V before a letter takes away what that letter means,
  as in `^V<CR>`.
- **Vim**: Up in a search gives back all that was typed, as `/foo/e`, as in Vim. It gave `foo`, so the cursor went to another
  letter. And one that was typed after a `/` comes back after a `?` written for that sign.
- **Vim**: `:g.a\.b.d` deletes only the lines with a dot between those letters, as in Vim. The backslash was taken away, so it
  deleted **every line with any letter there**. And `?a\?b` and `:?a\?b?` look for the letter `?`: they took it for the `\?` of
  a pattern.
- **Guide**: a new page, [Places, views and files](docs/guide/places.md): going to a line that may be in a closed fold, opening a
  file as it was left, a text that nobody writes, selecting a rectangle, and one file in two parts of the window.
- **Vim**: with a snippet open, a key that is not for its places, as `<C-k>a:`, and another one after it in the same call wrote the
  second one in all of the places. It happened with a mapping, a macro and `blk_vim_keys`, and when the first one had to wait for
  room. Now it is as when they come one by one.
- **Vim**: the blanks that Enter writes in a snippet with one cursor go away with `<Esc>`, as those of any other Enter.
- **Vim**: after `:silent!`, and in what it runs, a key or a command that fails ends alone, and what comes after it goes on, as in
  Vim: `:onoremap ae :<C-u>silent! normal! kV2j<CR>` works also on the first line.
- **Vim**: from a selection, `:silent! 1d` and `:keepjumps 1d` go by the range that `:` writes, and not only by the `1`: they
  deleted **another line**. A command that takes no range, as `:noh` or `:let`, says E481 there and what comes after its `|` is not
  done, and one that takes no `!` says E477.
- **Vim**: `:9|d` in a text of five lines is E16, as in Vim. It deleted **the last line**. `:9` alone goes to the last line.
- **Vim**: `:2`, `:t.`, `:m0` and `:p` from a selection leave the cursor in the column of its end that moved.
- **Vim**: `%` on the `#` of `#define X(a)` goes to the `)`. It only stayed there if the line was not a condition as `#if`.
- Vim: until the first jump, ``` `` ``` and `''` are the first line, as in Vim, and not `E20`. So ``` *``cgn ```, which many people map to
  a key, works in a file that was just opened. Before, what was typed after it ran as commands.
- **Vim**: a selection made with as many keys as `repeat_keys_max`, and then a command of two keys as `gU`, **stopped the program**.
  With the usual limit it took 16,382 keys, and with 64, `V`, `j` 62 times and `gU`. Now `.` after it is over an area of that size.
- **Vim**: a text of the clipboard that is larger than `text_bytes_max` ends the command that asked for it, and `blk_vim_answer` is
  BLK_LIMIT_REACHED. It was BLK_INVALID and the command went on waiting, so every key after it was BLK_BUSY.
  `blk_vim_register_set` with such a text is BLK_LIMIT_REACHED too.
- **Vim**: `blk_vim_window_follow` leaves the screen where it is if only the text changed. Each letter of another person, and each
  answer of a server, took who had scrolled away to read back to the cursor. After a selection of the app, or with `is_jump`, the
  screen shows the cursor, as before. With a view, a window takes two more anchors of its document.
- **Vim**: `gj` and `gk` go to the next row where the cursor may be. Under a hint that fills a row, as a long type, `gk` stayed in
  the same line for ever, and in Thai in a narrow view `gj` did, where a vowel or a tone starts a row.
- **Vim**: `.` after an operator over an area that a `:` left, as the ``:normal! `[v`]`` of many mappings, runs that line again, and it
  took another text. `gv` brings back the column where `j` and `k` go, also after `$`. After `>ii`, where `ii` is a mapping that takes
  whole lines, the cursor is in the column where it was, and not in the one of the last key of the mapping.
- **Vim**: a command that jumps and ends where it started, as `yG` or a `:s` in its own line, leaves ``` `` ``` and `''` as they were,
  as in Vim. They went to where the cursor already was. CTRL-O also goes to where a line was deleted with `:d`. While such a command
  goes on, a window takes one more anchor of its document.
- Adding, changing or removing a zone costs the same however many its line has. With 4,000 in one line, as the lenses of a text
  that was deleted, changing all of them took 3.8 s, and now 3 ms.
- Undo and redo find the cursors of their step at once, however large `undo_groups_max` is. Undoing 100,000 steps went over all
  the newer ones each time: 6.0 s, and now 0.3 s.
- The web: `select` with something that is not a list, and `measure` that is not a function, throw a `BlinkyError` of the code
  `invalid`. The first one stopped the module, and every document of the page with it.
- **Vim**: `dd`, `cc` and `:d` in a text without lines leave the registers as they were, also after an undo that leaves it so. One
  `dd` too many put an empty line over the last one that was deleted, and `p` gave that.
- **Vim**: CTRL-W takes a blank with a mark over it as a blank, and goes on to the word before it. A `:g` whose last `:s` has no
  line to go to ends at the first letter, as the others. `` `[ `` after `gw` of a block is its first corner.
- `blinky_treesitter.h` said 4 to 10 for each KiB in `steps_max`, and real code takes 9 to 26: with 10, a file of the largest size
  had **no colours at all**. It says 200 now. An app that followed the old number should change its own.
- **Vim**: `:let mapleader = " "`, as in most `vimrc` files, sets the leader of the mappings that come after it, and
  `:let maplocalleader` the one of `<localleader>`. Both were E15, and only `:set mapleader=,` did it.
- **Vim**: `:\/` and `:\?` look for the last pattern of `/` or `:g`, and not for the one of a `:s`, which deleted another line.
  `:s\/x/`, `:s\&x&` and `:g\/d` are there, and any other sign after the backslash is E10.
- **Vim**: `:&&`, `:&` and `:~` read a `~` of the replacement again, so it is the last text each time. After an empty one, a `~`
  in a pattern is E33. With `&` as the sign of `:s`, `\&` is that letter.
- **Vim**: CTRL-\ CTRL-N and CTRL-\ CTRL-G leave the question of `:s///c`. A command that waits for room says its message once.
- The web: `answer()`, `view()`, `hit()` and `box()` give only what `blinky.d.ts` names, without `size` and `reserved`.
- **Snippets**: undo of a snippet that was accepted inside of another one takes its places away too, and Tab goes to the next
  place of the outer one. It went to the ones that were gone, and their transforms wrote letters in the text.
- Destroying an editor or a view under a window of Vim, or a language of tree-sitter before its parses, **stops the program**
  there, and a document that `blinky_lsp.h` has open is BLK_BUSY. The next key read memory that went back.
  `blk_vim_window_open` is BLK_INVALID with an editor of another document or a view of another editor. What an app has over
  the core may say the same, with `blk_document_use_start`, `blk_editor_use_start` and `blk_view_use_start` and their ends.
- **Vim**: `:s/x/\='<'.submatch(0).'>'/` wrote the expression itself in the text, and so did `:let @a='x'.'y'`. Strings,
  numbers, registers and `submatch()` are joined with dots now, and what is something else is E15. `"\<Esc>"` and `"\x41"`
  are read as in Vim. A `:let` may end in a comment, and `:let @"='x'|d` does both.
- **Vim**: `:v /foo/ d`, with a blank before the pattern, took the blank as the sign of the pattern and deleted every line.
  The same in `:g`, and `:s /a/b/` was refused.
- **Vim**: CTRL-X and the key after it, as CTRL-X CTRL-O, change nothing in an insert, and CTRL-\ CTRL-N leaves any mode. An app
  that has CTRL-\ for itself takes it away with `:unmap`, as any other key.
- In a block of code whose language is not loaded, as `mermaid` in Markdown or a script with only HTML, the line and block
  comments change nothing, and brackets, words and Enter have no rules, as in Monaco. They were the ones of the language
  outside: `<!-- let a = {}; -->`. The tokens that an app gives may say BLK_LANGUAGE_UNKNOWN for the same.
- **Vim**: in a block insert, an arrow before anything is typed takes all the lines to that column, also back from an `I` and on
  from an `A`, and CTRL-T and CTRL-D after it give the other lines only what was typed. They got a piece of the first line.
- **Vim**: an operator that waits for a `:normal`, as the one of a text object made with a mapping, goes on when a key inside
  finds nothing, and with other `:` lines inside. After `cin(` with no bracket, what was typed ran as commands.
- **Vim**: a closed fold stays closed after `yyp`, `Vyp`, `:put` and `o` on it. What went after it made it grow, and then
  the app opened it.
- **Vim**: a `~` in `:s` stands for the last replacement that is a text. After a `\=` it wrote the expression itself.
- **Vim**: an insert over a block that begins with an arrow, Home or End, as `<C-v>jI<End>;<Esc>`, writes what was typed in
  each line, and not a letter of the first one.
- **Vim**: `:s` and `:g` with a pattern that makes no sense remember it as the last one, as Neovim does.
- **Vim**: `U` after `o` and Escape beside an indented line does not write the blanks again. After `:d`, `z.` and CTRL-D
  the cursor is not in the middle of a letter if the line starts with a blank with a mark over it.
- **Patterns**: one letter may be repeated up to 65,534 times, as in `.{2000,}`, and not only 1,000. `a{1,65535}` had no
  limit and is refused now. In **Vim**, `\v` alone is found everywhere, `\%#=1` and `\%C` do nothing, and `\g` is a `g`.
- **Large files**: the header and the guide say how much memory is asked for: 81 MiB for a file of 10 GB with its editor and its
  view, and 182 for 1 TiB. They said less than 30 and some 40, which was near what is touched. Nothing changed in the code.
- **Several people** and **tree-sitter**: two numbers that an app may give no longer end it. `blk_together_create` and
  `blk_together_reserve` answer BLK_INVALID if `present_max` times `selections_max` is more than 2,147,483,647, as for each limit
  alone. `blk_ts_parse_run` with zero steps does nothing, and says what is left.
- In a language inside of another one, as a script in HTML or a block of code in Markdown, Enter follows the rules of the
  language of the cursor, and sees only the text that is of it. `def f():` in a block of Python indents the next line, and
  `/**` in a script goes on with ` * `. The rules were the ones of HTML or Markdown. `blk_editor_new_line_indent`,
  `blk_editor_new_block_indent`, the indentation of what is typed, closing brackets and moving lines do the same.
- **Vim**: `gw` ended the app if a line of the paragraph ended with a blank and a loose mark. `:sort /a\|b/` and
  `:let @/='a\|b'` lost the backslash; any sign that is no letter may open the pattern of `:sort`.
- **Vim**: an operator with nothing under it, as `x` in an empty line, makes `U` forget the line of before. A `:g` that an
  error ends after a `:s` leaves the cursor at the first letter of its line.
- **Vim**: in a line from right to left, `<Left>` and `h` go to the left, and `<Right>` and `l` to the right, as the arrows
  without Vim. `blk_view_box_get` says with `BLK_BOX_LINE_FROM_RIGHT` that the line of a place goes from right to left.
- **Vim**: with several windows in Insert mode, `.` does only what was typed in one of them, and not also what the other ones
  typed in between. A window that goes on after another one changed something starts another insert for `.`, as after a click.
- **Vim**: when the app has no more room, a command of several edits is done whole or not at all. `p` over a selection deleted
  it, wrote the register, and put nothing.
- **Vim**: CTRL-R with a long register in Insert mode asks for its room before the first letter. In a document that was almost
  full it stopped in the middle, with half of the text written. With `'textwidth'` a line of 24 KB was refused in the same way.
- **Vim**: `%` after `$` in Visual mode finds its bracket, so `V$%d` deletes a whole function. It did nothing, and only the first
  line was deleted.
- **Vim**: in a `:g`, `:s` leaves the cursor at the start of the line for the command after its `|`, and an empty line that a
  `vd` joins with the next one takes its place in the `:g`. `:s/\n//` with a `|` after it goes to the first letter of the line.
  `V$` and a `}`, `)` or `]]` that finds nothing forgets the end of the line.
- **Vim**: `f`, `t`, `F`, `T` and `r` take a letter with all of its code points, as an emoji with its tone of skin, a flag or `e`
  with a loose accent. They took the first one, and after `ct` the others were written in the file. An app gives such a letter in
  one text, with `blk_vim_text`: the examples do.
- `is_late` of a frame is only of the lines on the screen, and the header and the guide say so: the pair of a bracket may be
  below it. An app goes on with the colours until they end, and then asks for one more frame. `examples/window` did not, and a
  bracket stayed as one without its pair after a quote was deleted.
- **Vim**: `.` deletes nothing of the file after a snippet that took the place of what was typed, as `len(…)` for `le`. It deleted
  as many letters as the text that the snippet has by itself.
- **Vim**: the sign of a command inside of `[...]` is a letter of its pattern: `:%s/[^/]*$/END/`, `:g/[/]c/d`, `/a[/]b`. The
  pattern ended there. As in Vim, a `[` that nobody closes takes the rest of the line.
- **Vim**: a `$` before `\c` or `\C` is the end of the line, as in `/foo$\c`. It was a dollar of the text.
- **Vim**: `.` repeats a put over an area also if the register had nothing. The area went away, and `.` did the command of before.
- The guide and `examples/window`: a command that lacks room asks for twice as much, and then only for what it lacks. An app that
  followed the guide ended when somebody indented a file of a million lines, which fits. `memory.md` says how many places one
  command may change.
- **Vim**: after an undo or a redo, `` `[ `` and `` `] `` go to the starts of the first line and of the last one that it changed.
  They were where the change had left them.
- **Vim**: `.` after writing over the text that a snippet has by itself writes only what was typed. It deleted as many letters of
  the file as that text had, and joined lines.
- **Vim**: in a snippet, a key that needs more room asks the app for it, as any other, and waits. The oldest undo went away in
  silence, and then the letter was lost.
- **Vim**: when an edit of another person joins two places of a snippet, the insert goes on. It went to Visual mode, and what was
  typed next were commands.
- **Vim**: going back over a long row of flags takes what the row grows, with `b`, `ge`, `F`, a count of `h`, quotes and
  brackets. Each step counted all the flags before it: with 64,000 bytes a `b` took 7 s.
- **Vim**: `$`, `\n`, `\%$` and the other patterns of one place are not found in the middle of an emoji of several. `:s/$/;/`
  put the `;` inside of it, and `:s/\n/ /` did not join the line. Two flags together are two letters.
- **Vim**: `@:` inside of a `:normal` runs the line of before, and not the `:normal` itself: `:g/foo/norm @:` changed nothing.
  The register `:` has the last line that ended, if a person typed some key of it: one that is all of a mapping or of a macro
  leaves it as it was, and does not go to the history either.
- LSP: a code with a language in a hover gets more back quotes around it than the ones it has. With three of them in a line, the
  rest of the code was read as text.
- **Vim**: `\@3<=` and `\@3<!`, the look behind with a limit of bytes. They were refused with E383. And
  `\@<=` and `\@<!` look only in the line of the match and in the one before it, as Vim does. A `blk_pattern` has both things
  with the new flag `BLK_PATTERN_LOOK_LIMITS`.
- **Vim**: `:sg`, `:sr` and the others are `:s` with flags, and `&` may be the sign of `:s&a&b&`.
- **Vim**: another range after the first one is skipped, as in `:'<,'>%d`. With it `:s` is E488 and `:g` does nothing, as in Vim.
- **Vim**: a `"` starts a comment after every command that has them in Vim, and a `|` in it is of the comment.
- **Vim**: while a snippet is open, the keys of an insert write in all of its places. An app gave the letters to the editor, but
  Backspace, Delete, CTRL-W and Enter went to Vim, which changed only the first place and closed the snippet. Now the app gives
  every key to Vim, and has nothing else to do.
- **Vim**: `blk_vim_window_follow` keeps Insert mode, and all the selections, while a snippet is open. It started Visual mode over the
  first place, and the snippet ended, so an app that called it after a proposal of a server, as the guide says, lost it.
- **Vim**: a mark in an empty line stays there when `p`, `o` or `:t.` puts lines after it. It went down with the new ones, and
  a `:g` lost its place in the same way. An empty line of a `:g` that is joined with the next one is still one of its lines.
- **Vim**: `:normal` leaves an area open for its next line, as Vim does, so in `:%normal vl` each second line closes it.
- **Vim**: `:delmarks! a` is E474, and forgets nothing.
- **Vim**: the indentation that Enter or `o` wrote goes away with the next Enter or Escape also when somebody else wrote in
  the text in between.
- **Vim**: CTRL-R in the rows of a block asks the app for about the room that its text needs. It asked for many times more, 96 MB for
  20 KB in 1,000 lines, and an app with a limit wrote nothing. A long one could also stop with only a part written.
- LSP: errors come alone from every server. The client said that it could ask for them, so rust-analyzer sent only the ones of
  the compiler, and pyright none. An app that asks says it with the new flag `BLK_LSP_ASKS_PROBLEMS` in `blk_lsp_start`, where
  `reserved` is `flags` now. **An app that asked before has to say it.**
- Both examples: a file that another program deletes, as git does when the branch changes, is said once and counts as one with
  changes. Closing it asks, and saving makes it again and says so. It was closed without a word, and its text was lost.
- LSP: the client does not say `dynamicRegistration` of `publishDiagnostics` any more, as the protocol has no such name.
- LSP: `blk_lsp_pattern_has` and the scores of a selector answer zero to a text that is not UTF-8, or that has bytes and no
  letters. Several people: `blk_together_missing` takes an empty `seen` that has a pointer, as one without it.
- The guide of several people makes room for a command with more than 16,384 places, as a replace of all, and for its undo. Its
  code ended the program there. `blk_together_info` has `writes_max`, so an app knows how much to ask for.
- A document goes on after its edit number 4,294,967,295, which ended the program. The numbers of `content` start again there, and
  the header says how an app that keeps one for so long looks at `version` too. The same for the requests of the proposals and of
  the signatures, whose numbers start again from one.
- LSP: a text, or a notebook, that changed 2,147,483,647 times ended the program. It is `BLK_LIMIT_REACHED` now, and the app closes
  it and opens it again.
- The guide of the mouse, and `examples/web`: a drag is of the last cursor, with `BLK_DO_LAST_MOVE_TO`, `BLK_DO_LAST_WORD_SELECT` and
  `BLK_DO_LAST_LINE_SELECT`. With the ones that they said, one pixel of movement after an Alt and a click selected all the text
  between the two cursors. An app that followed them has to change its drag.
- **Several people**: how the lines end and the byte order mark are of the session, so everybody saves the same bytes. Who joined
  a file of Windows, or opened its session from a file, saved it with `\n` and without its mark. `blk_together_info` has
  `newline` and `has_mark`, `blk_document_newline_set` goes to the others, and `blk_together_mark_set` changes the mark. A
  session that was saved before opens as always. They go in a message of a new kind, `BLK_TOGETHER_MESSAGE_SAVING`: a version
  from before answers `BLK_UNSUPPORTED` to it, and an app has to go on after that answer, as `desk_receive` of the guide does
  now. The program of the guide of before ends there, but only in a session of a file with `\r\n` or with a mark.
- The guide to edit with several people makes room for more people, edits and letters, and asks how much `blk_together_seen`
  needs. A program with its code ended after some 256 openings of the same text, or 65,536 edits: an app that copied it
  needs `desk_reserve`, and what `desk_edit`, `desk_step` and `desk_ask` do now.
- The web: `settings` and `viewSettings` went over all of the constants for each option, 1.5 ms each call. They take 0.05 ms.
- **Vim**: `W`, `E`, `B`, `iW` and `aW` stop at every blank of Unicode, as `w` does. A `dW` before a narrow blank deleted two words.
- **Vim**: CTRL-E and CTRL-Y count a closed fold as one line, and the cursor never ends inside of it. The next key wrote in a line
  that nobody saw.
- **Vim**: when the app edits while a `:g/a/s//b/c` of an operator asks, as in `d:g/a/s//b/c`, the operator ends with the question.
  It stayed, and a later `:g` of the app did it: it deleted text that nobody had asked for.
- **Vim**: `.` after `ys/x` and the letter of a pair read memory that was of other things by then.
- **Vim**: `:s/\_[ab]/X/g` leaves the line break after a match that ends its line, as Vim does. `:%s/\_[^a]/-/g` joined all of
  the lines.
- **Vim**: `z10<CR>` does not move the cursor, `gU` and `~` write `ẞ` for `ß`, `d/a/e;/b/` takes the `b`, and `<kEnter>`, `<kPlus>`
  and the like are keys.
- **Vim**: after `:y`, a `j` goes to the column of before, and after `:mark` or `:k` to the one of the cursor. A `gg` after
  `:g/a/ka` went to a column of before the `:g`.
- **Vim**: a `J` or a `gJ` over an area, or with a count above 2, is what `.` repeats also if there was no line to join, and
  with more lines than there are `.` keeps how many there were.
- **Vim**: CTRL-A and CTRL-X over a number that does not fit in 64 bits write 18446744073709551615, as Neovim. They wrote
  another number.
- **Vim**: `:mark a` and `:k a` put the mark in the first letter that is no blank, as Vim does.
- **Vim**: `@.` types the last insert as commands. It did nothing.
- **Vim**: with a mapping of `0`, as `nnoremap 0 ^`, the zero of `20G` or `d10l` is of the count.
- **Vim**: a pattern may have any number of `\<` and `\>`. With four of them, as in `/\<TODO\>\|\<FIXME\>`, it was refused with
  E363. They are also faster: `:%s/\<\w/x/g` over 2.4 MB took some 400 ms and takes 250. A `blk_pattern` does the same with the
  new flag `BLK_PATTERN_WORDS`, and `blk_pattern_words_set` says what a word is.
- **All the cursors of a line stay** after a line comment and after Copy Line Up or Down. Some of them went away, as in
  Monaco, above all with three or more.
- **Transpose** and Transpose Letters with several cursors: each one does its own. When one of them had nothing to change, as a
  selection, it left its place and the others did what was of another one, as in Monaco.
- **Join Lines** keeps the cursor of the last line when that one is empty. It went away, as in Monaco.
- **Vim**: a register that is put whole while typing, as with `<C-r><C-o>a`, no longer moves the place where the insert goes on
  when `.` types it again after CTRL-O. It could also stop the program if the text was shorter by then. And `.` with a `c`
  after CTRL-O ends the insert, as `c` does.
- **Large files**: `newline_mixed` of `blk_large_info` says that a part of the document ends its lines in more than one way: an
  edit there leaves all of its lines with one.
- **Linked ranges** end when something else changes one of them: an edit of the app or of another window, or a command as Move
  Line Down. The next letter wrote the whole name where the other one had been: `<ulx>aulx end`.
- **Vim**: CTRL-T while a block is inserted: the other lines get only what was typed. They got a letter or blanks of the first one.
- **Vim**: `I` and `A` over a block change nothing in the other lines if nothing is written, as `A<Esc>` or after Backspace. They
  left blanks in the ones that are too short, and in the place of a tab. While such a line waits, the others get their text at
  `<Esc>`, as in Vim.
- **Vim**: `vp` of whole lines in a text of no bytes, as after `dG`, leaves no empty line at the end.
- **Vim**: a pattern may repeat a place, as `\%^*` and `\_^\{-1,}`. It was E64.
- **Vim**: CTRL-R after `4>>` over lines that start with empty ones goes back to where the command was.
- **Vim**: `dv'a` in the line of the mark writes the register `"-`, and not `"1`.
- **Vim**: a `:s` of a `:g` that joins a line with the next one takes that one out of the `:g`, as in Vim. It went to the joined
  line again: `:g/^/s/^.*\n//` deleted all the text, and not every other line. If it breaks a line, the `:g` goes to the rest of
  it.
- **Vim**: `gn` over the last line selects its end if the pattern takes it, as `/two\n`, and `j` after `gn` goes to the column of
  before.
- **Vim**: CTRL-G `j` and `k` while inserting, which go to the next line in the column where the insert started, and
  `<C-Home>` and `<C-End>`, which go to the ends of the text.
- **Vim**: `` `< `` and `` `> `` keep their column when something changes before them in their line, as the other marks do. They
  went with the text.
- **Vim**: `.` after a `p` of an empty register is that `p`. It did the command before it again, so `dd"qp.` deleted two lines.
- **Vim**: `\U`, `\L`, `\u` and `\l` in the replacement of a `:s` keep what goes with a letter: the accent of an `e` with U+0301,
  the vowel signs of Hindi and Hebrew, the tone of an emoji and the rest of a joined one. They were deleted, without a message.
- **Vim**: `:s/.*/\u&/` over `\one` gives `\One`, as in Vim. The `\` was the letter that it changed.
- **Vim**: `gU`, `g~` and `~` leave the iota under a letter of Greek that is a code point of its own, as Vim does.
- **Vim**: `p` of what was yanked from an empty place, as `yi"` over `""`, puts nothing and is no error, so a macro and a mapping
  go on. E353 is only for a register that nobody wrote. `"_p` does the same.
- **Vim**: `".p` with no insert yet is E29, and it and `@y` of a register that nobody wrote end a macro.
- **Vim**: `%` goes over the brackets that are in a comment, if `'commentstring'` has `//` or `/*`, as Vim does. `d%` on the `{` of
  a function with `// }` in it deleted only a part of it. And `[/` finds the start of `*/*/`, which is its first `/`.
- **Vim**: the marks `` `{ ``, `` `} ``, `` `( `` and `` `) `` are the start and the end of the paragraph and of the sentence, so `:'{,'}s/a/b/` works.
- **Vim**: `gj`, `gk` and `gm` in an area take the line break of a line that is shorter, as `j` and `k` do: `vgjd` left it there.
- **Vim**: `:delmarks` with a name that no mark has is E475, and `:mark` is E191. They did nothing, and did not say so.
- **Vim**: `go` takes an area up to a line break, and not to the letter before it.
- **Vim**: `gF` over a block or over lines stopped the program.
- **Vim**: a pattern takes whole letters, as Vim does: `.`, `\w` and `[aeo]` take an `e` with U+0301 after it, or two emoji that
  are joined, and `e` alone is not there. `:s/./x/g` cut them. A `blk_pattern` does the same with the new flag
  `BLK_PATTERN_WHOLE_LETTERS`.
- **Vim**: some commands inside of others stopped the program: `A<BS><C-g>j` in the last line, `:normal .` after `".p`, a macro
  after CTRL-O that ends in half a command, CTRL-R CTRL-O of several lines in an insert over a block of one line without room
  in the document, and a block that is put over the end of the text and does not fit the memory of a key.
- **Vim**: the insert goes on after CTRL-O and a `:normal` that inserts something, or that has a CTRL-O itself. It ended there,
  and what was typed after it were commands: `i<C-o>:normal ix<CR>Z<Esc>` had no `Z`. A `:normal ix<C-v><C-o>` typed in Normal
  mode leaves Normal mode, and not that insert.
- **Vim**: after a `:normal`, `j` and `k` want the column where it left the cursor also if a `:g` goes to its next line, so
  `:g/o/normal jrx` changes the same column below each one.
- **Vim**: after CTRL-O, a command that goes to the middle of a tab that ends its line leaves the insert after it.
- **Vim**: after CTRL-O, a macro that ends in a command that waits for a letter, as `f`, leaves Insert, as in Vim.
- **Vim**: the places of `g;` and of the jumps that are in the first column of a line go back with it when a put over it is
  undone.
- **Vim**: `gwgw` in a line that starts with blanks and a mark, as U+0301 alone, stopped the program. A blank with a mark over it
  is not where a line breaks.
- **Vim**: `.` after a command over an area types the keys of the selection again, as Neovim 0.13 does: after `viwd` it deletes
  the word under the cursor, and not as many letters as before. If the selection fails there, nothing changes. A count is
  of its first command, and a register typed before `.` is not for it. After an area of the mouse, of `gv` or of a page it
  is still one as large.
- **Vim**: `.` does a comment, a surround or an action of the app over an area again. It did nothing.
- **Vim**: `.` after an insert types its arrows too: `iab<Left>c<Esc>.` writes `acb` again. It had only what came after the
  last arrow. After `<PageDown>`, a click or CTRL-O it is still that.
- **Vim**: `w`, `b` and `ge` that go as far as they can but not as far as asked end a macro or a mapping, as any motion that
  fails.
- **Vim**: with a `'textwidth'`, `gw` breaks and joins lines by itself, with their indentation and the mark of their comment, as
  in Neovim 0.13, and the cursor stays on its letter. It asked the app for `format`, as `gq` does and as `gw` goes on doing
  without a width. `gww` is `gw` up to the next word, as there: a line is `gwgw`.
- Searching a long text that is nearly in every place, as a line of `=` in a file full of them, takes a time that grows as
  the text, and not as one length by the other.
- **Find**: Next and Replace only go to the matches that the box shows. With `aa` in `aaa` and the cursor after the first
  letter, Replace took the last two, as in Monaco, and so did Next when there are more matches than the limit.
- **Find**: where two parts touch, a match without letters is one, and Replace All writes there once.
- **Find**: with the cursor out of the parts, Next and Previous do not skip a match without letters at the edge of one.
- `blk_code_token` has `type` in the place of `reserved`: still zero.
- The late edits of a proposal, as its import, do not go in when undo has taken the proposal out: `blk_completion_late_edits`
  answers `BLK_NOTHING_TO_DO`. After a redo they go in. Monaco writes them.
- Accepting the best proposal when it does not fit keeps the request that was waiting.
- An edit that ends in two `\r`, where a line of a document with `\r\n` ends, keeps the first one also when it goes with a
  suggestion, or through `blk_smaller` when it stays as it came.
- A suggestion that writes a long line again, at many cursors, is trimmed once and not for each cursor, when it is painted
  and when it is accepted. Sorting lines with the `compare` of the app copies a line only when another one was in its place,
  and sorting references of one file does not compare its name each time.
- `blk_references_nearest` counts whole letters: two names that share the first bytes of a letter did not share it.
- **Vim**: with `BLK_VIM_FINDS_LINES` in the flags of `blk_vim_create`, `f`, `t`, `F` and `T` go on in the other lines that the
  window shows, as flash.nvim does.
- Indent, Outdent and Duplicate with several cursors in one line change the line once, and every cursor stays. As in Monaco,
  a line without blanks got an indentation for each cursor, one with blanks lost cursors, and Duplicate copied the line for
  each one. With thousands of cursors in one line they do not grow faster than the text any more.
- **Vim**: `U` puts back the last line that was changed, as it was before all of its changes, and the next `U` brings them
  again. It was one `u`. A line of more than 4,096 bytes is too long for it.
- **Vim**: `:earlier` and `:later`, with a number of steps or with `s`, `m`, `h` and `d`, and `g-` and `g+`. The undo of a
  document is one line, so these two go where `u` and CTRL-R go. `f` is refused: only the app knows when it writes the file.
- **Vim**: `:undo` and `:redo` leave the column that `j` and `k` go to, as in Vim. They took the one where the cursor ended.
- **Vim**: a redo goes back to where the command was typed also when the change cut a line near it, as `:s/i/\r/`.
- `blk_document_undo_step` says the tags of all the steps of undo or of redo, one after another. It is not stable yet.
- **Vim**: `u` and CTRL-R with nothing more to undo ring and end the mapping, the macro or the `:normal` that has them, as in
  Vim. What came after them was done. `:undo` and `:redo` only say it, and the line goes on.
- **Vim**: `u` and CTRL-R leave the cursor where the command was typed, as Neovim 0.13: after `vjd` where `v` was, and after a
  mapping where its key was. It went to the change. A redo of something far from there goes to the first line that changed.
- **Vim**: `'textwidth'` breaks a line while it is typed, with the indentation and the mark of its comment, as in Neovim 0.13.
  There is `'formatoptions'`, with `tcqj` from the start: `t`, `c`, `r`, `o`, `l` and `j` do what they do there.
- **Vim**: `:retab`, with a range, `!`, `-indentonly` and a width, as in Neovim 0.13. With a width it sets `'tabstop'` of the
  document, which an app gets as `BLK_VIM_EVENT_OPTION`.
- **Vim**: `:set` of `'tabstop'`, `'number'`, `'wrap'` and the others that move the letters of the screen makes `j` and `k`
  measure their column again.
- **Vim**: an undo that joins a line with the one before it, and then takes out letters of both, ended the program if a mark
  was in one of them.
- **Vim**: `:put` and `:iput`, with a line, `!` and a register, as in Neovim 0.13. With `"+` or `"*` the app gets a request for
  the clipboard, and what comes after waits: the rest of the line, the other lines of a `:g` and the keys.
- **Vim**: the marks `A` to `Z` are of all the files: `` `A `` and `'A` from another one ask the app for `edit` with its
  name, the line in `count` and the new `column` of the event. They stay when a file closes, and are in its text again when
  it opens. An app says the name of the file of each window with `blk_vim_window_name`, which is new. `mB` was the mark `b`
  before.
- **Vim**: `:marks` and `:changes` show the text of a line without its indentation, as Vim.
- **Vim**: a text that the app writes between CTRL-V and its letter stopped the program with a count, if it had
  assertions, and `.` wrote other letters. It goes before both now.
- **Vim**: `gf` asks the app for `edit` with the name under the cursor or the one of the area, CTRL-W f for `split` and
  CTRL-W gf for `tabedit`. `gF` and the others with an `F` give the line after the name too, in `count`. An app that knows
  `:edit` has `gf` already.
- **Vim**: `gx` asks the app for `Open` with the address or the name under the cursor or the one of the area, and
  `:Open` does it with the one that is typed. An app that does not know it says so with its answer.
- **Vim**: CTRL-R CTRL-F in a line of `:` takes a whole address, as `http://a.org/b?c=1`, and a name with a blank after a
  backslash.
- **Vim**: `g;` and `g,` go to the places that changed, with counts, and `:changes` shows them.
- **Vim**: `` `. `` after an insert is the last letter that was typed when a cursor key came after it, and the place of the
  last Enter if nothing was typed later. It was one letter on, or in the next line.
- **Vim**: `` `. `` is in the line that changed after `:s`, `:t`, `:sort`, `gc`, `J`, a delete of several lines and an insert in
  a block, as in Neovim. It was where the cursor was before. `gu` over small letters leaves it where it was.
- **Vim**: a mark keeps its column when letters come or go before it in its line, as in Vim, also after an undo: the ones
  of letters, the one of `gi` and the ones of the jumps. `gi` after a paste in the same line went on some letters later.
- **Vim**: `n` after `:s` or `:g` goes on in the direction of the last search. After a `?` it went down.
- **Vim**: `daw` and the other objects of words leave the cursor at the end of the text when there are fewer than the
  count.
- **Vim**: Backspace at the start of a block with `I`, which goes to the line before, leaves the cursor one letter back
  when the insert ends, and not at the letter where the block started.
- **Vim**: `j` after a text object that is not there goes down in the column of the cursor, and not in one of before.
- **Vim**: `:s/\n/~/`, and `&` or `:s` after `:s/\n//`, leave the cursor at the start of the line, as in Vim.
- **Vim**: `vip` and `vap` keep the column where the area started, if it was in the first line of the paragraph, for `o`,
  `v` and CTRL-V after it.
- **Vim**: `p` over lines with an empty register leaves the cursor at the start of the line.
- **Vim**: `)` goes over a line that starts with a quote or a bracket that closes. It stayed there.
- **Vim**: the register `".` has no CTRL-V before a letter that CTRL-Y or CTRL-E copied, if it is not one of the first
  256.
- **Vim**: `3g_` near the end of the text, which goes nowhere, leaves the end of the line as the column of `k`, as `3$`.
- **Vim**: `J` over an area in the last line, which joins nothing, leaves its start as the column of `k`.
- **Vim**: `gi` inserts where the cursor is when an undo took away the line of the last insert. It went to the end of the
  line before.
- **Vim**: `]p` and `[p` stopped the program when the line of the cursor was longer than the bytes that a key may work with.
- Remove Brackets with several cursors takes out the pair of each one or none. When a pair did not fit after others had gone,
  as in an editor with an `edits_max` of 1, or when who keeps the undo refused it, it said `BLK_LIMIT_REACHED` with the text
  changed.
- **Large files**: when `blk_large_file_set` answers `BLK_LARGE_WAITS` for a file that got longer, nothing has changed. If the
  file was near its `file_bytes_max`, redo was already lost.
- Typing what opens a pair with several cursors does not answer `BLK_NEEDS_TOKENS` when the letters around one of them, or the
  code of the first one, already say that the pair does not close. The app coloured lines that changed nothing.
- `BLK_DO_VALUE_PREVIOUS` and `BLK_DO_VALUE_NEXT` in a line that is longer than `line_bytes_max` answer `BLK_LIMIT_REACHED`, as
  `blk_editor_word` does. They said that there was nothing to do.
- **The package for the web**: `frame()` paints a row in two directions when the cursor, or an empty mark, is at a letter
  without width, as U+200F at the start of a line in Hebrew. It threw, and nothing was painted. The same for a second cursor
  where a long row is cut for lack of room, and every run has its `left` and its `width`.
- `blk_view_boxes`, `blk_view_runs`, `blk_view_letters`, `blk_view_box_get` and `blk_view_hit_get` do not order a row in two
  directions again for each question, and the boxes of a row measure each letter once if they are asked for in order. The
  search matches of a long row with some Hebrew took 0.1 s for each row.
- Going up into a line whose hint takes several rows, and `blk_view_reveal` of the place of that hint, show the row where the
  cursor is painted. The screen started below it.
- **Different from Monaco**: a line comment and Copy Line Up or Down do each line once when several selections share it, also with
  another cursor above them. A line got `// // ` and was copied for each cursor. Selections of several lines that share one are
  copied together, and not only the lines of one of them.
- **Different from Monaco**: Reindent Selected Lines indents each line once when several selections share it. A line got its
  indentation for each cursor, or the answer was `BLK_INVALID` and nothing changed.
- **Several people in one document**: undo of a line that another person deleted too stopped the program, or said that the text
  was the one that was saved. A `BLK_COMMAND_OF_OTHERS` without edits says that others did something that is not seen here.
- **Several people in one document**: a session can be given to somebody new, and opened from a file, after somebody goes on
  with a word that another person wrote after. The new copy stopped at that word for ever, and nothing said so but `waiting`.
- **Several people in one document**: what another person writes at an end of a selection is not selected, so the next key does
  not delete it, and two words that are typed at once in one place are not mixed. The same for the names that change together
  and the places of a snippet. What the app writes still goes in the selection, as in Monaco.
- **Several people in one document**: after another person writes, undo of a proposal leaves out its edits that come late, undo of a
  snippet closes it, and `BLK_ACCEPT_INSTEAD` takes only the word of the proposal before. The late edits were written, the next
  snippet did not select its first place, and another proposal instead could delete some letters that came after the word.
- **Several people in one document**: undo of a text that was replaced, or deleted and written again, gives the old one back in
  its place. If another person had written behind the new one, it came after that: `let foo;` ended as `let  = 1foo;`.
- **Several people in one document**: what somebody writes just before the selection of another person is not painted as
  selected by them. The message of the cursors names the first end of a selection in another way: a copy from before this does
  not take the ones that have letters selected, and answers `BLK_INVALID`. The edits, and the sessions in a file, are the same.
- **Several people in one document**: deleting words of others that are only half in the text, as the document has no room for
  the rest, is refused with `BLK_LIMIT_REACHED` if there are few runs left. With six of them it ended the app.
- **Changing the case** of a long text to title, snake or kebab takes the room of two texts and not of up to five, so
  `text_bytes_max` of an editor may be smaller. The guide says how much, and has a page with
  [what a person does](docs/guide/person.md): copying, undo, the mouse, the wheel and accents.
- **Language servers**: a server that registers several methods with one `id` and takes one of them back loses only that one. It
  lost the first one. The same `id` and method again takes the place of the one before.
- **Window example**: `:w`, `:wa`, `:wq`, `:x` and `:up` never write over what another program wrote, however many times: only a
  `!` does. And saving all the files says that somebody else wrote one of them, and what a second time does.
- **The examples** `examples/terminal.c` and `examples/window` open the fold where a key goes before they take the next one, also when several
  come together, as over a slow network. With `--vim`, a search that went into a closed fold and then `dd` **deleted the whole fold**. The one in
  a window did it also with keys that came slowly, and without Vim nobody saw the cursor after a find or an undo that went into a fold. A key
  that comes with an edit finds the folds as the edit left them. `docs/guide/vim.md` says what another app has to do.
- `examples/terminal.c` leaves no hidden copy of the text beside the file (`.blinky-XXXXXX`) when its window closes, or a signal ends it, while
  it saves.
- **The terminal examples** keep what was typed before they started, or before they went on after CTRL-Z, as Vim does. They threw it
  away, so of `inew` over a slow network `new` could be commands.
- **Terminal example**: with the keys of Vim, a paste in Normal mode leaves the cursor on the last letter that was pasted, as
  in Vim and in Neovim, and not on the first one.
- **Vim**: when the app, or another person, writes just where the cursor is in Normal mode, the cursor stays on its letter, as
  in Neovim. It went to the first new letter, and `x` deleted it.
- **Different from Monaco**: in overtype, the end of a composition only takes the place of as much as each cursor wrote. It
  deleted other text when the cursor or the document moved meanwhile, with several cursors in one line, and over a selection
  when nothing was written.
- **Different from Monaco**: a composition that starts or ends while the editor is read-only does start or end. What was typed
  when it could write again was as in a composition for ever: no pair closed, and overtype took the place of nothing.
- The header says that a `BLK_DO_COMPOSE` that only moves takes every selection away, as Monaco does. It said that a cursor with
  a selection was left as it is.
- A command with thousands of cursors takes the same time in any order that an app gives them. Undo, and commands in long lines
  as deleting, going to the next word or blank line, commenting and growing a selection, could take seconds with cursors that
  went from a line to another and back. They answer the same as before.
- An edit or a command that is refused, as with `BLK_LIMIT_REACHED`, does not end the group of undo of the word that somebody
  is typing. One undo took back only the letters after it. The same for a proposal and for replacing all.
- **The example of large files** never saves over what another program wrote without asking, follows a file that takes the
  name of the one that it opened, and leaves no copy behind when a signal ends it. A search that takes long stops with any
  key. Lines of up to 10,000 bytes are drawn whole.
- **The example of large files** asks again before it ends without saving, or saves over what another program wrote, if
  something was typed after the question. The next Ctrl+Q ended it without a word, minutes later.
- **The example of large files** sees that another program wrote its file again in the same place, also if it is longer now. It
  took it as a log that grew: the old text stayed on the screen, and nothing could be saved any more.
- **The example of large files** takes a paste as one: it is one step of undo, no letter of it is a command, and 2 MB take a
  second and not a minute. If there is no room for all of it, the last line says how many bytes are missing, and there is no
  hole in the middle.
- **The example of large files** writes a tab, alone or in what is pasted or looked for. It lost them all. And an arrow whose
  bytes do not come together, as over a slow network, moves the cursor and does not write `[B` in the file.
- **The example of large files** asks before it saves a file that has another name, or whose owner or access list cannot be the
  same. It said it when it was done. And permissions that were changed while the file was open are not put back.
- **Large files**: the guide and the example put the cursor after what undo and redo bring back. They selected it, so what was
  typed next took its place. An app that copied those lines of the guide has to change them.
- **The examples of the terminal, the window and the web** say when they open a file whose lines end in more than one way.
  Saving leaves only one, so lines that nobody touched changed without a word. The guide says how an app knows it.
- **The example of the window**: a line that was copied or cut without a selection goes above the line of the cursor in any
  file, and each cursor gets its part. In another file it was pasted in the middle of a line, and cut it in two.
- **The examples of the terminal** give the terminal back when somebody stops them, and draw all again when they go on. A
  language server that asks for more than 50 settings at once gets an answer for each one.
- A row with letters from right to left that a command measured before its colours were known is painted once, and not twice.
- **Large files**: finding backwards takes the same however many matches are together. In a text of one letter a step
  takes 0.03 ms and not 2.6, with a text to find of 4 KiB.
- **Large files**: after most of a file is deleted, and its pages have a few bytes each, the window goes on down to the end
  with up to 384 of them instead of 128. A match over more empty pages than that can be replaced.
- **Large files**: `blk_large_file_set` that waits, or that finds the file too long, leaves redo as it was, and a file grows
  until its last page is full also when it has all of its pages.
- **Large files**: `blk_large_destroy` that answers `BLK_BUSY` does not lose what was edited before `blk_large_edited`. Undo
  gave back other bytes after it, or stopped the program.
- **Large files**: with many steps of undo, saving after whole pages were deleted, growing, and replacing what is in many
  pages do not go over all of undo for each step or page. With 120,000 steps a save takes 1.4 ms, and it took seconds.
- **Large files**: pasting and undoing long texts does not end in `BLK_SNAPSHOT_HOLDS_MEMORY` when the app has no snapshot,
  and a paste over all of a long window that is refused is put back. After it nothing else could be done with the file.
- **Large files**: `blk_large_replace` and `blk_large_erase` go on after saving also when undo had no more room, in another
  step of it. They stopped at the same place for ever, and with a small `undo_bytes_max` nothing could be replaced.
- **Large files**: a long deletion after replacing everything up to the limit of undo stopped the program.
- **Large files**: undo gives back lines that end as they did. In a file with `\r\n` they came back with `\n` if its first
  page had been left without lines, and in a page with `\n` that had been emptied they came back with `\r\n`.
- **Large files**: a window that got full, as with a line longer than it, takes edits. They were all `BLK_LIMIT_REACHED`, for
  ever. What is far from the edit leaves the window now, so after a paste an app reads its places again.
- **Large files**: after `BLK_SNAPSHOT_HOLDS_MEMORY`, calling `blk_large_erase` or `blk_large_replace` again does what was
  asked, and no more. With a small `undo_bytes_max` a refused part stayed in the document and was done twice.
- **Large files**: redo of a long deletion, after the file grew, leaves the new lines there. It took them out too, and nobody
  had deleted them.
- **Large files**: undo and redo after a file with `\r\n` grew wrote the text back in another place, or found nothing, and
  answered `BLK_OK`. It happened when what was deleted was at the end of a long text that had been pasted and saved.
- A language server that takes back some of the notebooks or cells that it asked for, and still wants others, is told that they
  are closed. It went on getting what changed in them.
- What a language server registers, or takes back, and the client refuses comes with `BLK_LSP_CODE_FAILED` in `code`. It was as
  one that is good, so an app could watch files for a registration that was not there.
- `blinky_treesitter`: a condition of a query over a capture that repeats, as `((comment)+ @doc (#match? @doc "x"))`, looks at
  each node once, and that counts for the steps of `blk_ts_parse_run`. A long run of comments could take seconds in one call.
- `blk_lsp_document_changed` with a cell whose notebook waits to be opened says `BLK_LIMIT_REACHED`, or `BLK_UNSUPPORTED` once
  the notebook is too long, as with any other document. It said `BLK_OK`, and the server did not have the change.
- With tree-sitter, an expression with more than 65,535 operators has its colours in less than a second. It took a minute, and
  meanwhile what was typed had no new ones.
- With tree-sitter, a word far from an edit that is now read in another way, as a type of C++ that becomes a value, has its
  new colour.
- With tree-sitter, a condition of a query over a node that repeats looks at all of them before the first one has its colour.
- An app that links `blinky_treesitter` does not see the header of the tree-sitter inside any more, so its own one is
  always the one that it includes.
- `blk_lsp_suggestions_get` gives only `\n` as a line break, which is what `blk_suggestions_set` and `blk_next_edit_set` take.
  One suggestion of a server with `\r\n` made them refuse all of them.
- The types of the package for the web have the fields that were missing in `Hit`, `Box`, `Answer` and `ViewInfo`, such as
  `isInZone`, `zone` and `missingBytes`.
- In the package for the web, a place or a line that is no number, such as `Infinity` or `NaN`, is "invalid", as one after the
  end. It was the first one, so `edit` with it wrote at the start of the text and said "ok".
- `blk_lsp_files_get` gives the number of the open document also when a server wants to create, rename or delete its file. A
  symbol whose range has only its start is without a range, and not from the first line to there.
- `blinky_treesitter`: a condition of a query over a capture that repeats, as `((comment)+ @doc (#match? @doc "x"))`, looks
  at each node once, and that counts for the steps of `blk_ts_parse_run`. A long run of comments could take seconds in one
  call.
- `blk_lsp_document_changed` with a cell whose notebook waits to be opened says `BLK_LIMIT_REACHED`, or `BLK_UNSUPPORTED`
  once the notebook is too long, as with any other document. It said `BLK_OK`, and the server did not have the change.
- What a language server registers, or takes back, and the client refuses has `BLK_LSP_CODE_FAILED` in `code`. It was as one
  that is good, so an app could watch files for a registration that was not there.
- A language server that takes back some of the notebooks or cells that it asked for, and still wants others, is told that
  they are closed. It went on getting what changed in them.
- Asking a document for room with `blk_document_edit_room` or `blk_document_undo_room` while the box of find or the echoes
  search no longer stops the program, nor makes them find what is not there.
- A key while the box of find replaces all, with more than `edits_max` matches, no longer leaves a part of them out of its
  step of undo, nor ends the program if the editor is read-only before it ends.
- **Faster**: finding a text of some kilobytes, as a function that was pasted in the box. Each step of `blk_finding_step` and
  of `blk_search_next` counts what it compares: 16,000 bytes in 3 MB of code took 3,509 steps and now 44. A short text that
  is nearly everywhere took up to 25 ms in one step, and now it is less than one.
- A regular expression with `\1`, as `(.{8,})\1`, finds its matches in lines of up to some 1,000 letters, and not of 430. In
  a hostile text and without matching case it gives up after hundredths of a second, and not after more than one second.
- `blk_text_grapheme_after` always moves until the end of the text. It stayed where it was in a letter of more than 64 KiB,
  as one with 40,000 accents, so an app that went over such a file never ended.
- A snippet with `$TM_CURRENT_WORD` goes in with many cursors in a long line, and with one in a line of any size. It answered
  `BLK_LIMIT_REACHED` when the lines of the cursors were more than `snippet_bytes_max` together. The same for the text before
  a `$TM_SELECTED_TEXT` of many lines.
- Accepting an option of a snippet with `BLK_ACCEPT_WITH_OTHERS`, `BLK_ACCEPT_COMMIT` and `BLK_ACCEPT_ASKS`, and another edit
  that ends the snippet, no longer stops the app at the next `blk_completion_state_get`.
- The headers say the least that `work_bytes_max`, `event_bytes_max` and `history_bytes_max` of Vim may be, and
  `edited_bytes_max` and `undo_bytes_max` of a large file, and which three objects answer `BLK_LIMIT_REACHED` to a limit that
  is too large.
- **Different from Monaco**: replacing with a text that starts with `\n` and ends with `\r` writes every line break of it.
  Between two matches that touch, two of them became one, or not, as `written_bytes_max` said, and in a document with `\r\n`
  the last one could be lost.
- **Different from Monaco**: the commands of the box of find that go to a match no longer stay in the first one, nor skip
  others of its line, with a pattern that finds places without letters and has a `^` or a `$`, as `(?=[^z])`, `(?=\$)` and
  `^|$`. With more matches than `matches_max`, the one before no longer goes to a place that is not a match, and neither
  stops at a letter as 😀.
- **Different from Monaco**: without `BLK_FINDING_LOOPING`, the box of find goes on from the cursor after it moves, and
  `BLK_FINDING_CAN_GO_NEXT` and `BLK_FINDING_CAN_GO_BACK` say the same. It looked at the match where it was before. Nor does
  it go around the text when there are just as many matches as `matches_max`.
- A replacement that changes the case of what it writes fits in `written_bytes_max` when its text does. It asked for up to
  four bytes for each letter, so with little room it answered `BLK_LIMIT_REACHED`.
- Typing in a long line of Ruby, whose rules of indentation read all of it, is some ten times faster.
- **Next edits**: once the person went to its label, an edit is as any other one: what is far from the screen has its small window,
  and Tab goes there before it writes. An edit that is all in a fold is never accepted without opening it. Asking what Tab does
  changes nothing, and takes milliseconds with thousands of selections in one line. Deleting the text of a label could stop the
  program.
- An answer of a language server that reads the saved file, as it does not ask for what changes, says `is_old` while the document
  has text that was not saved, and when the file was saved after the question. It was 0, so the answer to
  `BLK_LSP_TEXT_DOCUMENT_FORMATTING` could take out what was not saved.
- **Next edits**: an edit of a line of blanks whose range starts at the line break before it is painted where it will be written.
  Its letters were far to the right, with a line break inside of their box, and `line` was the one before.
- **Next edits**: a word that ends at the start of the next line, as after deleting letters of an edit, is painted up to the end of
  its line. Its box had the letters of both lines, with the break between them.
- **Next edits**: an edit off the screen that changes only a part of an emoji, as the colour of its skin, stopped the program in
  a view with `BLK_VIEW_MEASURES_LETTERS`. The window shows the whole letter, and the app is not asked how wide a part of it is.
- **Next edits**: the small window of what is off the screen could hang or stop the program, in a line longer than `row_bytes_max`
  with letters that are not ASCII. An edit that starts in a fold of more than 256 lines could stop it too, and its boxes were as
  narrow as if nothing after the fold was seen. An edit under a zone that takes all of the screen is out of it, and Tab goes there
  before it writes. It was told as seen. Showing an edit stopped the program in a view without height, or with letters of less
  than half a pixel. With the colours of another object it had the types of the one before. The box of what goes out was not
  there if the screen starts in the middle of its wrapped line.
- **Different from Monaco**: the new lines of an edit that go beside the text after the last one of the screen are on it. They
  were under it, where nobody saw them, and Tab wrote them.
- **Different from Monaco**: decorations with one look and several orders are different marks in `blk_view_ruler`. One that had to
  go over another look could be joined to one that goes under it, or not be there.
- **Different from Monaco**: the new word of a next edit goes over the old one when under it it would not be whole on the screen, as
  in the last row. Nothing said what Tab would write.
- **Different from Monaco**: with several selections, Remove Duplicate Lines and Delete All Left or Right leave each cursor in
  its own text, and not in lines that nobody chose. Join Lines, Remove Duplicate Lines and Reverse Lines work when two selections
  share a line: it was `BLK_INVALID`. A selection inside of another one no longer makes Delete Lines and Join Lines take less.
- **Different from Monaco**: `blk_editor_copied` says what `BLK_DO_CUT` takes out. An empty selection in a line where another one
  has some text copies and cuts nothing. Before, some text was copied and stayed in the document.
- **Faster**: a macro, `:normal`, `iab<Esc>` or anything else that changes the document twice without a frame between them made
  all the lines be coloured again, and the screen had no colours meanwhile. Now the colours follow every change, whoever makes
  it, so an app that changes the document by itself does not have to call `blk_document_colours_run` after each one. They are
  one of the `BLK_FOLLOWERS_MAX` objects of the document.
- **Faster**: joining thousands of lines at once in Vim (`ggVGJ`) or moving them one by one (`:g/^/m0`), with folds. After
  thousands of such edits without a step, only what is folded or made by hand is in the list until the next one.
- **Faster**: a macro, `:normal` or `.` that types a pair of brackets in each line, with `BLK_VIM_CLOSES_PAIRS` and an editor
  without colours or brackets of the document. Each pair read all the text: `:%normal A(x)` in 4,000 lines took 8 s and takes
  0.08 s.
- **Faster**: Enter with thousands of cursors in one line of kilobytes. When the rules of the language would read the same
  line more than 128 times `line_bytes_max`, every new line keeps the indentation of its line.
- The `stamp` of a row of a frame is another one when its letters move and the row is as wide as before: with other widths of
  the app, of the settings or of its hints. An app that keeps where they are by that number painted them at the old places.
- A wrapped line of 8 KB or more with text from right to left is ordered as Unicode says if it fits in `bidi_bytes_max`, as the
  header says. It was always ordered row by row, so numbers at the start of a row could be at the wrong side.
- **Faster**: a suggestion with thousands of cursors in the blanks of one line reads them once. With 4,096 cursors in 32 KB,
  painting it at all of them takes 10 ms, and not one second, and accepting it 12 ms, and not 640.
- **Faster**: a view with `bidi_bytes_max` and text from right to left in a wrapped line that is longer than it. Each row read
  the colours, the given tokens and the hints of all the line. A key took 160 ms in a line of 20 KB with colours that are not
  ready, and 69 ms in one of 1 MB with given tokens. Now it takes 2.5 ms and 0.4 ms.
- **Faster**: `blk_view_guides` with `BLK_GUIDES_ACROSS` in a long row with a letter from right to left. Each guide was measured
  from the start of the row: 189 ms in one of 20 KB, and 902 ms if it has a hint. Now it takes some 6 ms.
- **Faster**: moving thousands of cursors of one line in a view with `bidi_bytes_max`, when any decoration of the document has a
  direction, or with `BLK_DIRECTION_BY_TEXT` in a line without letters. The direction of the line was looked for again for
  each cursor and each row. With 10,000 it took 1.4 s, and now it takes 22 ms.
- **Faster**: moving by words, or deleting them, with thousands of cursors in one long word or in one row of blanks. Each
  cursor read all of it. With 8,192 cursors in a word of 64 KiB it took seconds, and now it takes milliseconds.
- **Faster**: `blk_headings_next` in a long line with many matches that are no headings, with a pattern of the app. Each one
  looked for the comments from the start of the line.
- **Faster**: `blk_symbols_mark` with many symbols and problems in the same place. Each symbol looked at all the problems.
- **Faster**: Toggle Block Comment with thousands of cursors in one line. Each cursor copied the line and looked for the marks
  in all of it. With 8,192 cursors in a line of 64 KiB it took 2.3 s, and now it takes some 40 ms.
- **Faster**: Backspace with thousands of cursors in one long indentation, and Left, Right and Delete there with sticky tab
  stops. In a view without wrapping, also Home, End and the moves of half a line. Each cursor read the line from its start.
- **Faster**: Down with thousands of cursors in the last line, as in a file of one line. Each cursor counted the whole line. With
  4,000 cursors in 1 MB it took 1.9 s, and now it takes 7 ms.
- Outdent takes back an Indent of any number of cursors in one line. With some 600 it was `BLK_LIMIT_REACHED`, and with 8,000
  it took 3 s to say so. Indent and Outdent below a long line no longer read that line for each cursor.
- **Faster**: undo of a command that wrote in one line with thousands of cursors. Undoing Insert Line Before with 8,000 took
  0.36 s, and now it takes 33 ms. An edit with tens of thousands of anchors looks at fewer of them.
- **Faster**: a bracket or a quote typed with thousands of cursors in one line where they typed before. Each cursor copied
  the whole line. With 4,000 cursors in 54 KB, `(` took 0.68 s, and now it takes 12 ms.
- **Faster**: Expand and Shrink Selection with thousands of cursors in one line where they typed before. Each cursor read all
  of the line and its tokens. With 8,000 it took 2.3 s, and now it takes 78 ms.
- **Faster**: Add Next Match and the changes of case with thousands of cursors in one word, or between the same blanks. With
  8,000 they took up to 11 s, and now 16 ms. Two cursors in one word are `BLK_INVALID` however many there are.
- **Faster**: Enter, a paste of several lines and Backspace at the start of many lines, with thousands of cursors, and their
  undo. The line that was cut or joined was read for each cursor. In one line of 72 KB with 8,000, Enter took 0.31 s, and now
  it takes 76 ms.
- **Faster**: the folds after each edit when the app gave thousands of cursors from the last one to the first. They were put
  in order one by one. With 10,000, a step took up to 31 ms, and now it takes what it takes for cursors in order.
- **Faster**: Move Line Up and Down with thousands of cursors on blank lines, in a language with rules of indentation, as
  Ruby. Each cursor read all the blank lines above it. With 1,000 lines, moving them down took 0.87 s, and now it takes 5 ms.
- **Faster**: a quote typed with thousands of cursors between the blanks of one line. Each cursor went over all the blanks
  to know what its letter would be. With 8,000 cursors it took 0.33 s, and now it takes 55 ms.
- **Faster**: Remove Brackets with thousands of cursors in one line. The whole line was coloured again after each pair. With
  4,000 cursors it took 4.5 s, and now it takes 0.11 s. `blk_document_colours` takes 18.5 KiB more for it.
- **Breaks the API**: `paint`, `flags` and `lane` of `blk_decoration` have 32
  bits, as the eight of `flags` were all used. Build again; code that writes them stays as it is.
- **Breaks the API**: `settings` of `blk_editor_options`, `blk_view_options` and `blk_completion_options` is a pointer to them,
  and not the settings themselves, so those options can get new fields. NULL is the usual ones, but a view always needs its
  own. To move: `blk_view_settings settings = {.size = sizeof(settings)};` and `options.settings = &settings;`. An editor that
  only had `.settings = {.size = …}` leaves the line out.
- **Breaks the API** only for an app that was wrong: `blk_document_destroy` is `BLK_BUSY` while an editor, colours, brackets,
  indentation, decorations or anything else that was made for it is alive. It said `BLK_OK`, and the next call read memory
  that was given back. The rest of the objects stop the program with a message if something still uses them: colours, brackets,
  growing and languages of an editor; what a view shows; the picks of the proposals; the view of the sticky lines.
- **Breaks the API**: what this version does not know is `BLK_UNSUPPORTED`, and not `BLK_INVALID`: a struct of a newer
  version, a command, a flag or a value that is not here, a `reserved` that is not zero, and a grammar for another version. An
  app that tries something and goes on without it if it is not there compares with `BLK_UNSUPPORTED`. `BLK_INVALID` is only a
  mistake of the app now.
- `BLK_DO_ADD_PREVIOUS_MATCH` and `BLK_DO_MOVE_PREVIOUS_MATCH` with only whole words do not take the start of a word that the
  selection cuts.
- The commands of the occurrences search what find has now, when it has the focus. After a first one they went on with the text
  that it had before, and what was typed went over other words.
- Adding and moving to a match answer `BLK_UNSUPPORTED` when find has the focus and a regular expression as `x.y`, as selecting
  all of them did. They looked for it as if it was a text. One without special letters is still the same as its text.
- `BLK_FINDING_SELECT_ALL` never selects more than `selections_max`. If the selection was already a match, there was one more.
- `missing_bytes` and `undo_forgotten` of `blk_finding_state` are zero when a box opens over another editor, and `left_out` is
  zero after selecting all of no matches, or when an edit stops it. They were the ones of the time before.
- New word separators in the memory of the ones before are seen by the box of find and by the marks of the selection. In the
  middle of `BLK_FINDING_REPLACE_ALL`, some matches were replaced with the old ones and others with the new ones.
- An editor that becomes read only in the middle of `BLK_FINDING_REPLACE_ALL` gets its text back, and the result is `BLK_BUSY`.
  Some of the matches were replaced, and it said `BLK_OK`.
- `BLK_FINDING_REPLACE` in several parts of the text changes nothing out of them. If the first part had no match, it could go to
  one that was in none, and the next one replaced it. With more matches than the limit, so did `BLK_FINDING_NEXT` and
  `BLK_FINDING_PREVIOUS`.
- `BLK_FINDING_REPLACE` with only whole words does not take the end of a longer word when the cursor is inside of it.
- `blk_document_reserve` lets the colours, the brackets and the indentation of the document grow with it, also if the app gave
  their limit. The lines after the old room were plain, and `blk_document_colours_run` said that all was done. An app that
  made them again after reserving, with the folds, takes that out. It asks for memory up to four times now, and not once.
- `blk_document_indents_info_get` says how many lines are known, and whether the others have no room.
- `blk_folds_at_line` gives the fold that starts in a line. With `blk_folds_from` an app had to look also at whether an edit had
  left it without lines to hide.
- `blk_version` is the version of the library that is running, to compare with the new `BLK_VERSION`, and `blk_result_name`
  is the name of a result, for a log. Both are in the stable part.
- What an object has now: `blk_editor_settings_get`, `blk_view_settings_get`, `blk_view_brackets_get`,
  `blk_completion_settings_get`, `blk_folds_settings_get`, `blk_formatting_flags_get`, `blk_signatures_flags_get`,
  `blk_picks_selection_get` and `blk_editor_growing_get`. To change one setting, an app gets them, changes it and gives them
  back. With the new `BLK_VIEW_KEEPS_BREAKS` a view keeps its break letters, which it knows without their text.
- `is_edited` of `blk_editor_answer` says whether the call changed the text, so an app does not compare `content` before and
  after each command.
- `limit_full` of `blk_editor_answer` says which limit refused a command, with `BLK_FULL_LINE`, `BLK_FULL_EDITS` and the
  others, so an app knows which option to make larger, or what to say.
- `blk_editor_command_next` says what an app does after the answer of a command (`BLK_NEXT_COLOURS`, `BLK_NEXT_ROOM`,
  `BLK_NEXT_WIDTHS` or nothing more), and changes the command to what is left of it.
- `blk_editor_edit` writes edits of the app or of a server through an editor: one step of undo, which gives back the cursors
  that there were.
- Arabic and Hebrew: with `bidi_bytes_max` a view orders the letters of its rows as Unicode says, and the clicks, the
  selections, the arrows and the cursor follow them. [The guide](docs/guide/direction.md) says what an app does. Without it
  nothing changes. The boxes of a suggested edit follow them too, with three kinds of their own such as
  `BLK_BOX_TEXT_FROM_RIGHT`.
- The package for the web has it too: an editor that is opened with `bidi: true` gives `runs` in the rows with such letters,
  and `direction` says to which side the lines go. `examples/web` paints them, and its tabs are as wide as the ones of the
  editor.
- `examples/window` paints Arabic and Hebrew too, in the order that the view says, also in what is selected, found or suggested.
- **New library**, unstable: `blinky_together`, for several people in one document. It joins what they write, whatever comes
  late or in another order, with undo of only one's own and the cursors of the others. `docs/guide/together.md` shows it. The
  core has the door that it uses: `blk_document_author_set` and `BLK_COMMAND_OF_OTHERS`.
- **New library**, unstable: `blinky_large`, for files larger than memory. It keeps an ordinary document over a window of the
  file, and it edits, undoes, saves, finds, replaces and deletes in all of it, with places of 64 bits. A log may grow while
  it is open. `docs/guide/large.md` shows it, with what is only of the window, and `examples/large.c` uses it in a terminal.
- LSP: `blk_lsp_ask_named` and `blk_lsp_tell_named` are for what a server has of its own, as going from a `.c` to its `.h`
  with clangd. With `BLK_LSP_GIVES_NAMED` in the new `flags` of `blk_lsp_options`, what a server asks with a name that the
  protocol does not have comes to the app.
- `BLK_DOCUMENT_REFUSES_UNDO`, with `BLK_UNSTABLE`: a document whose undo and redo do nothing, in its editors too, for an app
  that has an undo of its own.
- `blk_next_edit_show` says how to paint an edit that a source suggests away from the cursor, with the rules of Monaco: its
  letters in the row, word by word, under the old lines or beside them, and in a small window if it is out of the screen.
  `blk_next_edit_key` says whether Tab goes there or accepts, `blk_next_edit_reject` is Escape, and `blk_next_edit_end_get`
  tells how each one ended. All of it is under `BLK_UNSTABLE`. `blk_next_edit_set` refuses the `id` UINT32_MAX, as the header
  said.
- Vim: `ci(`, `di{`, `va[` and the other objects of brackets work from inside of a string, as in `foo("a b")`, and so do `ds)`
  and `cs)`. They changed the next brackets of the text, or nothing.
- Vim: `vi(` and the others select nothing if the pair is empty, as in Vim. They selected both brackets, so `vi(d` in `main()`
  deleted them.
- Vim: `it` and `at` see that a `<` or a `>` in the value of an attribute is a letter of it, as in `<b @click="() => go()">`,
  and that `<P>` and `</p>` are a pair. They ended the tag in the middle of the value.
- **Faster**: in Vim, `:g/x/d A` and `:g/x/norm "Add`, which moved all of the register for each line. 100,000 lines took
  more than 40 s, and now 1 to 3 s.
- **Faster**: in Vim, `:g/x/m$` and `:g/x/co$`, which looked at all the lines that were left for each one. 100,000 lines took
  more than 40 s with `m$`, and now 1.2 s.
- **Faster**: in Vim, `it` and `at`, which read the text from its start. They read some lines around the cursor if that is
  enough. `:g/^/norm dat` in 20,000 lines took 16 s, and now 0.6 s.
- Vim: a `:g` or a `:v` inside of another one works on the line of that one, as in `:g/foo/v/bar/d`. It was always E147, which
  is now only for one with a range. Undo after a `:g` with commands between `|` goes back to where the cursor was.
- Vim: `""dd` and `""x` write the register `0` and not `-`, as in Vim, which takes `""` for the register of yanks.
- Vim: a line that `:g/…/j` joined to an empty one is not looked at again. `:g/$/j` joined other lines.
- Vim: after `:.,$<` the next insert starts in the first column if one of the lines that moved is empty.
- Vim: `gn` finds a match without letters in an empty first line, as with `/^`, and `vgn` ends on the line break that it takes.
- **Vim**: a mapping that leaves the line of `:` open, as `nnoremap <F2> :%s/`, waits for the rest of it. An Enter was added to
  any line without one, so a mapping to rename a word deleted it in all of the file. Now it is only for a name alone, as `:w`.
- **Vim**: `:g/x/norm I# ` types the blank at the end too, and `:g/x/s/$/ ` writes it. `:g` and `:v` cut the blanks of their command.
- **Vim**: `99999@a` runs a macro until one of its commands fails, as to change all of the lines. A count whose keys did not
  fit at once in `keys_max` was refused. The same for `@:`. A macro that never fails ends after a million keys, with E169.
- **Vim**: the blanks at the end of a mapping are keys, as in `:inoremap ,f function `, also before a `|`. They were left out,
  and nothing said it. An app that gives lines of `:map` with blanks after them has to take them out. `:set cms=//%s\ ` ends
  in a blank too, and not in a backslash.
- **Vim**: `q` or Escape in the question of `:%s/old/new/gc` leaves the cursor at the match that was asked, and so does a last
  answer of `n`. It went back to where the command was typed if nothing had been changed.
- Vim: `9b` goes up to an empty first line, as in Vim. It did not move.
- Vim: `3&` takes three lines, as `:.,.+2s`. The count was of nothing.
- Vim: the register `.` keeps what was typed before an arrow if nothing is written after it.
- Vim: `r<CR>` sets the marks `[` and `]`.
- Vim, with `BLK_VIM_CLOSES_PAIRS`: a text that comes from a register, or from `blk_vim_text`, closes no pair, also when `.`,
  a count, CTRL-A or a macro writes it again. CTRL-R `"` of a block left one `}` more after it. In the register `.` that a call
  reads, such a text is between U+0080 `PS` and U+0080 `PE`.
- Vim: `` `] `` and the cursor after `]p`, `gp`, CTRL-R CTRL-P and the others that change the indentation are at the end of what
  was put. They were as many letters away as the indentation had changed, so what was typed next went in the middle of it. A
  last line that is empty or has only blanks gets its indentation together with the blanks after it, as in Vim.
- Vim: `".p`, `".P` and the others that put type the last insert again, as Vim does, so a Backspace, CTRL-W or CTRL-T in it
  does its work. They wrote those keys in the text, as U+0080 and two letters or as a control letter.
- Vim: in a pattern, `\<` and `\>` are also between two letters of different scripts, as in `変数foo`, where `w` stops too. `*`
  did not find the word under the cursor there, and `:%s/\<foo\>/bar/g` left it out.
- Vim: `J`, `gJ` and `:j` leave out the `//` or the `*` of a line when the one before ends in a comment too, as Neovim does
  from the start. The mark is the one of `'commentstring'`, and without one nothing changes.
- Vim: a command of `blk_vim_command_define` takes only what its flags say. Lines, a `!` or a text that they do not have are
  E481, E477 and E488, and no request comes. An app whose command takes a name or lines adds `BLK_VIM_COMMAND_ARGUMENTS` or
  `BLK_VIM_COMMAND_RANGE`.
- Vim: without wrapping, no key reads the letters that are out of the screen. With 100 rows of 4,000 letters, `l` takes a
  seventh of what it did.
- Vim: `]p`, `[p`, `]P` and `[P` over a selection take its place, as `p` does. They put the text beside it and stayed in
  Visual mode. `gP` over one writes the registers, and puts lines over a block and not under it, as in Neovim.
- Vim: with `'expandtab'`, `r<Tab>` writes spaces, and so does CTRL-R with the tabs of any register. It did only with `"`.
- Vim: CTRL-A over `07` gives `08` and not `010`, as in Neovim: `octal` is not in `'nrformats'` from the start. An app that
  wants it types `:set nrformats+=octal`.
- Vim: what a capital letter adds to a register with a block goes in new rows, and a block that is added to letters leaves
  them as letters, also with `blk_vim_register_set`. A block that comes back from the clipboard is as wide as it was. `d`
  over nothing leaves the registers, and an indentation that nobody typed goes away also after CTRL-R CTRL-O.
- Vim, as in Neovim: an operator with `%` from an `#if` to its `#endif` takes the lines whole; `[[:lower:]]` and
  `[[:upper:]]` find letters with accents; `:/x/+9` stops at the end of the text; `:sort nx` is E474; `j` after `2g$` stays
  at the end; `:d`, `:>`, `:<`, `:p` and `:nu` leave the place where they were typed for two backquotes, and a number alone
  as `:2` does not; `<S-Up>` and `<S-Down>` go a page; and a search back that finds nothing with `'nowrapscan'` is E384.
- `blk_view_widths_set` changes nothing if one letter is wrong or if there is no room for all of them. The ones before it had
  their width.
- A suggested edit (`blk_next_edit_set`) takes some 22 ms at most, and not 90. In exchange, one where 100 lines change is
  one piece and not 201. One of 200 lines was refused, and now it is seen.
- An edit no longer loses a fold made by hand when it leaves the folds out of order, and growing the selection always has the
  letter of the cursor. Monaco does both.
- Web: `tabSize` is of the document, as in Monaco, and changing it in one editor changes it in the others. Each one had its
  own, but the guides and the folds of all had the last one.
- Web: `findDo` after an edit waits for a new search, as it did while one goes on, or says `busy`. With no match before the
  edit, `replaceAll` and `selectAll` said `ok` and did nothing.
- Web: setting `newline` throws if it cannot be changed now, as while all is replaced. `text` throws if it starts inside of a
  letter, as it did if it ends there.
- Web: an editor that does not open leaves the tab size of the others as it was, and a wrong option of `viewSettings` leaves
  `letterWidth` as it was.
- **Breaks the API** of the package for the web: `settings()` and `viewSettings()` give the options as `setSettings` and
  `setViewSettings` take them. They gave the fields of the C struct, such as `flags`, `units` and `narrow`. To move: read
  `letterWidth` for `narrow`, and the name of each option for its bit of `flags`.
- Web: `open` and every other text take an `ArrayBuffer` too, and what is not a text is `invalid`. Both stopped the module.
- Web: marks with a `look` of their own cost the same each, however many names there are. The names stay until the module goes.
- A double click beside a quote of a comment, or of a text without colours, selects a word. Monaco selects up to the last
  quote of the line or of the comment.
- Completion: when the one to put instead of another did not fit, after an undo of the person, the next one could stop the app.
- Vim: `gj`, `g$`, CTRL-D and the others that go by rows could stop the app if the width of some letter was missing.
- Vim: `[\da]` and `[\o8]` are a backslash and two letters, as in Vim, and not an error.
- Vim: a `\zs` or a `\ze` inside of `\@<=`, `\@=`, `\@<!` or `\@!`, or before a `\&`, cuts nothing. A match could start
  before the place where it was looked for, and then `blk_vim_matches`, `:s///g` and `:s///n` did not end, or an assertion stopped
  the app.
- Vim: `insert_bytes_max` is 16 at least. With less than 4, `r` with a letter of several bytes stopped the app.
- Vim: a block that the app gives with `\r\n` as ends of line had two blanks more in each line when it was put.
- Undo of a very large step while the app saves needs one `blk_document_reserve` of `missing_bytes`. It could be refused again
  with a larger number.
- LSP: the problems and the edits of a server that does not want the changes of a text are not `is_old` for good after the first
  key. They are until the file is saved, or its text is the saved one again.
- A row with more pieces than fit no longer has all the letters that are left in a piece with `BLK_PIECE_BEFORE`,
  `BLK_PIECE_AFTER` or `BLK_PIECE_WIDTH`, which an app does not paint.
- A line below or above with thousands of cursors in one long line asks once what Enter does there: 20 ms and not 1.6 seconds for
  4,000 cursors.
- tree-sitter: a short text that is wrong in a way that never ends, as `return(<a /b} c={d}>e ` in TSX, takes less than 0.1
  seconds of its thread and not some, and once it is corrected it has colours again. It had none until the app asked.
- LSP: `experimental_json` of `blk_lsp_start` says to a server which of its own messages the app knows. rust-analyzer only tells
  whether it is still loading the project to an app that says so.
- LSP: with `BLK_LSP_GIVES_NAMED` what a server tells with a name that starts with `$/`, as `$/typescriptVersion`, comes too.
- LSP: the answer to a request that was cancelled says nothing also if the server writes its number as a text. It came as
  `BLK_LSP_SKIPPED`.
- LSP: if a cell of `blk_lsp_notebook_changed` or `blk_lsp_notebook_open` is refused, the ones before it that were coming
  back stay as they were, and no `number` of `cells` is written.
- Vim: `%`, and `:sort`, `:g` and `:v` without a range, leave out the empty line after the last line break, as Vim does with
  a file. `:sort` put an empty line at the start, `:%s/^/# /` wrote one more `# `, and `:g/^$/d`, `:%j` and `:%s/\n/,/` took
  the last line break away. For the lines of before, write `:1,$sort`.
- Vim: `:normal` with a range goes over the numbers of the lines, as in Vim, and not over the lines that were there at the
  start. `:%normal J` joins the lines by pairs. For each line of the start there is `:g/^/normal`.
- Vim: Escape in the question of `:s///c` left the cursor after the last letter of its line when the match was a line break.
- Vim: `gU:1,2t$` and any other operator whose motion is a line that writes ask for room before the line. When the operator
  had none, what the line wrote stayed, and the app was not asked to reserve.
- Vim: `a{` and `i{` after 40,000 blanks in one line take 3 ms and not 2 seconds.
- Vim: in a line of more than 64 KiB, `gj`, `gk`, `g0`, `gm` and `g$` went some rows away the first time, or ended the app.
- Vim: when the app answers that it has no more room, it is not asked again by the same command. An insert with a count asked
  once for each line that was left.
- Vim: a text that got shorter from another window or from the app, while `:s///gc` asked about a match and had already
  changed one, ended the app if the range did not start in the first line.
- Vim: `:s/,\zs/ /g` left out a match that started where the one before ended, so `a,,,b` got two blanks and not three. The
  count of `:s///gn` was wrong too, and `c` did not ask about those places.
- Vim: a macro that was recorded with a put from the clipboard put it twice when it ran. With `clipboard=unnamedplus` that
  was each `p` of it.
- Vim: `u` after a mapping or a macro takes back all that it did, as in Vim, and not only its last change. `5@a` is one step
  too. An app counts fewer steps of undo than before for them. After `:normal gUU` in an empty line and something else, `u`
  does not take back the command before it any more.
- Vim: `.` after `I` or `A` over letters or lines writes in an area as large, and not where the insert of before ended:
  `viwA)<Esc>w.` closes the second word too. A count before that `.` does not repeat the text any more.
- Vim: `:set tabstop=8` sends `BLK_VIM_EVENT_OPTION`, as the other options that an app draws, and the header has the list of
  them. Without it the keys counted columns that nobody saw. An app gives the size to `blk_editor_settings_set`.
- The examples do what `:set ts=8` says, and the one of the terminal `:set nowrap` too. They say which options they have not.
- Vim: a text of `blk_vim_text` with tabs, line breaks or control letters is the same again after a count, in a macro and
  with CTRL-A. `2i` and two lines indented the second copy twice, and a CTRL-V and digits stopped the program. A put of
  the register `".` does not write the CTRL-V that is before those letters.
- Vim: a mark goes away with its line, and then it says E20, as in Neovim. It went to the next line, so `:'a,'bd` after `dd`
  took away lines that nobody had marked. Undo gives the marks of the last 32 steps back where they were, and one that
  is in a line that undo takes away goes with it. `''` after its line was deleted says E20 too.
- Vim: `p` over letters of several lines also wrote its text in lines below that nobody had selected, as many as the area had
  after its first one. Only a block has a text for each row.
- Vim: `@a`, `@@`, `@:`, `q` and CTRL-W are keys of Visual mode too. A macro did nothing there, a `q` did not end the one
  that was recorded, and `V<C-w>x` deleted the lines.
- Vim: after `<C-v>$`, each motion that has a column of its own gives the block its columns back, as `h` did: a search, `g0`,
  a mark or a text object. The block went on to the end of each line, and `d` deleted too much.
- Vim: after `A` and CTRL-O, a command that goes to another line keeps the column of after the last letter, as in Vim: `j`,
  `dd`, `yk`, `:t.` or a second CTRL-O. The typed text went in one letter too early.
- Vim: CTRL-D near the end of the text moves the cursor half of the window, as in Vim, and not only the rows that the window
  can still scroll. CTRL-D and CTRL-U go back to the same line there.
- Vim: an insert or a change of a block ends as in Vim after any key. With an arrow or `<Del>` the other lines get all that
  the first one has, and with a line break nothing. They kept what was typed before that key.
- Vim: in Normal and Visual mode `<S-Left>`, `<S-Right>`, `<C-Left>`, `<C-Right>`, `<C-Home>`, `<C-End>` and the other cursor
  keys with Shift or Control are the motions of Vim. They did nothing, and an app could take them.
- Vim: a delete, a change or a yank to `".`, `":` or `"/`, which are only read, takes nothing. `:d /` is E488.
- Vim: `1:` writes `.` in the line, so `1:j` joins two lines. A register typed before `.` is for the change that it repeats,
  if that one had none.
- Vim: a count before `.` works after `<Del>`.
- Vim: `x`, `o` or `u` after the digits of a code of CTRL-V, as in `<C-v>u3b1x`, no longer writes `ÿ`.
- Vim: `qA` over a register of lines adds the keys to its last line, and not in one more.
- The guide has a page about what an editor shows while somebody types: signatures, suggestions, the other places of a word,
  and a formatter.
- A frame with thousands of cursors on the screen looks only at the ones of each row, and `:sort /pattern/` looks for each
  match once: with one match at the end of 40,000 lines it took two seconds.
- Code of shell keeps its colours after `\'`, `\"`, a here document or quotes inside of `$( )`, and so does Python
  after `f"""` of several lines. There, as in Monaco, everything below was a string, its brackets had no pairs and
  Enter did not indent. The same with MySQL, PostgreSQL, Redis, Swift, C, C++, JavaScript and TypeScript in fewer
  places. `docs/DIVERGENCES.md` has each one.
- In shell, a line `end` does not close `<<END`, a word such as `EOF.1` closes its document, `[1<<2]` opens none, and `$(case
  $1 in a) … esac)` ends at its last `)`. After any of them the rest of a script was a string. `IF` has no colour, as it is no
  word of the shell.
- In Markdown, `node <18` or `we <3 you` opens no tag any more. All the lines below lost their colours, and the command
  that comments a line wrote `<!-- -->` in a block of shell. A tag that stays open ends with its paragraph.
- In shell, the word `case` in a command inside of `$( )`, as in `"$(grep case file in dir)"`, does not turn what is below into a
  string, and neither does an `esac` that is only a word. A `case` whose `in` is in the next line is known there.
- In Perl, `s/a/b/;` does not take the colours of the next line away, and neither do `1 << 2`, `'\\'` or `$h{y}`. In PHP the lines
  of a `<<<EOT` text are a string, and an apostrophe in them opens nothing.
- In Perl, `1<<BITS`, `(1)<<BITS` and `$a[1]<<BITS` move bits, and what is below them is not a string.
- The blocks `bash`, `tsx`, `jsx`, `golang`, `docker` and others of Markdown have the colours and the comments of
  their language. A script with `#!/bin/bash`, a `.bashrc`, a `Containerfile` and a `.pyi` have a language too.
- The commands that comment a line work in a Dockerfile, in Julia, in Tcl and in Liquid. In FreeMarker they write
  `<#-- -->` and not `<-- -->`, and in Visual Basic there is no `/* */`.
- An anchor of a text of more than 2 GB could stay out of the text, after removing another one, the text where that one was,
  and then writing gigabytes before it.
- `blk_document_create` answers `BLK_LIMIT_REACHED` for a text that cannot fit without reading it, and before it asks for
  memory. A size out of any limit ended the app, and so did `blk_editor_create` without `allocate`: it is `BLK_INVALID`.
- `blk_document_newline_set` that goes on with a step of `undo_steps_max` edits is `BLK_LIMIT_REACHED`, as the header says.
  It ended the app.
- A step of undo made of more commands than `edits_max` could be refused by undo until the app reserved memory, in a document that was almost full. The command that does not leave room for it is refused now.
- A command that is refused with `BLK_LIMIT_REACHED` could have forgotten old steps of undo, when its own step had more than `edits_max` edits. It forgets nothing.
- Replacing all in the box of find asks for a third of the memory that it asked for: 111 MB and not 295 MB for 60,000 matches.
- `blk_document_edit_room` promised room next to a snapshot, and then some of the edits could be refused: it did not count the copies of what the snapshot reads.
- Edits that go on with a long step of undo are fast also after something was undone: 8,000 of them took 1.3 seconds, and take 16 ms.
- Holding Delete makes one record of undo longer, as Backspace does, and not one more for each letter. With 500 cursors a document had no room for the 16th letter, and with 1,000 the undo lost its first letters.
- Thousands of cursors on blank lines are fast in a language with rules of indentation: Tab with 8,000 of them in a Ruby file took a minute or more, and takes 0.1 seconds. It is the same for the letter that ends `end`, Enter, and inserting a line.
- Two threads that find an error at the same time call the handler of `blk_failure_handler_set` once, and not twice.
- To find a text without looking at its case is up to three times faster. To guess the indentation of a file, and to write a file that was edited much, take a third of the time or less.
- Down, "add a cursor below" and Tab with thousands of cursors in one long line take milliseconds. With 1,000 cursors in a
  line of 90 KB of a view, Down took 2.6 seconds and takes 16 milliseconds.
- `blk_suggestions_set` with `BLK_SUGGESTIONS_KEEP` no longer needs room for the text of the one that is kept twice, and one
  that is twice in the list needs no room.
- After restoring the proposals that were accepted, accepting one too long to be remembered no longer selects another one.
- Shift+Alt+Click after replacing all the matches of `^` with nothing, with several cursors, ended the app.
- After `BLK_OK` of `blk_document_edit_room`, the last of the edits that it promised is no longer refused in a document that
  is nearly full.
- Undo of a long step in a document that is nearly full no longer ends the app, if the step first took long texts out and
  then wrote and deleted short ones. An edit of such a step may be `BLK_LIMIT_REACHED` before, with `missing_bytes`.
- In Vim, the keys that go by rows of the screen (`gj`, CTRL-D, CTRL-F and the others) go to the right line when the text
  wraps and not all of it is measured, as after `:%s` or in a macro. They ended the program or went somewhere else, and with
  the last lines hidden `:%s` never came back. With `'scrolloff'`, the first lines of a text may be hidden too.
- In Vim, a click or another selection of the app in the middle of `3ihello` ends its count, as in Vim, and Escape does not
  write the text again somewhere else. And an edit of the app while a `:` line is open leaves the cursor on a letter.
- In Vim, `.` after `r`, CTRL-A, CTRL-X or `p` of a visual area does it over an area of the same size, and not over one
  letter. A count before that `.` is left out. And `u` after `p` over an area goes to where the area starts.
- In Vim, `gq` and `gw` ask for `format` with their lines, CTRL-G `u` ends a step of undo in an insert, `r` takes a letter made
  with CTRL-V, and `!` opens its line. What is not there, as `g@`, `zf` and CTRL-K, takes all of its keys: the rest of them
  was done as another command, and `gqip` wrote a `p` in the text. An app hears CTRL-G and CTRL-K in an insert no more.
- In Vim, `p` over the last lines of a text, as `yyGVp`, puts the text there and not before the line above.
- In Vim, a mark in the first column goes down with its line when `O`, `P`, `:t` or `:m` write lines over it, and so do the
  jumps and `gv`. And `gv` after `p` over an area selects what was put, as in Vim.
- In Vim, `j`, `k`, `G`, `1v` and `.` from a letter of two columns, as one of Japanese, go by its first column, as in Vim. They
  went one letter too far.
- In Vim, a block that was taken with `$` is put with the blanks that Vim puts in short lines, the cursor after `>` of a block
  stays in its column, and `O`, `o`, `I`, `A` and `.` of a block follow Vim in short lines, in tabs and in letters of two
  columns. `gv` after `r` selects the area again, and `[` and `]` after `J`, after `r` and in a block are where Vim has them.
- In Vim, Tab, Backspace, Enter and CTRL-T of an insert follow Vim with `'softtabstop'`, in Replace mode and in a block: two
  Tabs over text give back all that they took, a second Tab in a block no longer leaves out the other lines, and Backspace
  after typed spaces takes one. CTRL-U takes all of an indentation, `2o` leaves no blanks in its lines, and `.` after `gi`
  inserts where the cursor is.
- In Vim, a line of a closed fold in the range of a command of `:` is all of the fold, as in `:3d`, `:3,5s/a/b/` or `:3w`.
  The app gets those lines in the event too. The commands that the app defines have it when the range has two addresses.
- In Vim, `:%s/\n\+/x/g` puts one text for the empty lines at the end, and not two. `:ka` is `:k a`, `v2is` from an empty
  line and the column of `j` after an undo of nothing are as in Vim, and `:s` with a letter as its sign says E146.
- In Vim, `.` after `:normal! Ax`, or after an insert that the app ended with `blk_vim_escape`, ends its insert. It stayed in
  Insert mode, and the next keys were written. `.` after a CTRL-A that found no number is that CTRL-A.
- In Vim, `p` and `P` over the only line before an empty last one, as `yyVp`, leave that empty line, and `"_P` over lines
  leaves an empty one.
- In Vim, a register between two counts multiplies them: `2"a3x` is six letters, and not 23.
- In Vim, `#` over a `?` finds it. `C` in an empty line empties its register, `cc` in a text without letters fills it, and
  `"_y` changes no mark and gives no `BLK_VIM_EVENT_YANK`.
- In Vim, `j` and `k` after a word motion, a search or a mark that failed go by the column of the cursor.
- In Vim, `gM` goes to the middle of the line, and `3g$` with less rows goes to the last one.
- In Vim, `:/a//b/`, `:0;/a/` and `:2/a/` are addresses, `:5,2` alone goes to line 2, and `:2,2j` moves the cursor to its
  line.
- In Vim, `\_s`, `\_.` and the other classes with a line break take the end of the last line, as `\n` does, and `[^a\n]`
  does not take a line break.
- In Vim, `&`, `:&&` and `:s` alone do not change what `n` looks for, and `:&r` takes the pattern of the last search.
- In Vim, `:&` after a `:g` looks for the pattern of the `:g`, and `''` after a jump that did not move is still the place of
  before. `[`, `]`, `.` and `<` are where Vim has them after CTRL-A, `:t`, `p` with a count, `~` and `V`, `gv` after `D` or
  `Y` of an area has its mode, and `j` after `:>` keeps its column.
- `blinky_terminal` builds and passes its tests on macOS too, with the compiler of Xcode and with the one of LLVM.
- The terminal example no longer ends with a crash after a file of no language, nor paints out of a window of one or two
  columns. A file at the root of the disk gives its server the right address.
- The terminal example replaces all the matches however many they are, and says it when it cannot. With 10,000 of them in
  58 KB nothing was replaced, without a word. It also accepts a proposal that needs more room than the document has, and
  says how many matches got no cursor.
- The terminal example goes on with the indentation of each file, and starts with tabs in a new Makefile or a new file of Go.
  It always wrote four blanks, and a Makefile did not run any more.
- In the terminal example, a letter of several bytes as `é` goes in at once, and it waited 30 ms. A language server that
  stops reading is taken as lost, and the example no longer uses a whole processor until it ends.
- The terminal example draws every row again after a change of size, also if the size is the one of before when it looks.
  What the terminal had cut stayed cut.
- In the terminal example the wheel with Shift, Alt or Ctrl moves the screen. It was a click, which could select the text up to
  the mouse, and the next letter took it away.
- F1 to F5 write no letter in the terminal example in the text console of Linux, and F3 goes to the next match there.
- In the terminal example with `--vim`, a command that it does not have says so and does nothing: `:qa!`, `:e!`, `:help` and
  `:bn` saved the file and quit. `:wa`, `:up`, `:qa`, `:wqa` and `:xa` do what they say. A name after `:w`, or only some of
  the lines, writes nothing: it went over the file that is open. In the window, `:2,3w` is refused too.
- In the terminal example, a click on the arrow of a fold that moves before it lets go selects nothing. It selected all the
  text up to the cursor, and the next letter took it away. The same from the last line.
- A language server that talks without a pause does not keep the keys waiting any more, in the terminal example and in the
  window, and quitting gives it a second as to any other one. A key could wait two seconds, and quitting took some more.
- In the terminal example, "Line 42 of …/detail/header.h" says where a name is defined, and a long path lost its end and the
  line. With `--vim`, only a `!` saves over what another program wrote; Escape that comes together with `O` or `[` is
  Escape; a paste ends Visual mode and what waited for a key; Shift+Tab goes back in a snippet; and the last line says where
  the cursor is after a proposal.
- On a full disk, saving takes nothing away from a file that no other one can replace, as one with two names, in the example of
  the terminal and in the window. It was cut first, and the end of the old text was in no place. The window does not say then
  that somebody else wrote the file.
- In Linux, saving in the example of the terminal or in the window keeps the access list of a file and its other attributes.
  The people in the list could not open it any more, and its group could write it.
- In the window, going to another file while a paste waits for a slow clipboard does not end the program with the keys of Vim,
  and with the usual ones the text does not go to the other file.
- The window has the font that the computer gives for `monospace`. It asked for JetBrains Mono, and without it the text had
  letters of different widths, with the cursor and the clicks in other places.
- In the window, a text that was not saved and that a window reads again is of no other window until it ends. Two of them could
  take the same one, and the older one could write over what the newer one kept.
- In the window, a language server helps with files of up to 64 MB, and not of 4. A longer one says so, and so does a file
  that is opened after its server ended. Both had no help and said nothing.
- In the window, a format, a rename or a fix has no fixed limit of 16,384 edits. If a file has no room for all of them, the
  line below says so.
- In Zig, the module `blinky_all` has all the headers together. With more than one of the other modules, the document of
  `blinky` was not the one that `blinky_vim` and `blinky_lsp` take.
- The terminal example asks before it saves over what another program wrote in the file. It said only "Saved".
- One byte that is not UTF-8 does not take away what was written with it in the terminal example: it is left out, and the last
  line says it. A paste with one is refused with a message, a letter may come in two parts over a slow network, and Alt takes
  a whole letter.
- A long path hides nothing in the last line of the terminal example: it is cut at its start, and "Not saved" and "Cannot
  save" have their room first. It is so in the line of find too.
- A row of the terminal example that takes the whole width shows its last letter. It was cleared after it was written.
- The terminal example writes nothing that the terminal would obey: a control character in the name of a file, in what a
  language server says or in the text, also from U+0080 to U+009F, is a `?`. A tab in what Alt+H says is a blank.
- Saving in the terminal example touches no other file: it always wrote in `FILE.blinky-save` first, also if somebody had one,
  or a link with that name. A file with two names keeps both, its owner stays, and one that can be written is saved also in a
  folder that cannot, or if it is mounted.
- The terminal example says a colour once for all the letters that have it, so it writes between a third and a sixth of what it
  wrote for each key.
- In Vim, a delete and a change write the clipboard too, with `"+d` and with `clipboard=unnamedplus` or `unnamed`, so `ddp`
  and `xp` work with that option. With both words in it, the two clipboards are written. The request has the text that the
  register has when `blk_vim_event_next` takes it: a copy may be as large as a register and not only of 64 KB, and only the
  last one waits for each clipboard. `blk_vim_register_set` with `"` writes the register `0`, as `setreg`. It answered
  `BLK_OK` and wrote nothing.
- In Vim, adding to a register with a capital letter needs room only for what is added, and a delete that has no room changes
  no register.
- In Vim, `v` before a motion of lines, as in `dv+`, `cvj` and `>vj`, stops at the end of the line before, or takes whole
  lines if it starts one. It took a line break too many. And `dv)` at the end of the text leaves its last letter.
- In Vim, the lines of a block have one `'shiftwidth'` more also when `:set ts=4 sw=4` and the settings of the editor are not
  the same, and with `ts=8 sw=4`. They had two.
- In Vim with a view, what is folded, or hidden with `blk_view_lines_hide`, is one line: `j` and `k` go over it, and `dd`,
  `yy`, `>>`, `V`, `gcc` and the other operators by lines take all of it. `o` and `p` go after it, and `O` and `P` before.
  `j` went inside, and `dd` deleted the first line of a function and left the rest.
- In Vim, `it` and `at` need room only for the tags that are open, and not 17 times the size of the text. They were refused
  over 15 MB, or over 987 KB with a `work_bytes_max` of 16 MiB.
- In Vim, the count is not lost in `3o<Esc>`, nor in `3I` and `3A` over an area, nor before `v`, `V` and CTRL-V: `3Vd`
  deletes three lines, and after an area `1v` and `2V` select one or two times its size. `.` counts the letters of an
  area in columns, and not in bytes.
- In Vim, `r` and Enter over a block cuts each line once, and not once for each column. After `r` and Enter over letters,
  and after a `J` that has no line to join, the cursor is on a letter and not after the last one.
- In Vim, a count larger than the sentences or the tags that there are is a mistake, and changes nothing: `9d)` and `d3it`
  deleted what there was. `99999999dis` took some minutes, and now some milliseconds. A second `it` takes the tags too.
- In Vim, `c` over a block writes in the empty lines too, `/two/;/T` goes on with a second search, `4zz` keeps the column
  and is a jump, `:` and `/` take the number of a letter after CTRL-V, and after `"Add` the next `p` puts the register `a`.
- In Vim, a block of the clipboard or of `blk_vim_register_set` is put with blanks up to its widest line, as one of `y`.
- In Vim, an operator whose motion is a line of `:` that changes the text, as `g@:sort`, does not leave the cursor after
  the last letter.
- In Vim, `}`, `{`, `]]`, `[[`, `vip`, `)` and `(` take from 5 to 13 times less in a long text where nothing stops them.
- In Vim, `r` with CTRL-V and Enter, and `r` with Enter over an area, leave the cursor on a letter, and not after the last
  one of its line. In a document with `\r\n` they took the last letter of a line away and wrote nothing.
- In Vim, `.` after an insert with CTRL-O in it ends in Normal mode, writes the count, and still does that insert after a
  second CTRL-O or an arrow before it. It stayed in the insert, so the next command was written in the text.
- In Vim, CTRL-O and a macro in an insert do all the keys of the macro as commands, and then the insert goes on. They were
  written in the text. One that fails ends in Normal mode, as in Vim.
- In Vim, Backspace in Replace mode goes over the indentation of an Enter blank by blank, and then takes the line break out.
  It took all of it at once. And a Tab that writes spaces there takes the place of one letter, and not of one for each.
- In Vim, a second Enter in an insert takes the indentation that nobody typed after away, also with letters after the cursor.
  It left a line of blanks.
- In Vim, a click in another line takes the indentation of a new line that has nothing else away, as a cursor key does. The
  next key does it, and `blk_vim_window_follow` changes no text for a click.
- In Vim, the indentation that CTRL-T gives to a new line goes away if nothing is typed after, also where the line started
  without one.
- In Vim, an operator that waits for a line of `:` with a command of the app, as `d:Go|noh`, starts at its letter also when
  the app changes the text before it answers. It took away from the old column. After several edits at once, which nobody
  can follow, it does nothing.
- In Vim, after CTRL-O at the end of a line, the insert goes on at the end also when the app or another window opens or
  takes out a line above meanwhile. It went on before the last letter.
- `blk_vim_escape` over the question of `:s///c` leaves nothing open. If the next key was `u`, a build with assertions ended
  there.
- `examples/window/` is a whole editor: several files, a list of commands, files and symbols, find and replace, proposals,
  arguments, help, definitions, references, renames, formats, fixes and problems from a server for each language, folds,
  guides and sticky lines, and the keys of Vim. What was not saved is there again the next time. Two of its tests press keys
  and the mouse by chance.
- The window example ends with two language servers, and goes on when one of them ends by itself. It keeps what is not saved
  every few seconds, two windows keep both of their texts, and a file that somebody else wrote is read with its own line ends,
  mark and encoding. A large screen full of numbers or of Chinese is drawn, and `ctrl+p` waits for nobody. A server that
  cannot start is said.
- `blk_editor_typing_start` and `blk_editor_typing_end` go around a text that somebody types and that the app writes by itself,
  so that the proposals, the arguments and the format as one types hear it. `blinky_vim` does it.
- Replacing all in several rounds never writes out of place, and one undo takes all of it back: after an Enter that left
  blanks, with `\r\n` in what it writes, with a snippet open and with linked ranges. With more than one round, the blanks
  of that Enter stay, and the snippet and the linked ranges end.
- Selecting with the mouse while Vim inserts no longer stops the program if the end of the insert takes away blanks at the
  end of the text. Neither does putting a block with nothing in it at the end of a line.
- `BLK_DO_SEQUENCE_CANCEL` and `BLK_DO_SEQUENCE_CONTINUE` end a paste that waits for its tokens also if the editor became
  read-only meanwhile. The cancel left the paste in the text, and the other one left it without its indentation.
- The lines that stay at the top may be asked for just after an edit that joins the first lines of two folds.
- The lines that stay at the top are the starts of their lines also with more than four lines of over 64 KB around. Five
  nested blocks with such first lines ended the app.
- Without wrapping, a screen of long lines has its colours and its decorations also after a scroll to the right. When a
  frame has no room for all of them, each row first loses the ones that are before the screen. And the row of the main
  cursor has all of its letters, up to `row_bytes_max`, so a cursor at the right of a long line is seen.
- A long line counts as many in the limits of lines to colour: `blk_document_colours_run`, `colour_lines` of a view and
  `command_lines` of the colours. It is one more for each 256 bytes. The first frame in the middle of 20 MB of JSON
  with lines of 10,000 bytes takes 21 ms, and it took 450. An app that ran once so many lines as the text has now runs
  until the answer is 1.
- Enter and the rules of the indentation take out the brackets of strings and comments in the lines of a language
  inside of another one, also when only the inner language has that bracket, as `[` in a script of HTML.
- Scrolling over a first block that is lower than a usual row no longer ends the app if it has sticky lines. The line
  of the block goes no higher than the start of everything.
- Changing only the `order` of the looks of the brackets paints again the rows that are on the screen.
- `blk_view_ruler` takes half the time in a text of short lines that were measured: 7 ms with 5,000 problems and a
  search that is in each one of 100,000 lines, and it took 14.
- Asking for boxes, or other places, in five or more lines of over 64 KB with wrapping no longer makes the text higher
  each time.
- A view paints the tokens of a new `blk_given` also if the allocator put it where one that was destroyed was.
- The header says what a scroll past the end does: what was asked is kept, so the screen goes after new text for that
  long. The wheel of the terminal example stops at the end.
- The guides that go across, `BLK_GUIDES_ACROSS`, take a time in line with the length of the row. In a line of 20 KB
  with 4,000 of them it is some milliseconds, and it was more than a second.
- The header says that the editors of one document share its indentation and its brackets only if they have the same
  `tab_size`. One with another size needs its own objects.
- An edit that joins the lines of thousands of blocks, and the undo of a paste with thousands of cursors, no longer go
  over all the folds for each one: 16,000 blocks with 60,000 folds take 0.7 seconds, and they took 13.
- After a command over thousands of lines, a frame no longer waits for the colours of all of them to know their
  brackets: with 16,000 lines it takes 5 ms, and it took 80. It reads up to `colour_lines` of them and says `is_late`,
  and running the colours first leaves nothing to read for the brackets. `blk_view_ruler` does not wait either: 3 ms and not
  64 for 8,000 lines. Its marks of the brackets are right after the first frame that is not late.
- A word typed or deleted with thousands of cursors is undone whole. Its first keys were forgotten, and undo left a text that
  nobody wrote. Now such a key may be `BLK_LIMIT_REACHED` with `missing_bytes`, and it fits after reserving.
- `blk_completion_sources_set` answers `BLK_LIMIT_REACHED` with more than `BLK_COMPLETION_SOURCES_MAX` sources, as the
  header says. It was `BLK_INVALID`.
- The headers say some answers that they left out. The one to look at is `blk_lsp_reply`: with `BLK_LIMIT_REACHED` the server
  still waits, and the app gives the same answer again after `blk_lsp_sent`.
- A file without a language takes the same values in `blk_editor_language_set`, `blk_headings_open` and the options of the
  colours, the brackets and the indentation of a document: `BLK_LANGUAGE_UNKNOWN`, or no `languages` with any number. Each
  one refused some of them with `BLK_INVALID`.
- `blk_editor_find_set`, `blk_document_undo_room` and `blk_vim_window_follow` take any number but zero as a yes, as the
  header says. A 2 was `BLK_INVALID`.
- A command with `BLK_COMMAND_CONTINUES` and `BLK_COMMAND_FORGETS` forgets older steps, and not the start of its own one
  because of its bytes, as after replacing nearly all of the text. Undo left a text that nobody wrote. It may be
  `BLK_LIMIT_REACHED` with `missing_bytes`, also for a key, and it fits after reserving.
- While a snapshot is held, reserving `missing_bytes` once is enough for a large paste. It was refused a second time, with
  another number.
- A step of undo with more edits than `undo_steps_max` no longer loses its start in silence. A command with
  `BLK_COMMAND_CONTINUES` and without `BLK_COMMAND_FORGETS` that would do that is `BLK_LIMIT_REACHED`, with `missing_bytes`
  at zero, and so is `blk_document_newline_set`. In Vim, `:g` and `:normal` over too many lines stop and say it, and `u`
  takes all of it back: after `:g/x/d` over 100,000 lines it gave 34,464 of them.
- With the default options, a key with more than 1,000 cursors keeps the colours of the lines between them. The document has
  0.8 MB more for it, and an app that gives its own `edits_max` should give at least the cursors of a person.
- Enter, a bracket, a quote and both kinds of comments with thousands of cursors in one line take milliseconds, and they
  took seconds.
- `(` with thousands of cursors that are not in the order of the text, the next blank line, and the next part of a word in a
  very long line take no longer than they should: 4,000 cursors at the start of a block of 4,000 lines took 2.4 seconds to
  leave it, and take 3 milliseconds.
- A snippet that closes a pair, as `log(${1:x})`, ended the program when the anchors of the document were nearly all in use.
  It goes in, and then the bracket is only typed again.
- Replacing all in more than one round looks first at how much all of them need. If that does not fit the text never
  changes, and reserving `missing_bytes` once is enough. With 400,000 matches it took seven tries.
- A command that replaces a little in each of many places asks for much less memory, and so do its undo and its redo: a
  word in 100,000 lines asked for 416 MB, and asks for 116. In 800,000 lines it was refused, and now 1,700,000 fit.
- The examples ask Linux for small pages, and the guide says how. With the ones of 2 MB, that many systems give by themselves,
  an empty file with all its objects took 12 MB, and it takes 0.5 MB. An app has to do it in its allocator.
- `blk_editor_new_line_indent` says how many columns of indentation a line has if a line break goes in at a place, by the
  rules of the language. It changes nothing. It is for who writes the line itself, with its own sizes of a tab and of a level.
- In Vim, what is typed in Insert mode can close the pairs of the language, with `BLK_VIM_CLOSES_PAIRS` in the new `flags` of
  `blk_vim_options`: typing what closes goes over it, Backspace between both deletes both, and Enter between brackets opens
  a line for the cursor. The settings of the editor say which pairs, as without Vim. `flags` is where `reserved` was.
- For an app that writes the letters by itself: `blk_editor_pair_typed` says what a letter does with the pairs,
  `blk_editor_pair_deleted` whether Backspace deletes two letters, and `blk_editor_new_block_indent` the two lines that Enter
  writes between brackets. `blk_editor_pair_closed` tells the editor that the app closed one.
- In Vim, Enter, `o` and `O` indent by the rules of the language of the editor, and a bracket that closes goes back to the
  indentation of the line that opened it. `'smartindent'` is on for that, and `:set nosmartindent` turns it off. An editor
  without a language is as before. An app should say to each window the tabs of its file: `setlocal ts=4 sw=0 sts=-1 et`.
- `blk_grammars_of_file` gives only the grammars that a file needs, before any is loaded: its own one, and the ones that go
  inside of it. Loading them takes less than a millisecond for most languages, and all of them took 53. Both examples use it,
  and the one of the terminal opens 3 MB of text in 6 ms, where it took 46.
- The usual limits of `blk_vim_options` are wider: 256 MiB for one command, 64 MiB for the registers, and 1,000,000 rows of a
  block. They were 16 MiB, 4 MiB and 10,000, and `ggdG` over a file of 3 MB was refused. An app on a system that gives all
  the memory at once, and not when it is touched, has to say its own.
- An edit with `BLK_COMMAND_CONTINUES` takes the same however many its step of undo has.
- `blk_document_brackets_tokens_set` says how to find the lines that have other tokens after several edits.
- Undo forgets no older step only to be able to redo the last one.
- Tokens of an app that start out of their line, in the middle of a letter, or after the start of the line for the first
  one, are `BLK_INVALID`, as the header said. Commands believed them, and read out of the line.
- What `blk_decorations_get` gives may always be given back, also with decorations of whole lines around.
- When two folds cross each other, which an edit or a merge may leave, a cursor that was in what is folded goes to a line
  that is seen, and `blk_folds_reveal` opens all that hides it.
- `blk_view_settings_set` with the same settings, or only with another height, does not make the rows of the next frame
  again. So an app that paints some rows more than the ones that are seen can ask for all of them in one frame.
- `blk_view_letters` takes a third of the instructions in code, with widths of the app: 163 for each letter, and it took 498.
- One line without room for its state in the lexer no longer takes the colours of the whole screen away, and the frame
  does not say that it is late for ever: only that line is plain, and `left_out` counts it.
- Enter with more than 1,024 cursors, or a paste of up to 4,096 lines in a longer file, keeps the brackets of the lines
  below. All of them were read again.
- Long lines that had no colours have them: a word of more than 930 letters in reStructuredText, a number of more than 1,010
  digits in Verilog or 2,800 in C++, Go and Lua, and 11,440 letters of a minified file of Less. `docs/DIVERGENCES.md` has the
  shortest lines that still have none.
- `blk_languages_create` refuses a grammar that says how a region opens and not how it closes, or the other way round. Folding
  ended the app.
- A pattern that takes too long in one line leaves it as soon at the end of a long text as at its start. In 40 MB it took 18
  times more calls of `blk_finding_step`.
- Without wrapping, the first rows of a file with lines of some thousand letters no longer leave the ones below without
  letters nor colours: when not everything fits, each row has its part. And those rows are kept, so a frame with nothing
  changed takes 0.1 ms and not up to 26.
- With wrapping and more than four lines of over 64 KB on the screen, `blk_view_reveal` no longer goes on for ever, and
  `blk_view_frame` no longer ends the app.
- In a row that is cut, the frame no longer has the decorations, the selections nor the cursors that are after its last
  letter. They took the room of the ones of the rows below.
- `BLK_VIEW_CUTS_ESCAPED` no longer reads whole lines when nothing wraps: with lines of 1 MB, a page down took more than 30 ms.
- Built by clang and optimized, also from Zig, the library and the modules `blinky_lsp` and `blinky_vim` no longer need
  `bcmp`: only `memcpy`, `memmove`, `memset` and `memcmp`, as the documents say.
- An installed Blinky finds its headers also when `CMAKE_INSTALL_INCLUDEDIR` is not `include`.
- `docs/api-1.0.md` proposes what to change in the API before 1.0.
- `blinky_lsp.h` says that the snapshot of the client may give `BLK_SNAPSHOT_HOLDS_MEMORY`, and that the app then reserves
  `missing_bytes`: waiting does not help. The code of the guide does it, and the terminal example says when it cannot.
- `blk_lsp_lose` after `BLK_LSP_STOPPED` gives no `BLK_LSP_LOST`, and nothing that a server writes then gives an event.
  `blk_lsp_stop_server` works with all the requests in use.
- `blk_lsp_words_get` says that the `contents` of a hover are Markdown also when the server writes them as one string.
- A cell of a notebook that goes out and comes back is taken also when the server ended, when it does not want notebooks any
  more, and when it did not read yet that the cell went. It was `BLK_LIMIT_REACHED`.
- `blk_lsp_words_get` and `blk_lsp_value_json` say how many bytes they need when they answer `BLK_LIMIT_REACHED`. Both
  examples show a description of any size.
- With tree-sitter, a key in a very long line paints only what is near again, and not all the line. In 650 KB of minified
  JavaScript the colours come after some 2 ms, and they took more than 100.
- The header says which steps of `blk_ts_parse_run` take milliseconds, and how many.
- The header says that the tokens for `blk_ts_parse_publish` are created with `BLK_GIVEN_KEEPS_LINES`.
- `blk_ts_parse_create` answers `BLK_INVALID` for a block of 4 GiB less 64 bytes or more. The first run ended the app.
- With tree-sitter, a condition of a query over a capture that repeats, as `(comment)+ @doc`, holds only if it does for each
  one of its nodes. Only the first one was looked at.
- What tree-sitter gets of its block is at a multiple of 16, as what `malloc` gives. It takes 2% more of `block_bytes`.
- With tree-sitter, when `blk_ts_parse_publish` answers `BLK_INVALID`, because too much was written since the text was taken,
  the other parts of that text are not painted any more. The next `blk_ts_parse_run` is `BLK_TS_END`.
- A cell of a notebook that goes and comes back with its address written in another way, as `%61` for `a`, before the
  server knew that it went, keeps the letters that the server has. It was closed by a name that the server did not know, and
  the app ended if the server started to want notebooks meanwhile.
- Language servers: an answer to `shutdown` that nobody can read, or that is too long, ends the server as any other one.
  The client waited for ever, and `blk_lsp_stop_server` said that there was nothing to do.
- `blk_lsp_symbols_get` and `blk_lsp_pattern_has` find nothing in a value of an event of before, as the functions beside
  them. They ended the app.
- `blk_lsp_token_edits_get` gives two edits at the same place in the order that `blk_server_change` wants: first the one
  that only writes. With no room left in `numbers` the one that takes away went before.
- `blk_lsp_value_integer` reads all the whole numbers of 64 bits. The last eight of each side were `BLK_INVALID`.
- A message too long with a list or an object as its `id` no longer makes the question with a number of inside fail.
- Language servers: a text that is longer than `out_bytes_max`, with its escapes, is `BLK_UNSUPPORTED` in
  `blk_lsp_question_ask`, `blk_lsp_document_changed` and `blk_lsp_document_saved`, and so are the cells of a notebook
  that is. They answered `BLK_LIMIT_REACHED`, as if it went later, and it never did. The header says that `out_bytes_max`
  is also the longest text, and each key in one that does not fit takes 0.001 ms: with quotes in 4 MB it took 15.
- A notebook too long for its server goes once the text of a cell is short enough. It waited for something else to be
  sent.
- The terminal example gives its server files of more than 4 MB.
- Language servers: `BLK_LSP_LOST` comes once, as `BLK_LSP_STOPPED`, and then `blk_lsp_read` reads all the bytes and
  answers `BLK_LSP_MORE`. It came in each call for ever, so an app that read until `BLK_LSP_MORE`, as the header and the
  guide say, never went on once its server ended. The guide says what to do then.
- tree-sitter: after an edit, a condition over several nodes, as `((comment)+ @doc (#match? @doc "NOTE"))`, is looked at
  again in all their lines. The ones that were not edited kept their old colour. It only happens with a query that an app
  brings.
- Language servers: `is_old` of a `blk_lsp_file_edit` is 1 if the text changed after the server was asked, also when its
  answer has no versions. A rename in one file went to the wrong letters of another one that somebody was writing in. The
  problems of a text that still waits to be sent are old too.
- Language servers: a whole number may have a point and zeros after it, as `2.0`, and the number of an answer may be a
  text, as `"2"`. Some servers write them so, and their answers were lost without a word: the request waited for ever,
  and the edits and problems were left out.
- tree-sitter: a key with several cursors, a rename, or a replacement in a few places only reads again what is near each
  one, and not all that is between the first and the last. With two cursors in 1 MiB of C the colours come in 2.8 ms, and
  it took 105. It is so for up to 32 places.
- `blk_hint_labels_keep` does not end the app when it is given the room of the labels of before, which is
  `BLK_HINT_ROOM_ANY` in most of them. Only the last hint had a limit.
- tree-sitter: with a query of the app, of two nodes that start in the same place the shorter one has the colour also
  when both are longer than 64 KiB, and in the line of a key. The longer one had it if the query gives it later. The
  queries of Blinky never do.
- tree-sitter: a node that is too long for the pattern of a `#not-match?` does not have its colour any more. Nobody knows
  whether it matches, so the condition does not hold, as with `#match?`.
- LSP: a server that registers a method that the protocol does not have, and takes it back, is told that all went well
  both times. The second time it was told "not possible".
- The terminal example accepts a proposal with all its other edits. With more than 16 it left all of them out without a word.
- The document of each address that a server says is found without comparing it with all the others. To read a rename of
  2,500 files with 256 documents open took hundreds of milliseconds, and takes one or two.
- The numbers `BLK_LSP_*` of the methods stay as they are when the protocol has more.
- A package for a web page: the presets `wasm` and `wasm-fast` leave in `web/` of their folder a module, two files of
  JavaScript and their types. `BLK_WEB_LANGUAGES` says which languages go in. `examples/web/` is an editor made with it
  (ADR 0015).
- `blk_folds_from` finds the first fold of a line also when two of them cross, which a merge may leave as in Monaco. It gave
  zero.
- A guide for who uses the library, in `docs/guide/`. The code of its pages is built and run by a test.
- A command with more edits than `edits_max` of its document, as replacing all, ended the program if what it wrote was long
  and the memory was nearly full. So did undo without room to keep redo.
- `blinky.h` says what it did not: a struct inside of another one has its `size` too, `picks` of the proposals may not be
  NULL, an editor has one set of proposals, when `blk_completion_tick` asks nothing, and what the commands of a composition
  need.
- `blinky_vim`, a library apart with its header `blinky_vim.h`: the keys of Vim over an editor and its view. It passes the
  22,376 cases that Neovim 0.12.5 answered.
- The results of `blinky.h` say when a command that was refused did change the text (`text_done`, `is_open`), and that
  `missing_bytes` is there with `BLK_SNAPSHOT_HOLDS_MEMORY` too.
  When the document has no room for a command, it waits, and the app gets a request with how much to reserve.
  `blinky_terminal --vim` shows how an app uses it.
- `blinky_vim` works in very long lines. Moving, typing and the changes near the cursor read only what they need, so the
  line does not have to fit in `work_bytes_max`. A command that needs all of a line which does not fit there is
  refused with `BLK_LIMIT_REACHED`, and the cursor stays. It ended the program.
- Many edits in one group of undo no longer go over the whole group and the whole text for each one, as with `:g` of Vim
  or a long sequence. `:g/x/s/x/yy/` over 20,000 lines went from 7.5 seconds to 0.2.
- `:g` of Vim over many lines takes a third to a tenth of the time: over 100,000 lines, `:g/x/d` went from 655 ms to 66,
  `:g/x/t.` from 1,444 to 184 and `:g/x/s/x/y/` from 1,288 to 202. These three do up to 1,024 lines with one edit of the
  document, so who listens to it hears of fewer and larger commands. The others gain because each edit of a long step of undo
  no longer counts all of the text and of that step.
- `:s` of Vim over many lines takes about half of the time: over 100,000 lines, `:%s/one/two/` went from 188 ms to 103.
- In Vim, a `:s` or a `:g` whose places filled the room of a command changed the text and said that it was too large. Now
  it says how much it changed.
- `blk_languages_create` with every grammar takes 43 ms and not 67: a pattern that ignores the case went over all the
  letters that have two cases, for each of its sets.
- The terminal example sends only the rows that changed. It sent the whole screen three times for each key.
- What `blk_document_edit_room` and `blk_document_undo_room` accept always fits. An old count of nodes could say yes
  by mistake.
- The stable part of `blinky.h` is compared with the one of the last release, and a change of what was there fails the
  tests.
- `blk_editor_tokens_need` answers about the text as it is, also when some letters of a command went in and were copied
  to the ranges that change together (`blk_editor_link`). It said that there was nothing to do.
- A large edit that was refused with `BLK_SNAPSHOT_HOLDS_MEMORY` has room when the snapshot goes away, also in a small
  document that is almost full.
- `:s` of `blinky_vim` keeps one text for all its matches if they are all the same, and only the text of each one if not.
  `:%s/x/yy/` over 100,000 lines was too large for one command.
- `blk_document_edit_room` and `blk_document_undo_room` say if a command, an undo or a redo would fit, and how much to
  reserve if not. Both are under `BLK_UNSTABLE`.
- `blk_view_info.rows_seen` says how many rows of the screen have text. It takes the place of a `reserved`.
- `blk_pattern` runs a regular expression of JavaScript over a text for the app itself, with its groups, and
  `blk_letter_columns` says how many columns a letter takes. Both are under `BLK_UNSTABLE`.
- The lines of `blk_diff_lines` are a `blk_line_range`, so they cannot go where a `blk_range` of bytes does. All the lines
  of the part under `BLK_UNSTABLE` have 32 bits: also the lines and the units of `blk_reference`, and the line of
  `blk_scan_open`. To move, build again: what keeps one in 64 bits goes on, and one that is given may need a cast (#149).
- Six more commands: `BLK_DO_ADD_LINE_ENDS`, `BLK_DO_ADD_TO_BOTTOM` and `BLK_DO_ADD_TO_TOP` put cursors in other lines,
  `BLK_DO_NEXT_CURSOR` and `BLK_DO_PREVIOUS_CURSOR` make another cursor the main one, and `BLK_DO_LINE_BREAK` is an Enter
  that leaves the cursor before it.
- `blk_view_hit` gives what Monaco gives around the text: the end of the text under its last line, and the start or the end
  of a row when the mouse is dragged out of the screen.
- Showing a place at the end of the text, as the cursor after Ctrl+End, does not make the screen follow the end when more
  text comes. Only a scroll past the end does, as in Monaco.
- After Ctrl+D, a word or a line of the mouse is a selection as any other, also if there is no other occurrence.
- Structs can grow: an app that was built with an older `blinky.h` works with a newer library, from this version on. What
  its struct does not have counts as zero, and nothing after its `size` is read nor written. An app that is newer than the
  library gets `BLK_INVALID` (#147).
- To move: fill `size` before `blk_view_settings_usual` and `blk_completion_settings_usual`, as with any answer. They
  return `BLK_INVALID`, and write nothing, if it is not good; they returned nothing before (#147).
- A `reserved` that is not zero is `BLK_INVALID` also in `blk_server_tokens`, `blk_server_edit`, `blk_server_change`,
  `blk_smaller_question`, `blk_tint`, `blk_lsp_cells_change`, `blk_lsp_answer` and the edits of `blk_formatting_answer`,
  where a flag that is not known is too (#147).
- A `blk_piece` has at most 2 GiB in every function. It was so for the proposals, and not for a command of the editor.
- No call ends the program where it used to: edits of the app that nobody told the editor, limits of any size, ranges
  that a server answers, patterns of files that do not close, and others. Each one has a test.
- Text that does not fit in 32 bits is refused with `BLK_LIMIT_REACHED`, in a paste of a block and in a snippet.
- Accepting a proposal whose other edits fit and whose text does not leaves the text as it was.
- Where a number says yes or no, any number but zero is yes. Some calls answered `BLK_INVALID`.
- The limits of `blk_editor_options` are below 1,073,741,823, `snippet_markers_max` is not 1, and neither is `lines_max` of
  the colours: `BLK_INVALID`. An allocator without its two functions is `BLK_INVALID` too.
- `blk_folds_give` answers `BLK_NOTHING_TO_DO` if folding is off, and `blk_document_newline_set` `BLK_BUSY` if a command
  waits.
- `blk_view_near` gives one range for lines that are together, and only hidden lines cut it.
- A document takes thousands of cursors with its default options: `undo_steps_max` is 65,536, and was 1,000, and
  `edits_max` is 1,000, and was 100. A word typed with several cursors is one record for each one, and not for each letter.
- Undo gives the text back also without room to keep redo, and then `undo_forgotten` says it. With thousands of cursors,
  a key made the editor forget the one before it.
- What does not fit forgets nothing, and `missing_bytes` asks for enough to grow to 4 GiB. It also comes with
  `BLK_SNAPSHOT_HOLDS_MEMORY`, which is only the answer when releasing the snapshot is enough.
- An edit with a text of the document itself is `BLK_INVALID`. It wrote other letters.
- `blk_view_lines_hide` and the folds hide lines apart: opening a fold does not show what the app hid, nor the other way.
- Replacing all is all or nothing, with one undo for all of it. `blk_finding_state` says how much is missing.
- A proposal that is refused can be accepted again, and `blk_completion_accepted` says what is missing.
  `blk_completion_late_edits` has one more argument with the same.
- A snippet that is written answers `BLK_OK` also if a transform does not fit: `transforms_left_out` of
  `blk_editor_answer`.
- Undo gives back the selection from before a long word. A search does not move somebody who types in the text. An answer
  of the formatter is dropped if a change starts in its line. The sticky lines go with their own `scroll_top` after a
  jump. A suggestion is accepted at two cursors in its range, with other edits that end their lines in `\r\n`, and with an
  import at its start.
- What took a time that grew with the square of something does not any more, or has a limit:
  - A command with thousands of cursors, `(` with many cursors, and `$CLIPBOARD` in a snippet with many cursors.
  - Zones in a long line, and removing zones. A decoration of a whole line far away. A long line of blanks, and
    `BLK_VIEW_CUTS_ESCAPED`: a key only reads what changed.
  - Looking for the match before. Sorting the lines of one selection reads them once.
  - An edit in a document with little memory left and thousands of random edits. It waited for the recovery to go over all
    of the text, up to seconds. Now it may forget some of the oldest undo sooner, and `undo_forgotten` says it.
  - A snippet of thousands of edits, and a line that enters another language thousands of times, as
    `<script></script>` in Razor.
  - The transforms of a snippet share one limit, and so does what never closes. Finishing a snippet goes at once to the
    next place with a transform.
  - Compiling a repetition of nothing. Colouring Clojure and Swift.
  - Restoring the picks of the completion, marking the symbols with problems, and what each cursor paints of a suggestion.
- A letter that indents its line looks at the lines above once, and not twice.
- A document has room for 131,072 anchors if the app says nothing, and not 250. With them, a snippet, the commands of lines
  and the pairs that close work at the 10,000 cursors of an editor. `closed_max` is as many as `cursors_max`, if zero.
- Without room for the anchors that keep the selections, a command answers `BLK_LIMIT_REACHED` and changes nothing. The
  selections were lost without a word. Without room to remember a pair, it does not close, so `()` is never `())`.
- An edit that a snapshot leaves without memory answers `BLK_SNAPSHOT_HOLDS_MEMORY` also when it stopped the recovery in
  the middle. It answered `BLK_LIMIT_REACHED`, as if there were no room at all.
- Enter works with more than 8,192 cursors: the blanks that do not fit in `edits_max` stay.
- The Zig package has the grammars and the client of language servers. It named them and left them out.
- As a folder of another project of CMake, Blinky does not change its build type, nor give it warnings.
- `blinky_shared` is a target of CMake with everything in one shared library, for a language that loads it while it runs.
- `blk_layout_json` says that `value_of` of `blk_server_tokens` is a function. It said a pointer.
- Language servers: what a server registers later brings all that its options say, as at the start: resolving, the
  calls and types of a hierarchy, the parts of the semantic tokens and others.
- Language servers: after changing how lines end, or a command that did nothing, nothing is sent and what the server
  says is not old. If a command is not said, all of the text goes: the server could be left with another text.
- Language servers: a server gives the `data` and the `commitCharacters` of each proposal in the proposal, so one that
  goes back to be resolved has all that the server needs.
- Language servers: an answer that is not JSON, or not UTF-8, ends its request with `BLK_LSP_CODE_BROKEN`, and a
  request of the server that is so has an error as its answer. Before, they waited for ever.
- Language servers: stopping one ends each request that waits with `BLK_LSP_FAILED`, before `BLK_LSP_STOPPED`.
- Language servers: one that does not want to be told of the documents can be asked about them. `BLK_LIMIT_REACHED` is
  only for what waits to be sent, and a cell that a server does not want is `BLK_UNSUPPORTED`.
- Language servers: what a server registers of how it is told of the texts, whole or by changes, and with the text
  when it is saved, is used while it is there. A list that is refused changes nothing.
- Language servers: `blk_lsp_question_ask` sends no question without what the protocol always wants.
  `workspace/diagnostic` has its list, and one that only the app can say, as the color of `colorPresentation`, is
  `BLK_INVALID` if it is not in `json`.
- Language servers: `file:///C:/a.c` and `file:///c%3A/a.c` are the same document, as servers write the letter of a
  disk of Windows in any case.
- Language servers: `is_own_code` of an event says whether its `code` is of the client. A server may answer with the
  same numbers, as -1.
- Language servers: `blk_lsp_token_edits_get` says how many edits there are when their numbers do not fit, and how
  many numbers each one needs.
- Language servers: symbols one inside of another, 16,000 deep, are read in 4 ms, and took 1.3 s.
- Language servers: a message is refused only if it is larger than all the room that is free, and a text that waits
  for room is written once when it fits. Sending 4.2 MB in parts of 4 KiB takes 2 ms, and took 406.
- The diff of a changed line next to many new ones takes a moment, and not many seconds: 10,000 new lines are 0.2 s.
  `blinky.h` says a good number for `steps_max`.
- A block of hundreds of lines with a changed word in each has a part for each word. It was one part, without detail.
  `is_coarse` is still 1 there, as there may be a shorter answer with more memory.
- With `BLK_DIFF_WORD_PARTS`, a very long word with many changes does not stop a call for seconds.
- A change that only adds or only takes out lines never sets `is_coarse` of a diff, whatever its size.
- `examples/terminal.c` does not damage the files that it saves: it asks before it loses bytes that are not UTF-8, does not
  open what it cannot read whole, and saves through a link to a file that is not there yet.
- `examples/terminal.c` follows the size of its terminal without a key, writes a file to the disk before it takes the place
  of the old one, and leaves the terminal usable when a signal or an assertion ends it.
- The two examples type each letter once when several come together and one has to wait. They copy what
  `blk_editor_copied` says, in the order of the text, and the window does not cut what it cannot copy.
- The window example asks the view where each letter goes, so cursors and text are in the right column in Hindi, Thai,
  Arabic, Hebrew and flags. It has no tables to split letters any more.
- The box of find and the marks of what is equal use the `word_separators` of now, and the text of the ones before can be
  released.
- `blk_finding_step` and `blk_echoes_step` do all the `work` that they are asked, also with many matches, and it counts steps
  of the same length for a text, for whole words and for a pattern: 65,536 are one or two milliseconds. It was bytes for a
  text, so an app that gave a megabyte has to give less. Finding whole words is four times as fast.
- `BLK_FINDING_IS_CUT` says that there are more than 19,999 matches also with the usual limits. `lines_left` is of the last
  time that the box went over the text, and opening a box forgets the numbers of the one before.
- A pattern finds all its matches in a line of any size: the limit of steps grows with the line, and is the same for any
  `work`. In a line of 16 MB, `(\w+)":\d{6}` found 72 of 430.
- `/\*(.|\n)*?\*/` and `"([^"\\]|\\.)*"` find matches of any size, and not up to 12 KB. A match that needs too much room
  does not hide the ones after it in its line.
- A pattern is wrong where it is in JavaScript: `a{2}{3}`, `{1}` and `a|{2}`. `(é)\1` without looking at the case takes `éÉ`,
  and `[\c1]` is a control character.
- A transform of a snippet with the flag `m` does the same in a document with `\r\n` as in one with `\n`: `^` and `$` see
  each line once.
- Inside, one function says which bytes are letters of a word, where there were seven. Nothing changes outside.
- Asking a view for something never moves its screen, also when it answers `BLK_NEEDS_WIDTHS`.
- The page of a screen reader has its rows right, and asking twice gives the same one.
- A letter without room for its width counts in `left_out` of each frame that has it, and nothing is missing without
  `BLK_VIEW_MEASURES_LETTERS`.
- A frame where nothing changed says no `left_out` for looks that one mark gives to several pieces, and takes the same with
  lines of any length.
- A hint in a very long line does not move what is on the screen before it, and only what is close is measured again.
- `text_bytes_max` is up to 3,900,000,000. The header said 4 GiB, which was refused. `blk_document_info_get` takes the
  same with commands of any size.
- A transform with a pattern that is too large answers `BLK_LIMIT_REACHED`, and not `BLK_UNSUPPORTED`. The usual ones for
  the words of any language fit.
- Accepting an option of a snippet says the source `BLK_COMPLETION_CHOICES`, as `blk_completion_get`.
- Accepting a proposal, its late edits, going to another echo and what a find does are told to the open signatures and
  proposals. No call of `_follow` is needed after them.
- Where a place of a very long line with zones is does not depend on what was asked before, and showing it does not end
  the app.
- A paste that is refused leaves the blanks of Enter as they were, and a composition whose end is refused can end again
  after `blk_document_reserve`.
- `blk_view_ruler` says how many marks there are with any room.
- With more folded ranges than `spans_max` has room for, a letter does not hide all of them again: 92 ms with 65,000
  ranges, and now 0.8 ms (#109).
- A view is one of the `BLK_FOLLOWERS_MAX` objects that may follow a document, and was six. Sixteen views over one
  document work, with room for sixteen objects more (#63).
- A text with more states of its colours than the limit takes a time in line with its size (#20). `bench/limits.c` has it.
- With several cursors, a key colours again only the lines that it changed, and not the rest of the text (#93). With more
  than 64, the brackets of the lines between them stay as they were (#95).
- The colours of a text with few brackets take the same with `blk_document_brackets` and without it (#94).
- After replacing the text of a large file, `blk_document_brackets_run` reads the lines that it is given, and not all of
  them at once (#125).
- `BLK_DO_BRACKET_REMOVE` with 4,000 cursors takes less than half a second, and not almost a minute (#124).
- A value of 19,000 letters in an `.ini` file has its colours (#58). A line that needs too much gives up four
  times sooner (#111).
- A line has all its colours, and the commands read them: from 1,024 tokens on it had only one (#46). `tokens_max` of a
  view is 10,000, and was 4,096. The colours of a document take 0.6 MiB more.
- `blk_languages_create` answers `BLK_INVALID` for three kinds of bad grammars that broke memory or ended the app, and one
  without the empty text works (#47).
- A step of the folds takes the same with one cursor and with 10,000, but for the last one (#108).
- A line that gets its colours because others go away is drawn with them (#55), and so is every row after
  `blk_editor_colours_set` with other colours, also if they are in the same place of the memory (#56).
- `blk_document_colours_info_get` says how many lines have colours, and whether some have none because of `lines_max`.
  `blinky.h` says what to make again after `blk_document_reserve`, and both examples do it (#126).
- tree-sitter: `blk_ts_parse_begin` and `blk_ts_parse_publish` can be called while another thread runs, and the header
  says it for each function. Asking raced with that thread, and could lose the text that it was given.
- tree-sitter: telling of the last of two commands with the text from before both parses from zero. It ended the program
  if a place was in the middle of a letter.
- tree-sitter: several letters typed at once, as an input method gives them, keep the tree: 10 ms at 1 MiB, and 480
  before. `blk_document_changes_since` is new: the version from before the changes that `blk_document_changes` tells.
- A language server gets several letters typed at once as one small change. It got the whole text.
- `blk_view_letters` is new: where each letter of a row starts and ends, also with hints, tabs and shown blanks. An app
  that paints with a font splits no text.
- `blk_document_changes_from` is new: the same changes, some at a time. The module of tree-sitter reads the text and the
  changes with `blinky.h`, as any other parser can, and no module may include more of the core than its list says.
- Inside, AddressSanitizer sees a mark or an anchor that is used after it was given back. The pool that nobody used is
  gone. Nothing changes outside.
- An app with its own lexer gives its tokens to the commands and to the brackets, line by line, with
  `blk_editor_tokens_set`, `blk_editor_tokens_need` and `blk_document_brackets_tokens_set`. The documents said that it
  could, and no function took them.
- The recorded cases of snippets and of the kinds of a token play the same functions as the editor. What only tests
  called is out of `src/`, and a check finds the next one.
- The lines on the screen are the last ones to forget how they wrap when a long document has no room, as the documents
  said. Nobody told it which ones they were.
- In Replace mode of Vim, Backspace after an arrow, a click or the key Insert no longer writes old letters of another place,
  nor ends the app near an accent. CTRL-W and CTRL-U give the old letters back. Enter takes the blanks after the cursor, as
  in Insert mode, and Backspace in the first column goes to the line before.
- A text that an app gives to `blinky_vim` may have the line ends of Windows: each `\r\n` is one line break in `blk_vim_text`,
  in the answer of the clipboard and in the registers `+` and `*`. They ended the app, or left the cursor in another place.
  In a document with `\r\n`, CTRL-V Enter writes a line break too.
- In `blinky_vim`, the question of `:s///c` ends if the text changes meanwhile in another window, or with more than one edit
  of the app. `y` replaced letters that nobody asked about, or ended the app. The app gets the event of the new mode also for
  the other window.
- `blk_vim_escape`, and a selection of the mouse, end also the commands that the app or a `:normal` left open in Insert mode,
  and the ones that another window was in the middle of. The next `u` ended the app. A mapping that goes round inside of a
  `:normal` left the same.
- With two windows of one `blk_vim`: `q` in one, a macro that starts in the other one and a letter in the first one rings the
  bell, where it ended the app. A mapping that waited and asks something, as `:g` with `:s///c`, answers `BLK_BUSY` to the key
  of the other window, which ended the app too.
- A click in Insert mode of `blinky_vim` starts another insert, as an arrow key and as in Vim: `u` and `.` are only of what was
  typed after it. Only Escape does the count of `5ix`: a selection of the mouse, `blk_vim_escape` and `blk_vim_command` leave
  one copy. They wrote all of them, and took older steps of undo away if they did not fit.
- `:g` and `:%normal` go to the right lines if the app changes the text before it answers an action that waits. After more than
  one edit nobody knows where the lines are, and the command stops with a message.
- With a document in two windows of `blinky_vim`, a window goes with all the edits since its last key, of the app and of the
  other window. If one took back what the other did, the next command worked on another line. An insert, or lines that are
  selected, go on after an edit in the other window.
- `:s`, `:g` and `:v` with a letter that is not ASCII just after them, as `:sí`, are an error of the command and do not end the
  app. `:g` and `:v` take no letter as their sign, as in Vim. An operator and then a `:` that changes letters before the
  cursor, as `d` and `:s/ó/o/`, starts at a letter, and does not end the app either.
- In Vim, `:s` over several lines goes on where the match ended, as Vim does. `:%s/\n\{3,}/\r\r/`, which squeezes
  blank lines, ended the program, and so did any pattern whose match could start again inside of itself, also with the
  flag `c`. The message counts the lines that were joined as one.
- In Vim, `:g/,\n/s//, /` and the others whose empty `:s` takes the pattern of a `:g` over several lines ended the
  program. They go line by line again, and so does one with `~` in the pattern of the `:g`, which changed more lines
  than it should.
- In Vim, `:set` refuses what ended the program with the next key: `'tabstop'` goes from 1 to 9999, as in Vim, and
  `'shiftwidth'` and `'softtabstop'` go to 65535. `:set selection=x` and `:set tabstop!` are errors, a negative number
  says E487, and `+=`, `-=` and `^=` work over a negative `'softtabstop'`.
- In Vim, `\n\n`, `\n\{3,}` and the other patterns with more than one line break no longer match at the end of the
  text, where there is only one. `:%s/\n\{3,}/\r\r/g` added empty lines there, and `:g/\n\n/d` deleted the last line.
- In Vim, CTRL-R knows the keys that Vim has after it. In the line of `:`, CTRL-W, CTRL-A, CTRL-L and CTRL-F put the
  word, the text between blanks, the line and the name of a file under the cursor: `:%s/CTRL-R CTRL-W/new/g` replaced
  the last search. In Insert mode, CTRL-R, CTRL-O and CTRL-P before the name of a register put it as it is. CTRL-R `=`
  takes its expression and says E15, for there are none.
- In Vim, a pattern that takes too long is an error, E363, and not "there is no match": `:v/w.*z/d` deleted the lines
  that have it after a line of 6,000 letters, and `:%s`, `:g`, `:sort` and a range with `/x/` did a part. Now they
  change nothing, and the cursor stays with `/`, `n`, `*` and `gn`.
- In Vim, `:sort nu` and the others with `u` only take out lines that are the same. They took out all the ones with
  the same number, and all but one of the ones without a number.
- Accepting a suggestion word by word follows the words of the language of the editor. With a language it took all up
  to the next blank, as `bar(baz.x,` and not `bar`.
- `blk_languages_create` counts all that the names of the grammars take before it compares it with its limit, so data
  made by hand with a gigabyte of letters is `BLK_LIMIT_REACHED` and never goes around.
- `blk_document_colours_type` answers BLK_INVALID for the number of a type that no line has any more, and the program
  goes on. It stopped in a text with thousands of names of its own, as the raw strings of C++, after some edits.
- A search with a repetition that takes as few letters as it can, as `".*?\d`, takes no more than what its steps say.
  In a line of 60 KB one call of `blk_finding_step` was about a second, and now it is a quarter of a millisecond. A
  line of YAML with 19,900 quotes has its colours in 3 ms, and not in 700. With a limit, as `.{0,1000}?`, all the
  letters are counted now, so a line of tens of thousands of letters may be left before its end, as with `.{0,1000}`.
- While a paste waits for its colours, `blk_signatures_state_get`, `blk_signatures_answer` and `blk_completion_answer_give` are
  `BLK_BUSY`, as the header says of the rest. What was asked before the paste had the number of then with the place of now.
- The proposals, the arguments or the format may be destroyed and made again between `blk_editor_typing_start` and
  `blk_editor_typing_end`, and while a paste waits for its colours: the ones that are there at the end hear what was typed or
  pasted. Destroying one stopped the program, or left the paste without its format.
- `blk_completion_accept_one` in an editor that is read-only changes nothing. The proposal was remembered as one that was
  picked, and its late edits went in once the editor could be written again.
- Another proposal in place of the one that was accepted (`BLK_ACCEPT_INSTEAD`) takes out only that one. If the app or
  another editor of the document wrote after it, what they wrote was taken out in its place, and now
  `others_are_ready` is 0, `blk_completion_other` answers BLK_NOTHING_TO_DO and the text stays.
- The guide and the window example say how many letters `blk_smaller_run` may look at. Without that number a JSON file
  of 43 KB that was in one line stopped the app for seconds when it was formatted, and now it is a tenth of a second.
  The header says how long a million of them take, and that zero is no limit.
- Destroying the proposals (`blk_completion_destroy`) after something else changed the text, while
  `blk_completion_ask` waits for the best one, does not end the app.
- `blk_completion_create` for an editor whose text was changed by another window just before. It read a line that was not there
  any more.
- `blk_picks_restore` with the texts that `blk_picks_get` gave of the same object is `BLK_INVALID`, and so is
  `blk_completion_answer_give` with a label of `blk_completion_get`. One pick was written over another. An app copies them
  before. `blk_suggestions_set` and `blk_suggestions_behind` refuse in the same way the texts that they paint.
- `blk_scan_next` is `BLK_INVALID` with a scan of another text, or of the same document before an edit, as the header said. It
  went on from there, and could answer with a link that was in neither of them. An app opens another scan after an edit.
- `blk_smaller_run` is always `BLK_INVALID` with an edit that writes the text of `blk_text_chunk` of the same document. With
  small limits it was left in the answer, and the document refused it.
- `blk_smaller_run` leaves one break where a formatter cuts a `\r\n` between two edits that touch, also when they are too large
  to be made smaller. There were two, or none in a document with `\r\n`.
- An answer of a formatter that does not fit in the document can be given again after `blk_document_reserve`. The
  first try dropped the request, so the second one was "too late" and the text stayed without its format. The same
  after any other result that is not BLK_OK.
- `is_cut` of `blk_line_colours` is 0 in a line that cannot be coloured: its only token is there.
- A suggestion that is accepted line by line keeps the indentation of each line, and the rest of it stays, when what
  comes after the cursor starts with a blank, as in `f(() => {| })`. The second line went in with fewer blanks, and
  then there was nothing left to accept. It is painted whole there, and in Monaco without those blanks.
- `blk_symbols_mark` takes as long as there are symbols and problems, also when one problem covers all the file, as
  some tools give. With 16,000 functions it took 57 ms, and now 0.8.
- A pattern with `BLK_PATTERN_IGNORES_CASE` and without `BLK_PATTERN_UNICODE` takes the same letters as equal as
  JavaScript does. U+0390 and U+1FD3, U+03B0 and U+1FE3, and U+FB05 and U+FB06 were the same one, and so were the
  capitals and the small letters outside of the BMP, as the ones of Deseret. Find always has both flags, so nothing
  changes there.
- The header says what an app does when `blk_lexer_line` answers `BLK_LIMIT_REACHED` for a text that needs more than
  4,096 states, as a large JSON file: it goes on with the same state. Coloured again from its start, as the header
  said, it stops at the same line each time.
- A macro, a mapping, `:g` and `:normal` of `blinky_vim` move the screen once at their end, and not after each of their commands.
  `:%normal Ax` over 10,000 lines takes 0.06 s with a view, where it took 3 to 5 s.
- A macro that `q` records has the keys that a mapping took, so `qa` with `jk` for Escape, `gcc` or a `<Leader>` key does the
  same with `@a`. A mapping to `q` ends it without taking off a key.
- After CTRL-O and a command that takes away the end of the line, as `D`, what is typed goes at the end, and not before the last
  letter. After a put or `~` it goes after what they wrote, and `.` does its change and does not write its keys in the text.
- A put over a selection, a change of surround or a register in Replace mode, in a long step of undo of `:normal`, `:g` or a
  macro, asks for the room that it needs. It stopped half way with "The document has no room for it", or lost the start of the
  step in silence.
- Up in a line of `:` or `/` does not end the app if another window made the history shorter, and Down gives back what was typed.
- `blk_vim_key` answers `BLK_INVALID` for a key after F12, as the header says. It took them, and after CTRL-V in Insert mode
  one ended the app.
- `blk_vim_create` and `blk_vim_answer` answer `BLK_INVALID` if `reserved` is not zero, as the rest of the functions. The
  header says that `blk_vim_create` asks for memory twice.
- In Vim, `n` and `N` go on with the offset of `/word/e`, `/word/s+1` and `/word/+1`, and a search with an offset
  starts from the cursor moved the other way round. So `c//e` and Enter on a match changes that match, and it changed
  up to the end of the next one. An offset in lines goes to the first column.
- In Vim, the marks, the last selection and the jumps go with the lines that `:m` moves, also with undo and redo. So
  the usual mappings, such as `vnoremap J :m '>+1<CR>gv`, move the same lines with each key. `:m` sets `'[`, `']` and
  `'.` as Vim does. It takes 1 KiB more for each window.
- In Vim, `blk_vim_matches` goes on from the frame before and not from the start of the line: at the end of a line of
  2 MB a frame takes 0.4 ms after the first one, and took 90 ms. `n` in a long line too. It leaves no event if the
  pattern that is typed makes no sense, and does not try again one that takes too long until the text or the pattern
  changes.
- The message of `blk_vim_answer` to a request that does not wait, as the one of `:w`, shows in the window that made it and not
  in the first one that is open. It shows nowhere if that window was closed.
- Undo with `blinky_vim` finds the cursor of a change of another engine that had the same document, as when an app turns its
  Vim mode off and on. It took the one of a new change.
- `0` CTRL-D in Insert mode takes away all the indentation, and `^` CTRL-D does it for this line only. The indentation of a new
  line where nothing was typed goes away with Up, Down, Page Up and Page Down, and after CTRL-T or CTRL-D. A CTRL key after the
  number of CTRL-V, as `<C-v>65<C-w>`, is not lost.
- `:set smarttab` (`sta`): Tab and Backspace go by one `'shiftwidth'` in the indentation. It is off from the start.
- `blk_vim_register_set` takes the text that `blk_vim_register_get` gave, so an app may copy one register to another one. It
  left letters of other registers in it.
- What `<Plug>(surround-add)` of Vim surrounds is of its window, and goes with the text while the last letter is not there.
  An edit of the app meanwhile ended the app, or put the pair around other letters.
- In Vim, `''` goes back after `:s` and `:g`. CTRL-H is the same as Backspace in Normal mode, and goes to the line
  before. Delete after a count takes its last digit away. And `'[` and `']` are set by `:s`, by the shifts and by an
  insert, and end where Vim has them after `~`, `gu` and `gU`.
- - In Vim, `dd` works after a `:g` that deletes all the lines but an empty first one. It did nothing, and `p` put an
  old line.
- In Vim, a `:normal` that stops because there is no room for more ends in Normal mode, so `u` takes back what it did.
- In Vim, a `|` ends a mapping command, so `:nmap a b|nmap c d` makes two. `\|` puts one in the mapping, as `<Bar>`
  did, and so does CTRL-V before it. A `vimrc` that has a `|` without any of them in a mapping gives another one now.
- In a pattern of Vim, each side of a `\|` may have its own `\zs` and `\ze`. Only the last one of the pattern worked,
  and `:s` changed letters that were not of the match. And `\_S` does not count as a capital for `'smartcase'`.
- In Vim, `:sort x`, `:sort o` and `:sort b` see the minus sign of a number. `:sort f` reads the number that is at the
  start of the line, and a line without one is a zero. It took the first number of the line.
- In Vim, `:undo 3`, `:redo 5`, `:noh foo`, `:p x`, `:m 2 x` and `:t 2 x` answer E488, and do nothing. They did their
  work as if nothing was written after them. `:p 2` and `:nu 2` take the count.
- In Vim, `'whichwrap'` works for `<`, `>` and `~`. `:set` warns if a value does nothing here: `'textwidth'`,
  `'undolevels'`, `selection=exclusive`, and `unsigned` and `blank` of `'nrformats'`. An app gets
  `BLK_VIM_EVENT_OPTION` for `'showcmd'` too.
- In Vim, `:silent`, `:keepjumps`, `:keepmarks`, `:keeppatterns`, `:lockmarks` and `:noautocmd` may go before a
  command. They were E492, and now they change nothing. `g;` and `g,` ring, for there is no list of changes.
  `docs/DIVERGENCES.md` has a list of what is not here.
- In a web page, `rest` of an editor with `wrap` and `measure` asks for the widths that it lacks, and ends without a
  frame. The loop of the guide never ended if a letter that nobody saw had no width.
- In a web page, `file` of a snapshot gives the line breaks and the mark that the document had when it was taken. It
  always gave `\n` and no mark, so saving one changed each line of a file with `\r\n`. An option that is `undefined` is
  as one that is not there.
- In a web page, the box of find searches again after `edit` of the document, and after another editor of it replaces
  something. The count stayed as it was, and "next" in the same match, until somebody typed.
- In a web page, the frame after a key in a long line takes a third to a fourth of what it took: with 10,000 bytes of code,
  11 ms of the processor and not 47, and with 10,000 bytes of plain text 1.4 and not 9.6.
- In a web page, a "next" that is pressed or a letter that is typed while all is replaced no longer cancels it when the
  document lacks room. All of them said `ok`, and nothing was replaced.
- In a web page, `edit` of a document asks for more memory before it forgets the oldest undo, as a command of an editor
  does. Formatting a file of 260 KB four times forgot what a person had typed before.
- In a web page, `cursors: 40000` is enough for 40,000 cursors. An editor still stopped at 10,000, and `select` said `ok`.
- In a web page, an editor of a Makefile or of a file of Go without any indentation yet starts with tabs.
- In a web page, `rest` with long lines ends closer to the milliseconds that it is given: with lines of 5,000 bytes the
  longest call took 48 ms, and takes 14.
- In a web page, a wrong option of `settings` or `viewSettings` changes nothing. It stayed, and each later call failed
  too. `measuresLetters` without `measure` is an error when it is set, and not in the next frame.
- In a web page, after an error with the `code` `failure` each call throws it again, as the guide said, and a trap of the
  module is one too. What reads a text still answers, so a page can save it, and the guide says how. What `measure`
  throws no longer leaves a command in the middle: it goes out when the call is over.
- The page of `examples/web/` asks before it opens a file over a text that is not saved, or before it closes, and says
  when a file is not UTF-8, cannot be read or has no room. What is typed while all is replaced waits for it. All of it
  was lost without a word.
- In Vim, `~`, `gu` and `gU` change the letters that become more than one in other places, as `ᾳ` to `ᾼ`. The emoji
  come from the files of Unicode 18, so `w` and `dw` stop before 23 new ones. A message has one blank after its
  number, says `1 line`, and how many times a shift was done; `:>` and a yank of a block have it too.
- In Vim with `surroundstyle=vim`, surrounding lines keeps their tabs also with `sw=0`, which the guide tells an app to say.
  It took all of them away.
- In Vim, `]]`, `[[`, `][` and `[]` without an operator go to the first letter of the line, also where there are no more
  sections. `]]` went to the last letter of the text, and `v]]d` deleted its last line whole.
- In Vim, CTRL-V after an operator, as in `d<C-v>j`, takes a tab whole if it is at one of the ends, and `d<C-v>3$` goes to
  the end of each line. They took a part of the tab, and one column.
- In Vim, `d3it` and `9d)` with fewer tags or sentences than the count do nothing, and they deleted what there was. `v9iw`
  selects the words that there are. `it` and `at` count as Vim: from the blanks before a tag it is that one, a `<br>` that
  is open is one, and `it` over what is selected already takes its tags too.
- Accepting a word or a line of a suggestion with several cursors writes it only at the ones where the suggestion is painted,
  and the others go away, as with all of it. It was written also in lines without its text.
- `is_further` of `blk_ghost_part` starts at the same letter at every cursor. At the ones after the first it could be some
  letters away, or in the middle of one, when the text after the cursor was the end of the suggestion too.
- `blk_suggestions_accept` is `BLK_NOTHING_TO_DO` when a suggestion behind a proposal has more parts than `parts_max`, so
  nothing of it is painted. It wrote all of it.
- **Faster**: `blk_suggestions_set` with many suggestions, or with long ones that end the same: 64 that share 4,000 letters
  took 179 ms, and take 3.
- **Faster**: `blk_suggestions_state_get` and `blk_suggestions_select` with the cursor after a long indentation read it once,
  and not once for each suggestion.
- The edits of a proposal that come late (`blk_completion_late_edits`) are `BLK_NOTHING_TO_DO` also if the text changed inside of
  what one of them replaces. They took out what somebody had just written there.
- **Faster**: a key that opens no proposals no longer reads all the blanks at the start of its line: with 8 MiB of them it
  took some milliseconds, also with every automatic way to open them turned off.
- **Fixed**: the late answer of a formatter to a letter could take out what was written since below the line of that letter.
  Now an answer that reaches what changed is `BLK_NOTHING_TO_DO`, and none of its edits goes in.
- **Fixed**: a letter that the keyboard typed and that did not go in, because the editor is read-only or there was no room,
  no longer asks for proposals, arguments or a formatter, nor takes the place of what was asked by hand. Of a text that went in
  in part, only the part counts. A paste that waited for its colours and was cancelled asks for no formatter either.
- **Fixed**: with ranges that change together (`blk_editor_link`), the request to format what was pasted in one of them had
  the place of before the others changed: an empty one, or one too long.
- **Fixed**: `blk_echoes_go` stayed in the same mark when it touched the one before, and never reached the ones after it.
- **Faster**: `blk_references_next` and `blk_problems_next` from the one that is shown read only that one and the next, and
  not all the list at each step: going through 16,384 took 0.1 to 0.3 s. So a wrong entry of a list that was changed after
  sorting it is only `BLK_INVALID` when it is one of those two.
- **Faster**: `blk_editor_snippet_option` goes straight to its option. Listing 16,384 of them took 40 to 170 ms.
- While a paste waits for the colours, every other command answers `BLK_BUSY` with `is_open`, also one that has nothing to
  do, as a jump to a bracket in an editor without brackets, or undo in a document that refuses it. And replacing one match
  of the box of find answers `BLK_BUSY` too, where it ended the app.
- A paste that waited for the colours, and whose indentation has no room, ends with `BLK_OK` and without `missing_bytes`:
  its text is there. It ended the app.
- `blk_view_ruler` may be asked after an edit of another editor and before the next frame. If the text was shorter then, it
  ended the app.
- A letter that is typed over parts of two linked ranges, as both names of a tag, is in the text and ends the links. One
  range wrote its old text over it.
- `start` of what to format after a paste of whole lines is never inside of a letter.
- An edit without room for the brackets does not end the app after more than 4 KB without any bracket, with letters of
  several bytes.
- In Vim, a click or a selection of the app while the count of `4ix<Esc>` waits for room ends the count. It ended the app, or
  wrote the rest where the click was. A `:` or a `/` from Visual mode goes back to a whole area after two edits of the app.
  And a macro that ends in an insert with CTRL-O does not end the app when it was started after another CTRL-O.
- In Vim, a key after a request of room does not read letters that the document moved to make it. It could end the app, or
  move the cursor to a wrong place.
- The edits that a language server gives for another file, as a rename does, are old if that file was closed and opened again
  after the question. They looked good, and went into another text.
- `BLK_DO_BLANK_AFTER` with several cursors ends, where lines wrap. It **never returned** if the rows became fewer while it looked for a
  blank one, as after the width of the view changed twice without a frame between them.
- In Vim, what a line, a mapping or a macro does after a command that shows another file, as `:edit b.txt|>`, is a step of undo of its own
  there. It was one more part of the last thing that was done in that file, so one `u` took back both, also a text that somebody typed.
- In the guide, the page of the servers keeps an import that the server says before Enter, as it does most of the times. With the code of
  before it was lost, and the app **ended**.
- The headers say each answer that a function gives, as `BLK_BUSY` of `blk_folds_reveal` after an edit: 45 functions had one that their
  comment did not say. The answers are the ones of before. In the guide, the page of the places ends the steps of the folds before it opens
  one. With the code of before an app that went to a line just after an edit **ended**.
- `BLK_DO_TRANSPOSE`, `BLK_DO_CARET_LEFT` and `BLK_DO_CARET_RIGHT` move a letter of several code points whole. They **broke** it: a flag was
  two letters after them, and an accent went to the letter beside it. And `BLK_DO_DELETE_LINES`, `BLK_DO_ADD_TO_BOTTOM`, `BLK_DO_ADD_TO_TOP`,
  `BLK_DO_MOVE_LINES`, `BLK_DO_SORT_LINES`, `BLK_DO_CASE`, `BLK_DO_ROW_CENTER` and `BLK_DO_RIGHT_HALF` do not leave a cursor inside of one,
  where the next key broke it.
- `BLK_DO_LINE_COMMENT` with `BLK_COMMENT_ADD` or `BLK_COMMENT_REMOVE`, and several cursors: the cursor of a line that has nothing to put or
  to take out stays there. It went to where the cursor of **another line** was, and the next letter was written in the middle of a word. And
  `BLK_DO_INDENTATION_TO_SPACES` and `BLK_DO_INDENTATION_TO_TABS` move every cursor with its text, and not only the main one.
- One undo takes back an accepted proposal and its other edits, also when they end a snippet that was open. It took the word and **left its
  import**, and with `BLK_ACCEPT_INSTEAD` the next proposal was BLK_NOTHING_TO_DO. It is so for `blk_completion_late_edits` too.
- **Vim**: the header says all that `blk_vim_key`, `blk_vim_keys` and `blk_vim_text` answer, and the guide goes on after it. With
  BLK_LIMIT_REACHED of a command that had no room, the keys before it **are done** and the ones after it forgotten: an app that gave
  all of them again did some twice. BLK_BUSY is of another window that waits for an answer. Other functions have their answers there too: `blk_vim_answer`, `blk_vim_command`,
  `blk_vim_escape`, `blk_vim_wait_end`, `blk_vim_map`, `blk_vim_unmap`, `blk_vim_option_get` and `blk_folds_restore`.
- **Vim**: a key that would write while something else is writing, as a BLK_FINDING_REPLACE_ALL in steps, says "Something else is writing in
  the text". It said "Too many changes for one step of undo".
- The header and the guide say what a `\r` at the end of a text does in a document of `\r\n`: where a line ends it is half of the break
  that is there, and nothing is written, as in Monaco. An app of a terminal, where Enter is a `\r`, gives a `\n`.

## 0.8: language servers

The versions 0.4 to 0.8 came out together, on December 23, 2026: their code grew at the same time, and none of them was
out alone. Everything new in them is under `BLK_UNSTABLE`.

- `blinky_lsp`, a library of its own with `blinky_lsp.h`: a client of language servers. It keeps the text of each
  document equal in the server, asks with places of the text, and reads the answers as what the core takes. The app
  starts the server and moves its bytes. `blk_lsp_selector_score` and `blk_lsp_pattern_has` say which documents and
  files a server wants.
- `blk_lsp_notebook_open` and the ones after it: notebooks, whose cells are documents as any other one. A server gets the
  notebooks and the cells that it wants, and one that knows nothing of them gets each cell as a document.
- In Zig, the module `blinky_lsp`, and the option `unstable` for the names that may still change.
- `examples/terminal.c` shows wrapped lines, folds and guides, over a view. It finds and replaces, and with clangd, zls,
  rust-analyzer or gopls it has proposals, what is wrong, and where each name is defined. `examples/window/` is a window
  with a real font, over gpuzi.

## 0.7: completion and hints

- `blk_suggestions`: text that a source suggests, seen inside of the text, and accepted whole, by words or by lines, with its
  other edits. While a list of proposals is open, `blk_suggestions_behind` shows only what goes on from its proposal.
- `blk_completion_preview`: what accepting a proposal would write, to show it before.
- `blk_next_edit`: an edit that a source suggests anywhere in the text, in the pieces that really change. They follow what
  is typed, and all of them are accepted at once. `blk_next_edit_rename` says if it is another name for something.
- `blk_symbols_at`, `blk_symbols_mark`, `blk_problems_next`: where the cursor is among the symbols of a text, which ones
  have problems, and the next problem.
- `blk_references_sort`, `blk_references_nearest`, `blk_references_next`: going through the references of a symbol.
- `blk_actions_choose`: which of the actions of the servers are shown and in what order, and which lamp.
- `blk_view_near`, `blk_editor_hint_place` and `blk_hint_labels_fit`: what to ask a server for, and the inlay hints and
  code lenses that it answers.
- `blk_formatting`: when a formatter is asked, after a letter, a paste or by hand, and whether its answer is still good.
- `blk_smaller`: the edits of a formatter, as small as they can be, so marks and cursors stay where they are.
- `blk_completion`: the proposals of an editor, with when to ask for them, which ones match and in what order, which one
  is selected and what accepting it does, all as Monaco. The app asks its language servers and paints the list. Whatever
  they answer is checked. `blk_picks` remembers what was accepted, for all the editors, and an app may save it.
- `blk_signatures`: when the help of the arguments of a function is asked, seen and closed. The texts stay in the app.
- `blk_document_undo_tag`: the number of what undo would take out, to undo an edit of several documents in all of them.

## 0.6: find and difference

- `blk_finding`: the box of find and replace, with patterns of JavaScript, as the one of Monaco. It works a part in each
  call, one box goes from one editor to another, and a view paints its matches without a copy.
- `blk_diff`: the difference of two texts, with the changes inside of the lines and the blocks that moved, as the one of
  Monaco by default. It works a part in each call.

## 0.5: language

- `blk_document_brackets`: the brackets of a document and their pairs. An editor with them never reads the text from its
  start to find one, and has the commands to jump, select and remove. A view paints each pair by how deep it is, and
  the pair of the cursor.
- `blk_folds`: the folds of an editor, from the indentation and the marks of its language or from the ranges of a language
  server, with every command of Monaco. The view hides the lines, and an app may save what is folded. They need a
  `blk_document_indents`, which the editors of a document share. The app gives both of them some steps when it is idle.
- `blk_headings`: the regions and the marks of a text, as `// MARK: Tests`, to write them over a small picture of it.
- `blk_editor_block`: what a double click selects just inside of a bracket or a quote.
- `blk_view_guides`: the lines that go down the indentation and from a bracket to its pair, for some rows of a view.
- `blk_server_tokens_read` and `blk_server_tokens_change`: what a language server answers, as tokens for `blk_given`.
- A frame reads less of the text, and the brackets after a key are found without reading from the start of the file: each
  part of their tree keeps what it leaves open.
- `blk_given`: tokens that the app gives, as the semantic ones of a language server or the ones of another parser. They
  follow the text, an answer may come late, and they go over the colours in two layers. `given` of `blk_row_piece` says
  what each layer gave.
- `blinky_treesitter`, a module apart: the colours of tree-sitter, for ten languages, over the ones of Monarch. A tree
  lives in a block of memory of a fixed size. When it does not fit, or a check inside of tree-sitter fails, only that
  block is dropped. `BLK_TREE_SITTER` builds it. The sources of tree-sitter are compressed in the repository, so nothing
  is downloaded.
- `blk_echoes`: the places that are equal to the selection, or to the word at the cursor, or that a language server says.
  They are found a part in each call, and a view paints them without a copy.
- `blk_growing`, with the commands to grow the selections and to shrink them by the same steps.
- `blk_scan`: the links of a text, its colours, and the letters that look like others or are not seen. `blk_tint_write`
  writes a colour in its three forms.
- `blk_sticky`: the lines that stay at the top of a view while what they start is under them.

## 0.4: the view

- `blk_view`: what an app needs to show an editor, in pixels of the app. Wrapping with every option of Monaco, hidden
  lines, hints between the letters, zones between the lines and rows with their own height; scrolling, what a command
  wants to show, and what is under a pixel.
- `blk_view_frame`: the rows to paint, each one cut in pieces with their colour, with the selections and the cursors.
  Nothing is copied, and a row that did not change keeps its stamp.
- The widths of the letters come from the app. If some are missing, the call answers `BLK_NEEDS_WIDTHS`: the app gives
  them and asks again. With one width for every letter, nobody asks.
- `blk_decorations`: marks over the text, for its letters, whole lines, the margin and the ruler.
- `blk_view_reader_page`: the text around the cursor, for a screen reader.
- The cursors of an editor with a view go by its rows, and a page is what is seen.

Fixed:

- `BLK_DO_DELETE_ALL_LEFT` and `BLK_DO_DELETE_ALL_RIGHT` stopped the program with as many cursors as `cursors_max` if the
  first of them was the last of the text.
- `undo_forgotten` did not count what the transforms of a snippet made undo forget.
- `blk_document_changes` told only the last edit of a command of an editor that makes several, as typing some letters.
  It tells all of them.
- Undo gave back other selections if the app had changed the line ending after typing.

To move from 0.3, build again: `blk_editor_command` has two fields more. They are zero without a view. Who read the
changes after each command and kept `edits_max` of them needs room for one more.

## 0.3: editing

Everything new is under `BLK_UNSTABLE`: define it before `blinky.h` to use it. It may change until 1.0.

- `blk_editor`: up to 10,000 cursors over a document, with the behaviour of Monaco. One call, `blk_editor_do`, has all
  of its commands: moving and selecting, by letters, words, lines and columns; typing with brackets and quotes that
  close, and indentation; deleting, copying and pasting; lines, comments and cases; and undo, which gives the cursors
  back.
- `blk_editor_snippet`: the templates of VS Code, with places, choices, variables and transforms.
- `blk_editor_link`: ranges that change together, as the two names of an HTML tag.
- `blk_document_colours`: the colours that commands read. A command that needs a line without colours answers
  `BLK_NEEDS_TOKENS`: the app colours more lines and does it again.
- `examples/terminal.c`: an editor for the terminal in one file.

Nothing of 0.2 changed.

## 0.2: rules and Monarch

- `blk_languages`: the languages of an app, made once from their grammars and shared by every document and thread.
- `blk_lexer`: the colours of code, line by line, the same as Monaco gives, and the language of a file by its name or
  its first line.
- `blinky_grammars.h`: the 89 languages of monaco-editor 0.57.0, plus JSON, Zig, TOML, Make, CMake and plain text.
  `blk_grammars_all` gives all of them. `build.zig` has them in the module `blinky_grammars`.

Nothing of 0.1 changed.

## 0.1: text

The document: its text with undo, snapshots, positions, anchors, literal search and saving.
