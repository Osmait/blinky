# Security

## Telling a hole

**Do not open an issue for it.** Everybody reads those.

<!-- OWNER: choose one before this is public, and take the other one and this comment out. -->

> **To be chosen by the owner:** the button "Report a vulnerability" of the Security page of this repository, or an address
> that is only for this.

Say what somebody could do with it, the version or the commit, and the smallest text, file or message that shows it. You will
be told when it is corrected, and your name goes in the change log if you want it there.

## What is a hole here

An app gives Blinky texts that it did not write: files, what a language server answers, what other people send, what somebody
pastes. **None of them may read or write memory that is not of the library, nor stop the program.** So any of these is one:

- Memory read or written out of its place, or after it was given back.
- An assertion that fails, or a call that never ends, because of a text, a file, a pattern, an answer of a server
  (`blinky_lsp`) or a message of another person (`blinky_together`).
- Memory that grows past the limits that the app gave.

These are not:

- An app that breaks what the header says, as using an object after it is destroyed. The library stops the program when it
  sees it, on purpose.
- A text that takes long, if the call ends and its cost is the one that the header says. It is an error like any other: open an
  issue.
- The programs of `examples/`, `tools/` and `oracle/`. They are for people who work on Blinky or learn from it.

`blinky_together` joins what people write, and does not know who they are: the app says who may enter, and protects what goes
through the network.

## Which versions

Only the last one gets corrections until 1.0.
