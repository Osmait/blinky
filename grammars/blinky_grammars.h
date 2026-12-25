// The grammars of monaco-editor 0.57.0, and the ones of oracle/own. Written by
// oracle/grammars-write.mjs.
//
// Each one is data that never changes. An app links only the ones that it names.
#ifndef BLINKY_GRAMMARS_H
#define BLINKY_GRAMMARS_H

#include <blinky.h>

#ifdef __cplusplus
extern "C" {
#endif

const blk_grammar *blk_grammar_abap(void);
const blk_grammar *blk_grammar_apex(void);
const blk_grammar *blk_grammar_azcli(void);
const blk_grammar *blk_grammar_bat(void);
const blk_grammar *blk_grammar_bicep(void);
const blk_grammar *blk_grammar_cameligo(void);
const blk_grammar *blk_grammar_clojure(void);
const blk_grammar *blk_grammar_coffeescript(void);
const blk_grammar *blk_grammar_c(void);
const blk_grammar *blk_grammar_cpp(void);
const blk_grammar *blk_grammar_csharp(void);
const blk_grammar *blk_grammar_csp(void);
const blk_grammar *blk_grammar_css(void);
const blk_grammar *blk_grammar_cypher(void);
const blk_grammar *blk_grammar_dart(void);
const blk_grammar *blk_grammar_dockerfile(void);
const blk_grammar *blk_grammar_ecl(void);
const blk_grammar *blk_grammar_elixir(void);
const blk_grammar *blk_grammar_flow9(void);
const blk_grammar *blk_grammar_freemarker2(void);
const blk_grammar *blk_grammar_freemarker2_tag_angle_interpolation_dollar(void);
const blk_grammar *blk_grammar_freemarker2_tag_bracket_interpolation_dollar(void);
const blk_grammar *blk_grammar_freemarker2_tag_angle_interpolation_bracket(void);
const blk_grammar *blk_grammar_freemarker2_tag_bracket_interpolation_bracket(void);
const blk_grammar *blk_grammar_freemarker2_tag_auto_interpolation_dollar(void);
const blk_grammar *blk_grammar_freemarker2_tag_auto_interpolation_bracket(void);
const blk_grammar *blk_grammar_fsharp(void);
const blk_grammar *blk_grammar_go(void);
const blk_grammar *blk_grammar_graphql(void);
const blk_grammar *blk_grammar_handlebars(void);
const blk_grammar *blk_grammar_hcl(void);
const blk_grammar *blk_grammar_html(void);
const blk_grammar *blk_grammar_ini(void);
const blk_grammar *blk_grammar_java(void);
const blk_grammar *blk_grammar_javascript(void);
const blk_grammar *blk_grammar_julia(void);
const blk_grammar *blk_grammar_kotlin(void);
const blk_grammar *blk_grammar_less(void);
const blk_grammar *blk_grammar_lexon(void);
const blk_grammar *blk_grammar_liquid(void);
const blk_grammar *blk_grammar_lua(void);
const blk_grammar *blk_grammar_m3(void);
const blk_grammar *blk_grammar_markdown(void);
const blk_grammar *blk_grammar_mdx(void);
const blk_grammar *blk_grammar_mips(void);
const blk_grammar *blk_grammar_msdax(void);
const blk_grammar *blk_grammar_mysql(void);
const blk_grammar *blk_grammar_objective_c(void);
const blk_grammar *blk_grammar_pascal(void);
const blk_grammar *blk_grammar_pascaligo(void);
const blk_grammar *blk_grammar_perl(void);
const blk_grammar *blk_grammar_pgsql(void);
const blk_grammar *blk_grammar_php(void);
const blk_grammar *blk_grammar_pla(void);
const blk_grammar *blk_grammar_postiats(void);
const blk_grammar *blk_grammar_powerquery(void);
const blk_grammar *blk_grammar_powershell(void);
const blk_grammar *blk_grammar_proto(void);
const blk_grammar *blk_grammar_pug(void);
const blk_grammar *blk_grammar_python(void);
const blk_grammar *blk_grammar_qsharp(void);
const blk_grammar *blk_grammar_r(void);
const blk_grammar *blk_grammar_razor(void);
const blk_grammar *blk_grammar_redis(void);
const blk_grammar *blk_grammar_redshift(void);
const blk_grammar *blk_grammar_restructuredtext(void);
const blk_grammar *blk_grammar_ruby(void);
const blk_grammar *blk_grammar_rust(void);
const blk_grammar *blk_grammar_sb(void);
const blk_grammar *blk_grammar_scala(void);
const blk_grammar *blk_grammar_scheme(void);
const blk_grammar *blk_grammar_scss(void);
const blk_grammar *blk_grammar_shell(void);
const blk_grammar *blk_grammar_sol(void);
const blk_grammar *blk_grammar_aes(void);
const blk_grammar *blk_grammar_sparql(void);
const blk_grammar *blk_grammar_sql(void);
const blk_grammar *blk_grammar_st(void);
const blk_grammar *blk_grammar_swift(void);
const blk_grammar *blk_grammar_systemverilog(void);
const blk_grammar *blk_grammar_verilog(void);
const blk_grammar *blk_grammar_tcl(void);
const blk_grammar *blk_grammar_twig(void);
const blk_grammar *blk_grammar_typescript(void);
const blk_grammar *blk_grammar_typespec(void);
const blk_grammar *blk_grammar_vb(void);
const blk_grammar *blk_grammar_wgsl(void);
const blk_grammar *blk_grammar_xml(void);
const blk_grammar *blk_grammar_yaml(void);
const blk_grammar *blk_grammar_cmake(void);
const blk_grammar *blk_grammar_json(void);
const blk_grammar *blk_grammar_makefile(void);
const blk_grammar *blk_grammar_plaintext(void);
const blk_grammar *blk_grammar_toml(void);
const blk_grammar *blk_grammar_zig(void);

// All of them, in the order of above. It says how many there are, also if they do not fit. An app
// that calls it links the data of every language, about 1 MiB.
uint32_t blk_grammars_all(const blk_grammar **grammars, uint32_t grammars_max);

// The ones that a file needs, so an app loads a few and not all: it takes less than a millisecond
// and some KiB for most languages, and not 50 ms and 7 MiB. The first one is the language of the
// file, as `blk_lexer_language_of_file` says it, and so its number is 0 after
// `blk_languages_create` with this list. After it are the ones that go inside of it. In Markdown and
// MDX that is all of them, with the ones that they name first.
//
// It says how many there are, also if they do not fit, and 0 if nobody knows the file. In a page, a
// script of an unusual type, as `text/x-python`, has no colours. It links the data of every language.
uint32_t blk_grammars_of_file(const uint8_t *path, uint64_t path_bytes, const uint8_t *first_line,
    uint64_t first_line_bytes, const blk_grammar **grammars, uint32_t grammars_max);

#ifdef __cplusplus
}
#endif
#endif
