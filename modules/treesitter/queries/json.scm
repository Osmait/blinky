; tree-sitter-json v0.24.8, queries/highlights.scm
; https://github.com/tree-sitter/tree-sitter-json (MIT, see ../NOTICE)
; Changed for libeditor-syntax: `(string) @string` moved before the `pair`
; key pattern. libeditor-syntax, like tree-sitter-highlight, lets the last
; pattern win on a node, and the upstream order would make keys @string.

(string) @string

(pair
  key: (_) @string.special.key)

(number) @number

[
  (null)
  (true)
  (false)
] @constant.builtin

(escape_sequence) @escape

(comment) @comment
