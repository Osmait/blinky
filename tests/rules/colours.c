#include "rules/colours.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky_grammars.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef const blk_grammar *(*grammar_give)(void);

static const grammar_give grammars[] = {
    blk_grammar_abap,
    blk_grammar_apex,
    blk_grammar_azcli,
    blk_grammar_bat,
    blk_grammar_bicep,
    blk_grammar_cameligo,
    blk_grammar_clojure,
    blk_grammar_coffeescript,
    blk_grammar_c,
    blk_grammar_cpp,
    blk_grammar_csharp,
    blk_grammar_csp,
    blk_grammar_css,
    blk_grammar_cypher,
    blk_grammar_dart,
    blk_grammar_dockerfile,
    blk_grammar_ecl,
    blk_grammar_elixir,
    blk_grammar_flow9,
    blk_grammar_freemarker2,
    blk_grammar_freemarker2_tag_angle_interpolation_dollar,
    blk_grammar_freemarker2_tag_bracket_interpolation_dollar,
    blk_grammar_freemarker2_tag_angle_interpolation_bracket,
    blk_grammar_freemarker2_tag_bracket_interpolation_bracket,
    blk_grammar_freemarker2_tag_auto_interpolation_dollar,
    blk_grammar_freemarker2_tag_auto_interpolation_bracket,
    blk_grammar_fsharp,
    blk_grammar_go,
    blk_grammar_graphql,
    blk_grammar_handlebars,
    blk_grammar_hcl,
    blk_grammar_html,
    blk_grammar_ini,
    blk_grammar_java,
    blk_grammar_javascript,
    blk_grammar_julia,
    blk_grammar_kotlin,
    blk_grammar_less,
    blk_grammar_lexon,
    blk_grammar_liquid,
    blk_grammar_lua,
    blk_grammar_m3,
    blk_grammar_markdown,
    blk_grammar_mdx,
    blk_grammar_mips,
    blk_grammar_msdax,
    blk_grammar_mysql,
    blk_grammar_objective_c,
    blk_grammar_pascal,
    blk_grammar_pascaligo,
    blk_grammar_perl,
    blk_grammar_pgsql,
    blk_grammar_php,
    blk_grammar_pla,
    blk_grammar_plaintext,
    blk_grammar_postiats,
    blk_grammar_powerquery,
    blk_grammar_powershell,
    blk_grammar_proto,
    blk_grammar_pug,
    blk_grammar_python,
    blk_grammar_qsharp,
    blk_grammar_r,
    blk_grammar_razor,
    blk_grammar_redis,
    blk_grammar_redshift,
    blk_grammar_restructuredtext,
    blk_grammar_ruby,
    blk_grammar_rust,
    blk_grammar_sb,
    blk_grammar_scala,
    blk_grammar_scheme,
    blk_grammar_scss,
    blk_grammar_shell,
    blk_grammar_sol,
    blk_grammar_aes,
    blk_grammar_sparql,
    blk_grammar_sql,
    blk_grammar_st,
    blk_grammar_swift,
    blk_grammar_systemverilog,
    blk_grammar_verilog,
    blk_grammar_tcl,
    blk_grammar_twig,
    blk_grammar_typescript,
    blk_grammar_typespec,
    blk_grammar_vb,
    blk_grammar_wgsl,
    blk_grammar_xml,
    blk_grammar_yaml,
    blk_grammar_cmake,
    blk_grammar_json,
    blk_grammar_makefile,
    blk_grammar_toml,
    blk_grammar_zig,
};
#define GRAMMARS ((uint32_t)(sizeof(grammars) / sizeof(grammars[0])))

bk_languages *colours_languages(app_memory *memory) {
    const blk_grammar *all[GRAMMARS];
    for (uint32_t index = 0; index < GRAMMARS; index += 1) all[index] = grammars[index]();
    const blk_allocator allocator = app_allocator(memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, all, GRAMMARS, &languages) == BK_OK);
    return languages;
}

uint32_t colours_language(const bk_languages *languages, const char *name) {
    const bk_name wanted = {.text = (const uint8_t *)name, .size = (uint32_t)strlen(name)};
    for (uint32_t index = 0; index < languages->count; index += 1) {
        const bk_name each = bk_names_at(&languages->names, languages->languages[index].name);
        if (each.size != wanted.size || memcmp(each.text, name, each.size) != 0) continue;
        return index;
    }
    TEST_CHECK(0);
    return 0;
}

void colours_lexer(
    const bk_languages *languages, const bk_lexer_limits *limits, uint32_t place, bk_lexer *lexer) {
    static struct {
        void *memory; // Of the one before.
        uint64_t size;
    } places[COLOURS_LEXERS];
    TEST_CHECK(place < COLOURS_LEXERS);
    if (places[place].memory != NULL) bk_memory_allow(places[place].memory, places[place].size);
    free(places[place].memory);
    bk_arena arena = bk_arena_measure();
    (void)bk_lexer_create(&arena, languages, limits);
    const uint64_t size = arena.used_bytes;
    places[place].size = size;
    places[place].memory = aligned_alloc(64, (size_t)((size + 63U) / 64U * 64U));
    TEST_CHECK(places[place].memory != NULL);
    arena = bk_arena_open(places[place].memory, size);
    *lexer = bk_lexer_create(&arena, languages, limits);
    TEST_CHECK(arena.used_bytes == size);
    bk_lexer_clear(lexer);
}
