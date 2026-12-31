# Third party notices

Everything here that others made, with its version and its license. Nothing enters the repository without its row.

## What an app has to say

An app that carries Blinky carries these notices with it: in its page about licenses, in its documentation, or in a file beside
it. The simple way is to copy [LICENSE](LICENSE) and this file, whole. What each part needs is this:

| What the app has | The notices that go with it |
| --- | --- |
| The core, in any way | [LICENSE](LICENSE), and below: VS Code, Unicode License V3 and FDLIBM |
| Any file of `grammars/` | VS Code. With the one of Swift, also vscode-swift |
| `blinky_lsp` | The Language Server Protocol |
| `blinky_treesitter` | The `LICENSE` files of each package of `modules/treesitter/sources/` that it links, and `modules/treesitter/queries/NOTICE` |
| The package for the web | The ones of the core and of its grammars. The package has both files inside |

What is only in `parity/`, `data/unicode/`, `tests/` and `site/` never goes in an app.

## What there is

| What | Where | Version | License |
| --- | --- | --- | --- |
| Data files of Unicode, as published | `data/unicode/` | 18.0.0 | Unicode License V3 |
| Tables made from them | `src/base/unicode_tables.h`, `src/base/unicode_folds.h`, `src/base/unicode_bidi.h`, `src/rules/unicode_properties.h` | 18.0.0 | Unicode License V3 |
| Algorithms of the editor of VS Code, written again in C: among others the difference of two texts, the fuzzy filter, the cursors and their commands, the snippets, the completion, the folds and the view. The pages of `docs/budgets/` say which file follows which one | `src/` | the commit below | MIT |
| Grammars of monaco-editor, as data | `grammars/` | 0.57.0 | MIT |
| The grammar of Swift, which monaco-editor took from vscode-swift | `grammars/swift.c` | 0.0.1 | MIT, below |
| The names of the methods of the Language Server Protocol, from its official package `vscode-languageserver-protocol` | `parity/lsp.json`, `modules/lsp/methods.h`, the constants of `include/blinky_lsp.h` | 3.18 | MIT, below |
| The names of what a client says that it can do, read from the types of the same protocol that Neovim has | `parity/lsp-client.json` | 0.13 | Only the names |
| Lines of the fixtures of VS Code, with the colours that its Monarch gives them | `parity/recorded/tokens.jsonl` | the same as above and below | MIT |
| Patterns of the grammars of monaco-editor and of the language files of VS Code | `parity/recorded/patterns.jsonl` | monaco-editor 0.57.0 and the commit below | MIT |
| Words, indentation and Enter in lines of the fixtures of VS Code, with its answers | `parity/recorded/rules.jsonl` | the same as above and below | MIT |
| Grammars and lines of the tests of VS Code about Monarch | `parity/recorded/monarch.jsonl` | the commit below | MIT |
| The tests of VS Code about brackets and Enter, with their small languages | `parity/recorded/supports.jsonl` | the commit below | MIT |
| Visible columns of the lines of the tests of VS Code | `parity/recorded/columns.jsonl` | the commit below | MIT |
| What the tests of VS Code about the cursor do and expect, and their small languages | `parity/recorded/cursor.jsonl`, `parity/recorded/cursor-languages.jsonl` | the commit below | MIT |
| The fixtures of VS Code about the difference of two texts, with what they expect, and lines of them | `parity/recorded/diff.jsonl` | the commit below | MIT |
| What the tests of VS Code about suggestions do and expect | `parity/recorded/fuzzy.jsonl`, `parity/recorded/completion.jsonl`, `parity/recorded/completion-near.jsonl` | the commit below | MIT |
| The queries of colours of the grammars of tree-sitter, joined and in another order | `modules/treesitter/queries/` | the ones that its `NOTICE` says | MIT, in `modules/treesitter/queries/NOTICE` |
| tree-sitter, and its grammars of C, C++, Go, JavaScript, JSON, Python, Rust, TypeScript and Zig | `modules/treesitter/sources/` | the ones that its `README.md` says | MIT, in the `LICENSE` of each package. The one of `runtime` has two more inside: some headers of ICU, with the license of Unicode, and the libc of its WebAssembly, which is musl, MIT, and is never compiled here |
| Lines of tree-sitter around the ones that we change | `modules/treesitter/private.patch` | 0.27.0 | MIT, in the same file |
| Keys and texts of the tests of the Vim mode of CodeMirror 5, without what they expect | `parity/recorded/vim-codemirror.tsv` | 5 | MIT, below |
| The logarithm of FDLIBM | `table_logarithm` in `src/features/diff_table.c` | 5.3 | The notice below |
| The letters that look like one of ASCII in each language, and the ones that are not seen, as VS Code has them | `src/language/lookalike_tables.h` | the commit below | MIT |
| The fonts of the web site, cut to the letters that it uses: Archivo, Cantarell, Roboto Flex, Adwaita Mono, JetBrains Mono and Maple Mono | `site/fonts/` | 2.001, 0.311, 3.100, 34.8.0, 2.304 and 7.900 | SIL Open Font License 1.1, in `site/fonts/OFL.txt` |
| What the tests of VS Code about text do and expect | `parity/recorded/` | `efda38e70c05a91a89e6d8261990aa2463b935bd` | MIT |

## Unicode License V3

```text
UNICODE LICENSE V3

COPYRIGHT AND PERMISSION NOTICE

Copyright © 2004-2023 Unicode, Inc.

NOTICE TO USER: Carefully read the following legal agreement. BY
DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

Permission is hereby granted, free of charge, to any person obtaining a
copy of data files and any associated documentation (the "Data Files") or
software and any associated documentation (the "Software") to deal in the
Data Files or Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, and/or sell
copies of the Data Files or Software, and to permit persons to whom the
Data Files or Software are furnished to do so, provided that either (a)
this copyright and permission notice appear with all copies of the Data
Files or Software, or (b) this copyright and permission notice appear in
associated Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
THIRD PARTY RIGHTS.

IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall
not be used in advertising or otherwise to promote the sale, use or other
dealings in these Data Files or Software without prior written
authorization of the copyright holder.
```

## FDLIBM

```text
Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.

Developed at SunSoft, a Sun Microsystems, Inc. business.
Permission to use, copy, modify, and distribute this
software is freely granted, provided that this notice
is preserved.
```

## VS Code

```text
MIT License

Copyright (c) 2015 - present Microsoft Corporation

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## vscode-swift

```text
The MIT License (MIT)

Copyright (c) 2015 David Owens II

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## The Language Server Protocol

```text
Copyright (c) Microsoft Corporation

All rights reserved.

MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software
is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED *AS IS*, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## CodeMirror 5

```text
MIT License

Copyright (C) 2017 by Marijn Haverbeke and others

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```
