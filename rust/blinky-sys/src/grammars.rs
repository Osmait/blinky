// Written by `tools/rust` from `grammars/blinky_grammars.h`. Do not edit it.
use crate::core::blk_grammar;
use alloc::vec::Vec;

extern "C" {
    #[cfg(feature = "lang-abap")]
    pub fn blk_grammar_abap() -> *const blk_grammar;
    #[cfg(feature = "lang-apex")]
    pub fn blk_grammar_apex() -> *const blk_grammar;
    #[cfg(feature = "lang-azcli")]
    pub fn blk_grammar_azcli() -> *const blk_grammar;
    #[cfg(feature = "lang-bat")]
    pub fn blk_grammar_bat() -> *const blk_grammar;
    #[cfg(feature = "lang-bicep")]
    pub fn blk_grammar_bicep() -> *const blk_grammar;
    #[cfg(feature = "lang-cameligo")]
    pub fn blk_grammar_cameligo() -> *const blk_grammar;
    #[cfg(feature = "lang-clojure")]
    pub fn blk_grammar_clojure() -> *const blk_grammar;
    #[cfg(feature = "lang-coffeescript")]
    pub fn blk_grammar_coffeescript() -> *const blk_grammar;
    #[cfg(feature = "lang-c")]
    pub fn blk_grammar_c() -> *const blk_grammar;
    #[cfg(feature = "lang-cpp")]
    pub fn blk_grammar_cpp() -> *const blk_grammar;
    #[cfg(feature = "lang-csharp")]
    pub fn blk_grammar_csharp() -> *const blk_grammar;
    #[cfg(feature = "lang-csp")]
    pub fn blk_grammar_csp() -> *const blk_grammar;
    #[cfg(feature = "lang-css")]
    pub fn blk_grammar_css() -> *const blk_grammar;
    #[cfg(feature = "lang-cypher")]
    pub fn blk_grammar_cypher() -> *const blk_grammar;
    #[cfg(feature = "lang-dart")]
    pub fn blk_grammar_dart() -> *const blk_grammar;
    #[cfg(feature = "lang-dockerfile")]
    pub fn blk_grammar_dockerfile() -> *const blk_grammar;
    #[cfg(feature = "lang-ecl")]
    pub fn blk_grammar_ecl() -> *const blk_grammar;
    #[cfg(feature = "lang-elixir")]
    pub fn blk_grammar_elixir() -> *const blk_grammar;
    #[cfg(feature = "lang-flow9")]
    pub fn blk_grammar_flow9() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2_tag_angle_interpolation_dollar() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2_tag_bracket_interpolation_dollar() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2_tag_angle_interpolation_bracket() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2_tag_bracket_interpolation_bracket() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2_tag_auto_interpolation_dollar() -> *const blk_grammar;
    #[cfg(feature = "lang-freemarker2")]
    pub fn blk_grammar_freemarker2_tag_auto_interpolation_bracket() -> *const blk_grammar;
    #[cfg(feature = "lang-fsharp")]
    pub fn blk_grammar_fsharp() -> *const blk_grammar;
    #[cfg(feature = "lang-go")]
    pub fn blk_grammar_go() -> *const blk_grammar;
    #[cfg(feature = "lang-graphql")]
    pub fn blk_grammar_graphql() -> *const blk_grammar;
    #[cfg(feature = "lang-handlebars")]
    pub fn blk_grammar_handlebars() -> *const blk_grammar;
    #[cfg(feature = "lang-hcl")]
    pub fn blk_grammar_hcl() -> *const blk_grammar;
    #[cfg(feature = "lang-html")]
    pub fn blk_grammar_html() -> *const blk_grammar;
    #[cfg(feature = "lang-ini")]
    pub fn blk_grammar_ini() -> *const blk_grammar;
    #[cfg(feature = "lang-java")]
    pub fn blk_grammar_java() -> *const blk_grammar;
    #[cfg(feature = "lang-javascript")]
    pub fn blk_grammar_javascript() -> *const blk_grammar;
    #[cfg(feature = "lang-julia")]
    pub fn blk_grammar_julia() -> *const blk_grammar;
    #[cfg(feature = "lang-kotlin")]
    pub fn blk_grammar_kotlin() -> *const blk_grammar;
    #[cfg(feature = "lang-less")]
    pub fn blk_grammar_less() -> *const blk_grammar;
    #[cfg(feature = "lang-lexon")]
    pub fn blk_grammar_lexon() -> *const blk_grammar;
    #[cfg(feature = "lang-liquid")]
    pub fn blk_grammar_liquid() -> *const blk_grammar;
    #[cfg(feature = "lang-lua")]
    pub fn blk_grammar_lua() -> *const blk_grammar;
    #[cfg(feature = "lang-m3")]
    pub fn blk_grammar_m3() -> *const blk_grammar;
    #[cfg(feature = "lang-markdown")]
    pub fn blk_grammar_markdown() -> *const blk_grammar;
    #[cfg(feature = "lang-mdx")]
    pub fn blk_grammar_mdx() -> *const blk_grammar;
    #[cfg(feature = "lang-mips")]
    pub fn blk_grammar_mips() -> *const blk_grammar;
    #[cfg(feature = "lang-msdax")]
    pub fn blk_grammar_msdax() -> *const blk_grammar;
    #[cfg(feature = "lang-mysql")]
    pub fn blk_grammar_mysql() -> *const blk_grammar;
    #[cfg(feature = "lang-objective_c")]
    pub fn blk_grammar_objective_c() -> *const blk_grammar;
    #[cfg(feature = "lang-pascal")]
    pub fn blk_grammar_pascal() -> *const blk_grammar;
    #[cfg(feature = "lang-pascaligo")]
    pub fn blk_grammar_pascaligo() -> *const blk_grammar;
    #[cfg(feature = "lang-perl")]
    pub fn blk_grammar_perl() -> *const blk_grammar;
    #[cfg(feature = "lang-pgsql")]
    pub fn blk_grammar_pgsql() -> *const blk_grammar;
    #[cfg(feature = "lang-php")]
    pub fn blk_grammar_php() -> *const blk_grammar;
    #[cfg(feature = "lang-pla")]
    pub fn blk_grammar_pla() -> *const blk_grammar;
    #[cfg(feature = "lang-postiats")]
    pub fn blk_grammar_postiats() -> *const blk_grammar;
    #[cfg(feature = "lang-powerquery")]
    pub fn blk_grammar_powerquery() -> *const blk_grammar;
    #[cfg(feature = "lang-powershell")]
    pub fn blk_grammar_powershell() -> *const blk_grammar;
    #[cfg(feature = "lang-proto")]
    pub fn blk_grammar_proto() -> *const blk_grammar;
    #[cfg(feature = "lang-pug")]
    pub fn blk_grammar_pug() -> *const blk_grammar;
    #[cfg(feature = "lang-python")]
    pub fn blk_grammar_python() -> *const blk_grammar;
    #[cfg(feature = "lang-qsharp")]
    pub fn blk_grammar_qsharp() -> *const blk_grammar;
    #[cfg(feature = "lang-r")]
    pub fn blk_grammar_r() -> *const blk_grammar;
    #[cfg(feature = "lang-razor")]
    pub fn blk_grammar_razor() -> *const blk_grammar;
    #[cfg(feature = "lang-redis")]
    pub fn blk_grammar_redis() -> *const blk_grammar;
    #[cfg(feature = "lang-redshift")]
    pub fn blk_grammar_redshift() -> *const blk_grammar;
    #[cfg(feature = "lang-restructuredtext")]
    pub fn blk_grammar_restructuredtext() -> *const blk_grammar;
    #[cfg(feature = "lang-ruby")]
    pub fn blk_grammar_ruby() -> *const blk_grammar;
    #[cfg(feature = "lang-rust")]
    pub fn blk_grammar_rust() -> *const blk_grammar;
    #[cfg(feature = "lang-sb")]
    pub fn blk_grammar_sb() -> *const blk_grammar;
    #[cfg(feature = "lang-scala")]
    pub fn blk_grammar_scala() -> *const blk_grammar;
    #[cfg(feature = "lang-scheme")]
    pub fn blk_grammar_scheme() -> *const blk_grammar;
    #[cfg(feature = "lang-scss")]
    pub fn blk_grammar_scss() -> *const blk_grammar;
    #[cfg(feature = "lang-shell")]
    pub fn blk_grammar_shell() -> *const blk_grammar;
    #[cfg(feature = "lang-sol")]
    pub fn blk_grammar_sol() -> *const blk_grammar;
    #[cfg(feature = "lang-aes")]
    pub fn blk_grammar_aes() -> *const blk_grammar;
    #[cfg(feature = "lang-sparql")]
    pub fn blk_grammar_sparql() -> *const blk_grammar;
    #[cfg(feature = "lang-sql")]
    pub fn blk_grammar_sql() -> *const blk_grammar;
    #[cfg(feature = "lang-st")]
    pub fn blk_grammar_st() -> *const blk_grammar;
    #[cfg(feature = "lang-swift")]
    pub fn blk_grammar_swift() -> *const blk_grammar;
    #[cfg(feature = "lang-systemverilog")]
    pub fn blk_grammar_systemverilog() -> *const blk_grammar;
    #[cfg(feature = "lang-verilog")]
    pub fn blk_grammar_verilog() -> *const blk_grammar;
    #[cfg(feature = "lang-tcl")]
    pub fn blk_grammar_tcl() -> *const blk_grammar;
    #[cfg(feature = "lang-twig")]
    pub fn blk_grammar_twig() -> *const blk_grammar;
    #[cfg(feature = "lang-typescript")]
    pub fn blk_grammar_typescript() -> *const blk_grammar;
    #[cfg(feature = "lang-typespec")]
    pub fn blk_grammar_typespec() -> *const blk_grammar;
    #[cfg(feature = "lang-vb")]
    pub fn blk_grammar_vb() -> *const blk_grammar;
    #[cfg(feature = "lang-wgsl")]
    pub fn blk_grammar_wgsl() -> *const blk_grammar;
    #[cfg(feature = "lang-xml")]
    pub fn blk_grammar_xml() -> *const blk_grammar;
    #[cfg(feature = "lang-yaml")]
    pub fn blk_grammar_yaml() -> *const blk_grammar;
    #[cfg(feature = "lang-cmake")]
    pub fn blk_grammar_cmake() -> *const blk_grammar;
    #[cfg(feature = "lang-json")]
    pub fn blk_grammar_json() -> *const blk_grammar;
    #[cfg(feature = "lang-makefile")]
    pub fn blk_grammar_makefile() -> *const blk_grammar;
    #[cfg(feature = "lang-plaintext")]
    pub fn blk_grammar_plaintext() -> *const blk_grammar;
    #[cfg(feature = "lang-toml")]
    pub fn blk_grammar_toml() -> *const blk_grammar;
    #[cfg(feature = "lang-zig")]
    pub fn blk_grammar_zig() -> *const blk_grammar;
}

/// The grammars that were compiled, one for each `lang-...` feature.
pub fn grammars() -> Vec<*const blk_grammar> {
    let all: &[unsafe extern "C" fn() -> *const blk_grammar] = &[
        #[cfg(feature = "lang-abap")]
        blk_grammar_abap,
        #[cfg(feature = "lang-apex")]
        blk_grammar_apex,
        #[cfg(feature = "lang-azcli")]
        blk_grammar_azcli,
        #[cfg(feature = "lang-bat")]
        blk_grammar_bat,
        #[cfg(feature = "lang-bicep")]
        blk_grammar_bicep,
        #[cfg(feature = "lang-cameligo")]
        blk_grammar_cameligo,
        #[cfg(feature = "lang-clojure")]
        blk_grammar_clojure,
        #[cfg(feature = "lang-coffeescript")]
        blk_grammar_coffeescript,
        #[cfg(feature = "lang-c")]
        blk_grammar_c,
        #[cfg(feature = "lang-cpp")]
        blk_grammar_cpp,
        #[cfg(feature = "lang-csharp")]
        blk_grammar_csharp,
        #[cfg(feature = "lang-csp")]
        blk_grammar_csp,
        #[cfg(feature = "lang-css")]
        blk_grammar_css,
        #[cfg(feature = "lang-cypher")]
        blk_grammar_cypher,
        #[cfg(feature = "lang-dart")]
        blk_grammar_dart,
        #[cfg(feature = "lang-dockerfile")]
        blk_grammar_dockerfile,
        #[cfg(feature = "lang-ecl")]
        blk_grammar_ecl,
        #[cfg(feature = "lang-elixir")]
        blk_grammar_elixir,
        #[cfg(feature = "lang-flow9")]
        blk_grammar_flow9,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2_tag_angle_interpolation_dollar,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2_tag_bracket_interpolation_dollar,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2_tag_angle_interpolation_bracket,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2_tag_bracket_interpolation_bracket,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2_tag_auto_interpolation_dollar,
        #[cfg(feature = "lang-freemarker2")]
        blk_grammar_freemarker2_tag_auto_interpolation_bracket,
        #[cfg(feature = "lang-fsharp")]
        blk_grammar_fsharp,
        #[cfg(feature = "lang-go")]
        blk_grammar_go,
        #[cfg(feature = "lang-graphql")]
        blk_grammar_graphql,
        #[cfg(feature = "lang-handlebars")]
        blk_grammar_handlebars,
        #[cfg(feature = "lang-hcl")]
        blk_grammar_hcl,
        #[cfg(feature = "lang-html")]
        blk_grammar_html,
        #[cfg(feature = "lang-ini")]
        blk_grammar_ini,
        #[cfg(feature = "lang-java")]
        blk_grammar_java,
        #[cfg(feature = "lang-javascript")]
        blk_grammar_javascript,
        #[cfg(feature = "lang-julia")]
        blk_grammar_julia,
        #[cfg(feature = "lang-kotlin")]
        blk_grammar_kotlin,
        #[cfg(feature = "lang-less")]
        blk_grammar_less,
        #[cfg(feature = "lang-lexon")]
        blk_grammar_lexon,
        #[cfg(feature = "lang-liquid")]
        blk_grammar_liquid,
        #[cfg(feature = "lang-lua")]
        blk_grammar_lua,
        #[cfg(feature = "lang-m3")]
        blk_grammar_m3,
        #[cfg(feature = "lang-markdown")]
        blk_grammar_markdown,
        #[cfg(feature = "lang-mdx")]
        blk_grammar_mdx,
        #[cfg(feature = "lang-mips")]
        blk_grammar_mips,
        #[cfg(feature = "lang-msdax")]
        blk_grammar_msdax,
        #[cfg(feature = "lang-mysql")]
        blk_grammar_mysql,
        #[cfg(feature = "lang-objective_c")]
        blk_grammar_objective_c,
        #[cfg(feature = "lang-pascal")]
        blk_grammar_pascal,
        #[cfg(feature = "lang-pascaligo")]
        blk_grammar_pascaligo,
        #[cfg(feature = "lang-perl")]
        blk_grammar_perl,
        #[cfg(feature = "lang-pgsql")]
        blk_grammar_pgsql,
        #[cfg(feature = "lang-php")]
        blk_grammar_php,
        #[cfg(feature = "lang-pla")]
        blk_grammar_pla,
        #[cfg(feature = "lang-postiats")]
        blk_grammar_postiats,
        #[cfg(feature = "lang-powerquery")]
        blk_grammar_powerquery,
        #[cfg(feature = "lang-powershell")]
        blk_grammar_powershell,
        #[cfg(feature = "lang-proto")]
        blk_grammar_proto,
        #[cfg(feature = "lang-pug")]
        blk_grammar_pug,
        #[cfg(feature = "lang-python")]
        blk_grammar_python,
        #[cfg(feature = "lang-qsharp")]
        blk_grammar_qsharp,
        #[cfg(feature = "lang-r")]
        blk_grammar_r,
        #[cfg(feature = "lang-razor")]
        blk_grammar_razor,
        #[cfg(feature = "lang-redis")]
        blk_grammar_redis,
        #[cfg(feature = "lang-redshift")]
        blk_grammar_redshift,
        #[cfg(feature = "lang-restructuredtext")]
        blk_grammar_restructuredtext,
        #[cfg(feature = "lang-ruby")]
        blk_grammar_ruby,
        #[cfg(feature = "lang-rust")]
        blk_grammar_rust,
        #[cfg(feature = "lang-sb")]
        blk_grammar_sb,
        #[cfg(feature = "lang-scala")]
        blk_grammar_scala,
        #[cfg(feature = "lang-scheme")]
        blk_grammar_scheme,
        #[cfg(feature = "lang-scss")]
        blk_grammar_scss,
        #[cfg(feature = "lang-shell")]
        blk_grammar_shell,
        #[cfg(feature = "lang-sol")]
        blk_grammar_sol,
        #[cfg(feature = "lang-aes")]
        blk_grammar_aes,
        #[cfg(feature = "lang-sparql")]
        blk_grammar_sparql,
        #[cfg(feature = "lang-sql")]
        blk_grammar_sql,
        #[cfg(feature = "lang-st")]
        blk_grammar_st,
        #[cfg(feature = "lang-swift")]
        blk_grammar_swift,
        #[cfg(feature = "lang-systemverilog")]
        blk_grammar_systemverilog,
        #[cfg(feature = "lang-verilog")]
        blk_grammar_verilog,
        #[cfg(feature = "lang-tcl")]
        blk_grammar_tcl,
        #[cfg(feature = "lang-twig")]
        blk_grammar_twig,
        #[cfg(feature = "lang-typescript")]
        blk_grammar_typescript,
        #[cfg(feature = "lang-typespec")]
        blk_grammar_typespec,
        #[cfg(feature = "lang-vb")]
        blk_grammar_vb,
        #[cfg(feature = "lang-wgsl")]
        blk_grammar_wgsl,
        #[cfg(feature = "lang-xml")]
        blk_grammar_xml,
        #[cfg(feature = "lang-yaml")]
        blk_grammar_yaml,
        #[cfg(feature = "lang-cmake")]
        blk_grammar_cmake,
        #[cfg(feature = "lang-json")]
        blk_grammar_json,
        #[cfg(feature = "lang-makefile")]
        blk_grammar_makefile,
        #[cfg(feature = "lang-plaintext")]
        blk_grammar_plaintext,
        #[cfg(feature = "lang-toml")]
        blk_grammar_toml,
        #[cfg(feature = "lang-zig")]
        blk_grammar_zig,
    ];
    // SAFETY: each one answers data that never changes.
    all.iter().map(|one| unsafe { one() }).collect()
}
