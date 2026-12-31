# Helping with Blinky

Errors that somebody else can repeat help the most, and small corrections come next. Before writing something new, ask in an
issue: what is planned is written already, and a large change that nobody expected is seldom taken.

## Telling an error

Open an issue with the smallest text and the fewest steps that show it. These help:

- What Monaco does with the same text and the same keys, or Neovim if it is about the keys of Vim. If they do the same as
  Blinky, it is not an error, and [DIVERGENCES.md](docs/DIVERGENCES.md) says where it differs on purpose.
- The version (`blk_version`, or the commit), the system and the compiler.
- If the program stopped, the condition, the file and the line that `blk_failure_handler_set` gives, or that the program wrote.

A hole of security is not for an issue that everybody reads: [SECURITY.md](SECURITY.md).

## A small correction

A compiler of C11 (gcc or clang), CMake 3.25 and git are enough:

```sh
cmake -B build
cmake --build build --parallel 4
ctest --test-dir build --parallel 4
```

The first build takes some minutes. While you work, build and run only the tests of your part: those of `src/edit/words.c` are
in `tests/edit/words_test.c`, and they are `words_test`:

```sh
cmake --build build --target words_test
ctest --test-dir build -R "^words_test"
```

1. **Write a test that fails** for the reason of the error, and then correct it. A change without a test is only for words.
2. Keep the change small, with one thing in it. Leave the rest of the file as it was.
3. Follow what is around. [STYLE.md](docs/STYLE.md) has the rules, and nearly all of them are checked by a tool.
4. Add a line to [CHANGELOG.md](CHANGELOG.md), under "Not out yet", if an app would notice.
5. Open a pull request against `main`. Its checks run every compiler and every sanitizer, so you do not need them.

On macOS some of the checks of the tools fail, because they are for another version of clang. Say so in the pull request, and
look at what GitHub says.

**The message of the commit.** The first line says what is so now, as `Keep the cursor after a paste of whole lines`. The rest
says why. A commit with `Fixes #12` also has to say `Missed because:` and `Now caught by:`, and a test asks for them:
[AGENTS.md](AGENTS.md) says what they are for. If you do not know what to write there, say `For #12` and it will be done with
you.

## A larger change

[AGENTS.md](AGENTS.md) is how everybody works here, people and coding agents alike, and it has every command. The checks need
clang 23 with `clang-tidy` and `clang-format`, gcc with support for 32 bits, and Ninja. `node` and a Chromium are only for the
web, and Zig for its package: without them those tests are skipped and say so.

```sh
cmake -P cmake/quick.cmake # What changed, while you work.
cmake -P cmake/ci.cmake    # Everything, as GitHub does it.
```

[ARCHITECTURE.md](docs/ARCHITECTURE.md) says where each thing goes, and [MEMORY.md](docs/MEMORY.md) how memory is asked for.

## What is not taken

- **A dependency**, in the library or to build it.
- **Another behaviour than the one of Monaco**, or of Neovim in the keys of Vim, without a reason that is strong enough for a
  row of [DIVERGENCES.md](docs/DIVERGENCES.md).
- **Something that an app can do by itself**: painting, files, windows, network, threads.
- A call to `malloc` or to the C library in the core, or memory that is asked for after an object is made.
- A weaker check, a higher limit or a deleted test, to make something pass.
- Scripts. The tools are in C, and the build is in CMake.
- **Files that a program writes**, changed by hand: `grammars/`, `parity/recorded/` and the tables of Unicode. For a colour
  that is wrong, an issue with the line of code is enough.

## The license

What you send has the [MIT license](LICENSE), as the rest. If something is not yours, say where it comes from and which license
it has: it needs a row in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), and it may not be possible to take it.

Everything in the repository is in simple English. Nobody expects it to be perfect.

Who takes part follows the [code of conduct](CODE_OF_CONDUCT.md).
