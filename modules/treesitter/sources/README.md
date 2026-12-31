# The sources of tree-sitter

What `cmake/treesitter_sources.cmake` unpacks when `BLK_TREE_SITTER` is on, so that nothing is downloaded. They are 1.3 MB
here and 57 MB unpacked: the tables of the grammars repeat themselves a lot. Each package has the `.c` and `.h` files that are
compiled, and its `LICENSE`. All of them are MIT. `runtime` also has some headers of ICU, with the license of Unicode, and the
libc of its WebAssembly, which nothing here compiles: each one has its own `LICENSE` beside it.

| Package | What it is | Version |
| --- | --- | --- |
| `runtime` | tree-sitter, with `../private.patch` already in it | 0.27.0 |
| `c` | tree-sitter-c | 0.24.2 |
| `cpp` | tree-sitter-cpp | 0.23.4 |
| `go` | tree-sitter-go | 0.25.0 |
| `javascript` | tree-sitter-javascript | 0.25.0 |
| `json` | tree-sitter-json | 0.24.8 |
| `python` | tree-sitter-python | 0.25.0 |
| `rust` | tree-sitter-rust | 0.24.2 |
| `typescript` | tree-sitter-typescript, with TSX | 0.23.2 |
| `zig` | tree-sitter-zig, of tree-sitter-grammars | 1.1.2 |

A new version of one is a new package, made in the folder that has its folder, always with the same bytes:

```sh
find c -type f \( -name '*.c' -o -name '*.h' -o -name LICENSE \) | LC_ALL=C sort |
  tar --format=ustar --owner=0 --group=0 --numeric-owner --mode=u=rw,go=r --mtime='1970-01-01 00:00:00Z' \
    --no-recursion -cf - -T - | xz -9e -T1 > c.tar.xz
```

The queries of colours in `../queries` are of the same versions, and `../queries/NOTICE` has their licenses.
