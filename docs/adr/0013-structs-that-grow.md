# 0013: A struct with `size` grows at its end

- Status: accepted on December 23, 2026
- Issue: #147

## Context

Almost every struct that crosses `blinky.h` starts with `size`, which the app fills with its `sizeof`. The header said
that it was there so that the struct can grow. But every function compared it with the `sizeof` of the library, so one
field more broke every app until it was built again. That is what a `size` has to avoid.

## Decision

1. **An app that is older than the library works.** What its struct does not have counts as zero, so a new field has
   to mean with zero what the library did before. Nothing is read nor written after the end of the struct of the app.
2. **An app that is newer than the library gets `BLK_INVALID`**, and nothing is done. What it asks for may not be
   here, and it has to know.
3. The first version of each struct is the one of the first release after 0.8.0. A smaller `size` is `BLK_INVALID`.
   `src/base/app_structs.h` has all of them in one table, by the name of the last field and the bytes in 64 bits. The
   compiler refuses a change of either.
4. Only `src/base/app_struct.h` looks at a `size`. A function reads a struct of the app into one of its own, or makes
   its answer apart and writes it at the end. `tidy` refuses a comparison by hand: `size_by_hand`.
5. A struct without `size` never grows. They are the ones that go in lists, where the next one would move, and small
   values.

It is in `base` and not in `api` because the reader of the grammars, which is in `rules`, and the modules need it too.

## How to add a field

1. At the end of its struct in the header, with the row of `src/api/layout.c`. The table of the first versions does
   not change.
2. Zero means what there was before.
3. No hole before it: `layout_test` looks for them, also at the end of the struct. An app that is older has anything
   there.

## Structs inside of others

`blk_editor_options`, `blk_view_options` and `blk_completion_options` have their settings inside, at the end. The
settings may grow, as each one is read with its own `size`. The options **cannot get a field of their own**: it would
go after the settings, and move when they grow. If one is needed, there are two ways that keep old apps: put it in the
settings, or give it with a function of its own.

## How it is checked

- `cmake/grown.cmake` builds the library with one field more in every struct with `size`, and runs with it the tests
  of the API that were built with the header of today. It is an old app with the library of tomorrow. Before this, 41
  of 42 failed.
- `versions_test` has each struct in a block of its own, so ASan sees a byte after its end.
