// Which files are of each language, and what goes inside of it. Written by oracle/grammars-write.mjs.
#include "files.h"

#include <stdint.h>

// Without capitals. The numbers are places in the list of `blk_grammars_all`.
const grammar_file bk_grammar_files[] = {
    {".abap", 5, 0, 0}, // abap
    {".cls", 4, 0, 1}, // apex
    {".azcli", 6, 0, 2}, // azcli
    {".bat", 4, 0, 3}, // bat
    {".cmd", 4, 0, 3}, // bat
    {".bicep", 6, 0, 4}, // bicep
    {".mligo", 6, 0, 5}, // cameligo
    {".clj", 4, 0, 6}, // clojure
    {".cljs", 5, 0, 6}, // clojure
    {".cljc", 5, 0, 6}, // clojure
    {".edn", 4, 0, 6}, // clojure
    {".coffee", 7, 0, 7}, // coffeescript
    {".c", 2, 0, 8}, // c
    {".h", 2, 0, 8}, // c
    {".cpp", 4, 0, 9}, // cpp
    {".cc", 3, 0, 9}, // cpp
    {".cxx", 4, 0, 9}, // cpp
    {".hpp", 4, 0, 9}, // cpp
    {".hh", 3, 0, 9}, // cpp
    {".hxx", 4, 0, 9}, // cpp
    {".ipp", 4, 0, 9}, // cpp
    {".inl", 4, 0, 9}, // cpp
    {".tpp", 4, 0, 9}, // cpp
    {".cs", 3, 0, 10}, // csharp
    {".csx", 4, 0, 10}, // csharp
    {".cake", 5, 0, 10}, // csharp
    {".csp", 4, 0, 11}, // csp
    {".css", 4, 0, 12}, // css
    {".cypher", 7, 0, 13}, // cypher
    {".cyp", 4, 0, 13}, // cypher
    {".dart", 5, 0, 14}, // dart
    {".dockerfile", 11, 0, 15}, // dockerfile
    {"dockerfile", 10, 1, 15}, // dockerfile
    {"containerfile", 13, 1, 15}, // dockerfile
    {".ecl", 4, 0, 16}, // ecl
    {".ex", 3, 0, 17}, // elixir
    {".exs", 4, 0, 17}, // elixir
    {".flow", 5, 0, 18}, // flow9
    {".ftl", 4, 0, 19}, // freemarker2
    {".ftlh", 5, 0, 19}, // freemarker2
    {".ftlx", 5, 0, 19}, // freemarker2
    {".fs", 3, 0, 26}, // fsharp
    {".fsi", 4, 0, 26}, // fsharp
    {".ml", 3, 0, 26}, // fsharp
    {".mli", 4, 0, 26}, // fsharp
    {".fsx", 4, 0, 26}, // fsharp
    {".fsscript", 9, 0, 26}, // fsharp
    {".go", 3, 0, 27}, // go
    {".graphql", 8, 0, 28}, // graphql
    {".gql", 4, 0, 28}, // graphql
    {".handlebars", 11, 0, 29}, // handlebars
    {".hbs", 4, 0, 29}, // handlebars
    {".tf", 3, 0, 30}, // hcl
    {".tfvars", 7, 0, 30}, // hcl
    {".hcl", 4, 0, 30}, // hcl
    {".html", 5, 0, 31}, // html
    {".htm", 4, 0, 31}, // html
    {".shtml", 6, 0, 31}, // html
    {".xhtml", 6, 0, 31}, // html
    {".mdoc", 5, 0, 31}, // html
    {".jsp", 4, 0, 31}, // html
    {".asp", 4, 0, 31}, // html
    {".aspx", 5, 0, 31}, // html
    {".jshtm", 6, 0, 31}, // html
    {".ini", 4, 0, 32}, // ini
    {".properties", 11, 0, 32}, // ini
    {".gitconfig", 10, 0, 32}, // ini
    {"config", 6, 1, 32}, // ini
    {".gitattributes", 14, 1, 32}, // ini
    {".gitconfig", 10, 1, 32}, // ini
    {".editorconfig", 13, 1, 32}, // ini
    {".java", 5, 0, 33}, // java
    {".jav", 4, 0, 33}, // java
    {".js", 3, 0, 34}, // javascript
    {".es6", 4, 0, 34}, // javascript
    {".jsx", 4, 0, 34}, // javascript
    {".mjs", 4, 0, 34}, // javascript
    {".cjs", 4, 0, 34}, // javascript
    {"jakefile", 8, 1, 34}, // javascript
    {".jl", 3, 0, 35}, // julia
    {".kt", 3, 0, 36}, // kotlin
    {".kts", 4, 0, 36}, // kotlin
    {".less", 5, 0, 37}, // less
    {".lex", 4, 0, 38}, // lexon
    {".liquid", 7, 0, 39}, // liquid
    {".html.liquid", 12, 0, 39}, // liquid
    {".lua", 4, 0, 40}, // lua
    {".m3", 3, 0, 41}, // m3
    {".i3", 3, 0, 41}, // m3
    {".mg", 3, 0, 41}, // m3
    {".ig", 3, 0, 41}, // m3
    {".md", 3, 0, 42}, // markdown
    {".markdown", 9, 0, 42}, // markdown
    {".mdown", 6, 0, 42}, // markdown
    {".mkdn", 5, 0, 42}, // markdown
    {".mkd", 4, 0, 42}, // markdown
    {".mdwn", 5, 0, 42}, // markdown
    {".mdtxt", 6, 0, 42}, // markdown
    {".mdtext", 7, 0, 42}, // markdown
    {".mdx", 4, 0, 43}, // mdx
    {".s", 2, 0, 44}, // mips
    {".dax", 4, 0, 45}, // msdax
    {".msdax", 6, 0, 45}, // msdax
    {".m", 2, 0, 47}, // objective-c
    {".pas", 4, 0, 48}, // pascal
    {".p", 2, 0, 48}, // pascal
    {".pp", 3, 0, 48}, // pascal
    {".ligo", 5, 0, 49}, // pascaligo
    {".pl", 3, 0, 50}, // perl
    {".pm", 3, 0, 50}, // perl
    {".php", 4, 0, 52}, // php
    {".php4", 5, 0, 52}, // php
    {".php5", 5, 0, 52}, // php
    {".phtml", 6, 0, 52}, // php
    {".ctp", 4, 0, 52}, // php
    {".pla", 4, 0, 53}, // pla
    {".dats", 5, 0, 54}, // postiats
    {".sats", 5, 0, 54}, // postiats
    {".hats", 5, 0, 54}, // postiats
    {".pq", 3, 0, 55}, // powerquery
    {".pqm", 4, 0, 55}, // powerquery
    {".ps1", 4, 0, 56}, // powershell
    {".psm1", 5, 0, 56}, // powershell
    {".psd1", 5, 0, 56}, // powershell
    {".proto", 6, 0, 57}, // proto
    {".jade", 5, 0, 58}, // pug
    {".pug", 4, 0, 58}, // pug
    {".py", 3, 0, 59}, // python
    {".rpy", 4, 0, 59}, // python
    {".pyw", 4, 0, 59}, // python
    {".cpy", 4, 0, 59}, // python
    {".gyp", 4, 0, 59}, // python
    {".gypi", 5, 0, 59}, // python
    {".pyi", 4, 0, 59}, // python
    {".qs", 3, 0, 60}, // qsharp
    {".r", 2, 0, 61}, // r
    {".rhistory", 9, 0, 61}, // r
    {".rmd", 4, 0, 61}, // r
    {".rprofile", 9, 0, 61}, // r
    {".rt", 3, 0, 61}, // r
    {".cshtml", 7, 0, 62}, // razor
    {".redis", 6, 0, 63}, // redis
    {".rst", 4, 0, 65}, // restructuredtext
    {".rb", 3, 0, 66}, // ruby
    {".rbx", 4, 0, 66}, // ruby
    {".rjs", 4, 0, 66}, // ruby
    {".gemspec", 8, 0, 66}, // ruby
    {".pp", 3, 0, 66}, // ruby
    {"rakefile", 8, 1, 66}, // ruby
    {"gemfile", 7, 1, 66}, // ruby
    {".rs", 3, 0, 67}, // rust
    {".rlib", 5, 0, 67}, // rust
    {".sb", 3, 0, 68}, // sb
    {".scala", 6, 0, 69}, // scala
    {".sc", 3, 0, 69}, // scala
    {".sbt", 4, 0, 69}, // scala
    {".scm", 4, 0, 70}, // scheme
    {".ss", 3, 0, 70}, // scheme
    {".sch", 4, 0, 70}, // scheme
    {".rkt", 4, 0, 70}, // scheme
    {".scss", 5, 0, 71}, // scss
    {".sh", 3, 0, 72}, // shell
    {".bash", 5, 0, 72}, // shell
    {".zsh", 4, 0, 72}, // shell
    {".ksh", 4, 0, 72}, // shell
    {".bashrc", 7, 1, 72}, // shell
    {".bash_profile", 13, 1, 72}, // shell
    {".bash_aliases", 13, 1, 72}, // shell
    {".bash_logout", 12, 1, 72}, // shell
    {".profile", 8, 1, 72}, // shell
    {".zshrc", 6, 1, 72}, // shell
    {".zshenv", 7, 1, 72}, // shell
    {".zprofile", 9, 1, 72}, // shell
    {".kshrc", 6, 1, 72}, // shell
    {".sol", 4, 0, 73}, // sol
    {".aes", 4, 0, 74}, // aes
    {".rq", 3, 0, 75}, // sparql
    {".sql", 4, 0, 76}, // sql
    {".st", 3, 0, 77}, // st
    {".iecst", 6, 0, 77}, // st
    {".iecplc", 7, 0, 77}, // st
    {".lc3lib", 7, 0, 77}, // st
    {".tcpou", 6, 0, 77}, // st
    {".tcdut", 6, 0, 77}, // st
    {".tcgvl", 6, 0, 77}, // st
    {".tcio", 5, 0, 77}, // st
    {".swift", 6, 0, 78}, // swift
    {".sv", 3, 0, 79}, // systemverilog
    {".svh", 4, 0, 79}, // systemverilog
    {".v", 2, 0, 80}, // verilog
    {".vh", 3, 0, 80}, // verilog
    {".tcl", 4, 0, 81}, // tcl
    {".twig", 5, 0, 82}, // twig
    {".ts", 3, 0, 83}, // typescript
    {".tsx", 4, 0, 83}, // typescript
    {".cts", 4, 0, 83}, // typescript
    {".mts", 4, 0, 83}, // typescript
    {".tsp", 4, 0, 84}, // typespec
    {".vb", 3, 0, 85}, // vb
    {".wgsl", 5, 0, 86}, // wgsl
    {".xml", 4, 0, 87}, // xml
    {".xsd", 4, 0, 87}, // xml
    {".dtd", 4, 0, 87}, // xml
    {".ascx", 5, 0, 87}, // xml
    {".csproj", 7, 0, 87}, // xml
    {".config", 7, 0, 87}, // xml
    {".props", 6, 0, 87}, // xml
    {".targets", 8, 0, 87}, // xml
    {".wxi", 4, 0, 87}, // xml
    {".wxl", 4, 0, 87}, // xml
    {".wxs", 4, 0, 87}, // xml
    {".xaml", 5, 0, 87}, // xml
    {".svg", 4, 0, 87}, // xml
    {".svgz", 5, 0, 87}, // xml
    {".opf", 4, 0, 87}, // xml
    {".xslt", 5, 0, 87}, // xml
    {".xsl", 4, 0, 87}, // xml
    {".yaml", 5, 0, 88}, // yaml
    {".yml", 4, 0, 88}, // yaml
    {".cmake", 6, 0, 89}, // cmake
    {".cmake.in", 9, 0, 89}, // cmake
    {"cmakelists.txt", 14, 1, 89}, // cmake
    {".json", 5, 0, 90}, // json
    {".jsonc", 6, 0, 90}, // json
    {".bowerrc", 8, 0, 90}, // json
    {".jshintrc", 9, 0, 90}, // json
    {".jscsrc", 7, 0, 90}, // json
    {".eslintrc", 9, 0, 90}, // json
    {".babelrc", 8, 0, 90}, // json
    {".har", 4, 0, 90}, // json
    {".mk", 3, 0, 91}, // makefile
    {".mak", 4, 0, 91}, // makefile
    {"makefile", 8, 1, 91}, // makefile
    {"makefile", 8, 1, 91}, // makefile
    {"gnumakefile", 11, 1, 91}, // makefile
    {".txt", 4, 0, 92}, // plaintext
    {".toml", 5, 0, 93}, // toml
    {"cargo.lock", 10, 1, 93}, // toml
    {"uv.lock", 7, 1, 93}, // toml
    {"poetry.lock", 11, 1, 93}, // toml
    {".zig", 4, 0, 94}, // zig
    {".zon", 4, 0, 94}, // zig
};
const uint32_t bk_grammar_files_count = sizeof(bk_grammar_files) / sizeof(bk_grammar_files[0]);

const grammar_inside bk_grammar_insides[] = {
    {28, 42}, // graphql: markdown
    {28, 12}, // graphql: css
    {28, 34}, // graphql: javascript
    {29, 34}, // handlebars: javascript
    {29, 12}, // handlebars: css
    {29, 90}, // handlebars: json
    {29, 83}, // handlebars: typescript
    {29, 71}, // handlebars: scss
    {29, 37}, // handlebars: less
    {31, 34}, // html: javascript
    {31, 12}, // html: css
    {31, 90}, // html: json
    {31, 83}, // html: typescript
    {31, 71}, // html: scss
    {31, 37}, // html: less
    {37, 34}, // less: javascript
    {42, 12}, // markdown: css
    {42, 34}, // markdown: javascript
    {43, 88}, // mdx: yaml
    {43, 34}, // mdx: javascript
    {52, 34}, // php: javascript
    {52, 12}, // php: css
    {52, 90}, // php: json
    {52, 83}, // php: typescript
    {52, 71}, // php: scss
    {52, 37}, // php: less
    {54, 34}, // postiats: javascript
    {62, 34}, // razor: javascript
    {62, 12}, // razor: css
    {62, 90}, // razor: json
    {62, 83}, // razor: typescript
    {62, 71}, // razor: scss
    {62, 37}, // razor: less
    {82, 34}, // twig: javascript
    {82, 12}, // twig: css
    {82, 90}, // twig: json
    {82, 83}, // twig: typescript
    {82, 71}, // twig: scss
    {82, 37}, // twig: less
};
const uint32_t bk_grammar_insides_count = sizeof(bk_grammar_insides) / sizeof(bk_grammar_insides[0]);

// These may have any other one.
const uint32_t bk_grammars_open[] = {
    42, // markdown
    43, // mdx
};
const uint32_t bk_grammars_open_count = sizeof(bk_grammars_open) / sizeof(bk_grammars_open[0]);

const grammar_first_lines bk_grammar_lines = {
    .javascript = 34,
    .python = 59,
    .shell = 72,
    .xml = 87,
    .makefile = 91,
};
