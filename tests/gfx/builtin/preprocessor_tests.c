// The WGSL preprocessor through gfx's private header, with sources served from memory. The Go engine's preprocessor
// tests, at 6986f91c, carried over, then the line map's.

#include "test.h"

#include "cog.h"
#include "gfx/builtin/gfx.h"

#include <stdio.h>
#include <string.h>

// ---- sources from memory

// A path and its text; a list of them ends at an empty one, and the first is the root.
struct file {
    const char *path, *text;
};

static cog_file_state serve(void *payload, const char *path, cog_bytes *text) {
    for (const struct file *f = payload; f->path; f++)
        if (strcmp(f->path, path) == 0) {
            *text = (cog_bytes){f->text, strlen(f->text)};
            return COG_FILE_READY;
        }
    return COG_FILE_NOT_FOUND;
}

static cog_wgsl *run(const struct file *files, const char *const *defines, uint32_t count) {
    return cog_wgsl_preprocess(files[0].path, (cog_bytes){files[0].text, strlen(files[0].text)}, defines, count,
                               serve, (void *)files);
}

// An array of type T and its count, as two arguments.
#define LIST(T, ...) (const T[]){__VA_ARGS__}, (uint32_t)(sizeof((const T[]){__VA_ARGS__}) / sizeof(T))

// Preprocesses a list of files, the first the root, with no defines or with the ones listed.
#define FILES(...) ((const struct file[]){__VA_ARGS__, {}})
#define PREPROCESS(files) run((files), nullptr, 0)
#define PREPROCESS_WITH(files, ...) run((files), LIST(char *, __VA_ARGS__))

// One source named s.wgsl.
#define ONE(text) FILES({"s.wgsl", (text)})

// Line n of the module, from 1, its trailing blanks trimmed or not; NULL past the end.
static const char *nth_line(const cog_wgsl *w, uint32_t n, bool trimmed) {
    static char line[4096];
    const char *at = w->text;
    for (uint32_t i = 1; at && i < n; i++) {
        at = strchr(at, '\n');
        if (at) at++;
    }
    if (!at || !*at) return nullptr;
    size_t len = strcspn(at, "\n");
    if (trimmed)
        while (len && (at[len - 1] == ' ' || at[len - 1] == '\t')) len--;
    snprintf(line, sizeof line, "%.*s", (int)len, at);
    return line;
}

static const char *line_of(const cog_wgsl *w, uint32_t n) {
    return nth_line(w, n, true);
}

static bool has(const cog_wgsl *w, const char *text) {
    return w->text && strstr(w->text, text);
}

static int count_of(const char *text, const char *needle) {
    int count = 0;
    for (const char *at = text; at && (at = strstr(at, needle)); at += strlen(needle)) count++;
    return count;
}

static uint32_t lines_in(const char *text) {
    uint32_t count = 0;
    for (const char *c = text; *c; c++) count += *c == '\n';
    return count + (*text && text[strlen(text) - 1] != '\n');
}

// Checks the module is these lines, each with its trailing blanks trimmed.
static void check_lines(const cog_wgsl *w, const char *const *want, uint32_t count) {
    CHECK_EQ_STR(nullptr, w->error);
    CHECK_EQ_UINT(count, w->line_count);
    for (uint32_t i = 0; i < count; i++) CHECK_EQ_STR(want[i], line_of(w, i + 1));
}
#define CHECK_LINES(w, ...) check_lines((w), LIST(char *, __VA_ARGS__))

static void check_locations(const cog_wgsl_location *got, uint32_t got_count, const cog_wgsl_location *want,
                            uint32_t count) {
    CHECK_EQ_UINT(count, got_count);
    for (uint32_t i = 0; i < count; i++) {
        CHECK_EQ_STR(want[i].source, got[i].source);
        CHECK_EQ_UINT(want[i].line, got[i].line);
    }
}

// Checks preprocessing failed with no output, at these lines, the failing one first.
static void check_error(const cog_wgsl *w, const cog_wgsl_location *at, uint32_t count) {
    CHECK(w->error != nullptr);
    CHECK_EQ_PTR(nullptr, w->text);
    CHECK_EQ_UINT(0, w->line_count);
    check_locations(w->at, w->at_count, at, count);
}
#define CHECK_ERROR(w, ...) check_error((w), LIST(cog_wgsl_location, __VA_ARGS__))
#define CHECK_ERROR_NOWHERE(w) check_error((w), nullptr, 0)

// Checks the error's #include lines, from the root down.
#define CHECK_CHAIN(w, ...) check_locations((w)->chain, (w)->chain_count, LIST(cog_wgsl_location, __VA_ARGS__))

static void check_message(const cog_wgsl *w, const char *part) {
    CHECK(w->error != nullptr);
    if (!strstr(w->error, part)) printf("    error: %s\n", w->error);
    CHECK(strstr(w->error, part) != nullptr);
}

// ---- comments, sigils and errors

// Comments blank to spaces rather than being deleted, so every line and column stays where it was.
TEST(preprocessing_keeps_lines_and_blanks_comments) {
    const char *source = "fn a() {} // trailing\n/* whole line */\nfn b() {} /* mid */ let x = 1;\n";
    cog_wgsl *w = PREPROCESS(ONE(source));
    CHECK_EQ_UINT(lines_in(source), w->line_count);
    CHECK_EQ_STR("fn a() {}            ", nth_line(w, 1, false));
    CHECK_EQ_STR("", line_of(w, 2));
    CHECK_EQ_STR("fn b() {}           let x = 1;", nth_line(w, 3, false));
    cog_wgsl_destroy(w);
}

// A block comment is always a comment, which makes it the reliable way to disable a region, directives too.
TEST(a_block_comment_disables_a_region_wholesale) {
    cog_wgsl *w = PREPROCESS(ONE("/*\n#if X\n#pragma once\n*/\nfn a() {}\n"));
    CHECK(w->text != nullptr);
    CHECK(!has(w, "pragma"));
    cog_wgsl_destroy(w);
}

// Position is measured after comments are blanked, so a directive behind a block comment is live.
TEST(position_is_measured_after_blanking) {
    cog_wgsl *w = PREPROCESS(ONE("/* c */ #if X\nfn cut() {}\n#endif\nfn keep() {}\n"));
    CHECK(!has(w, "fn cut"));
    CHECK(has(w, "fn keep"));
    cog_wgsl_destroy(w);
}

// Both sigils are one directive; //# keeps a source valid WGSL for editors.
TEST(both_sigils_are_one_directive) {
    cog_wgsl *w = PREPROCESS(ONE("  #if X\nfn cut() {}\n#endif\n"));
    CHECK(w->text && !has(w, "fn cut"));
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("  //#if X\nfn cut() {}\n//#endif\n"));
    CHECK(w->text && !has(w, "fn cut"));
    cog_wgsl_destroy(w);
}

// A line-start sigil followed by an unknown word fails at its line rather than in the device's lexer.
TEST(an_unknown_directive_names_the_word) {
    static const char *const cases[][2] = {
        {"#pragma once\n", "`#pragma`"},
        {"#includ ./x.wgsl\n", "`#includ`"},
        {"//#TODO\n", "`#TODO`"},
        {"# include x.wgsl\n", "no space"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_wgsl *w = PREPROCESS(ONE(cases[i][0]));
        CHECK_ERROR(w, {"s.wgsl", 1});
        check_message(w, cases[i][1]);
        check_message(w, "s.wgsl:1: ");
        cog_wgsl_destroy(w);
    }
}

// An editor's comment toggle leaves a directive inert.
TEST(commented_out_directives_are_inert) {
    cog_wgsl *w = PREPROCESS(ONE("// #if X\n// //#if X\nlet x = 1; //#todo\nfn a() {}\n"));
    CHECK(has(w, "fn a()"));
    CHECK(has(w, "let x = 1;"));
    cog_wgsl_destroy(w);
}

// The shader is named by its root and its defines, sorted by name, the last of a name winning: one root under two
// sets of defines is two shaders.
TEST(the_shader_is_named_with_its_defines) {
    cog_wgsl *w = PREPROCESS_WITH(ONE("#pragma once\n"), "SKIN", "N=4", "N=8");
    CHECK_EQ_STR("s.wgsl [N=8 SKIN]", w->shader);
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("#pragma once\n"));
    CHECK_EQ_STR("s.wgsl", w->shader);
    cog_wgsl_destroy(w);
}

// A define given with no legal spelling has no line, and the shader's name carries the defines.
TEST(a_malformed_define_is_an_error_with_no_line) {
    static const char *const cases[][2] = {
        {"", "empty name"},
        {"=4", "empty name"},
        {"A=x\ny", "\"A=x y\" contains a newline"},
        {"A\nB", "contains a newline"},
        {"N=", "\"N=\" has an empty value"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_wgsl *w = PREPROCESS_WITH(ONE("fn a() {}\n"), cases[i][0]);
        CHECK_ERROR_NOWHERE(w);
        check_message(w, cases[i][1]);
        CHECK(strncmp(w->shader, "s.wgsl [", 8) == 0);
        CHECK(!strchr(w->shader, '\n'));
        cog_wgsl_destroy(w);
    }
}

// ---- includes

// "./" and "../" are relative to the including source; anything else is a path as it is. The #include line blanks,
// so the module is the sum of its sources' lines.
TEST(an_include_resolves_both_path_forms) {
    cog_wgsl *w = PREPROCESS(FILES(
        {"builtin/model/scene.wgsl", "//#include ./pbr.wgsl\n//#include builtin/lib/frame.wgsl\nfn main() {}\n"},
        {"builtin/model/pbr.wgsl", "fn pbr() {}\n"}, {"builtin/lib/frame.wgsl", "fn frame() {}\n"}));
    CHECK_LINES(w, "", "fn pbr() {}", "", "fn frame() {}", "fn main() {}");
    cog_wgsl_destroy(w);
}

// The path reads to the end of the line, which composes with comments.
TEST(an_include_path_reads_to_the_end_of_the_line) {
    cog_wgsl *w = PREPROCESS(FILES({"a/root.wgsl", "#include ./pbr.wgsl // shared\n"}, {"a/pbr.wgsl", "fn pbr() {}\n"}));
    CHECK(has(w, "fn pbr()"));
    cog_wgsl_destroy(w);
}

// ".." is resolved before the lookup, which gets a clean path.
TEST(an_include_is_cleaned_before_the_lookup) {
    cog_wgsl *w = PREPROCESS(FILES({"a/b/root.wgsl", "#include ../lib/pbr.wgsl\n"},
                                   {"a/lib/pbr.wgsl", "fn pbr() {}\n"}));
    CHECK(has(w, "fn pbr()"));
    cog_wgsl_destroy(w);
    w = PREPROCESS(FILES({"cog:wgsl/lit", "#include ./x/../././scene\n"}, {"cog:wgsl/scene", "fn scene() {}\n"}));
    CHECK(has(w, "fn scene()"));
    cog_wgsl_destroy(w);
}

// The root of the paths is the only boundary, and climbing above it is an error naming the #include chain.
TEST(an_include_above_the_root_is_an_error) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#include ../outside.wgsl\n"}));
    CHECK_ERROR(w, {"root.wgsl", 1});
    check_message(w, "climbs above");
    cog_wgsl_destroy(w);
    w = PREPROCESS(FILES({"root.wgsl", "\n#include ./a/x.wgsl\n"}, {"a/x.wgsl", "#include ../../outside.wgsl\n"}));
    CHECK_ERROR(w, {"a/x.wgsl", 1});
    CHECK_CHAIN(w, {"root.wgsl", 2});
    check_message(w, "a/x.wgsl:1: #include \"../../outside.wgsl\" climbs above the root; included through root.wgsl:2");
    cog_wgsl_destroy(w);
}

TEST(an_empty_include_path_is_an_error) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#include\n"}));
    CHECK_ERROR(w, {"root.wgsl", 1});
    check_message(w, "empty path");
    cog_wgsl_destroy(w);
}

// A source is spliced once: WGSL rejects duplicate declarations, so splicing it twice would make every diamond a
// compile error.
TEST(a_diamond_include_splices_one_copy) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#include ./a.wgsl\n#include ./b.wgsl\n"},
                                   {"a.wgsl", "#include ./common.wgsl\nfn a() {}\n"},
                                   {"b.wgsl", "#include ./common.wgsl\nfn b() {}\n"},
                                   {"common.wgsl", "fn common() {}\n"}));
    CHECK_EQ_INT(1, count_of(w->text, "fn common()"));
    CHECK_EQ_UINT(7, w->line_count);
    cog_wgsl_destroy(w);
}

// A cycle is always a mistake, and going on would leave out whichever half it cut.
TEST(a_cycle_is_an_error_naming_the_chain) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#include ./a.wgsl\n"}, {"a.wgsl", "#include ./b.wgsl\n"},
                                   {"b.wgsl", "#include ./a.wgsl\n"}));
    CHECK_ERROR(w, {"b.wgsl", 1});
    CHECK_CHAIN(w, {"root.wgsl", 1}, {"a.wgsl", 1});
    check_message(w, "b.wgsl:1: #include cycle through \"a.wgsl\"; included through root.wgsl:1, a.wgsl:1");
    cog_wgsl_destroy(w);
}

TEST(a_missing_include_names_the_chain) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#include ./a.wgsl\n"}, {"a.wgsl", "#include ./gone.wgsl\n"}));
    CHECK_ERROR(w, {"a.wgsl", 1});
    CHECK_CHAIN(w, {"root.wgsl", 1});
    check_message(w, "\"gone.wgsl\" not found");
    cog_wgsl_destroy(w);
}

// A lookup that fails to read a source is told apart from one that has none, at the #include line with its chain.
static cog_file_state failing(void *, const char *, cog_bytes *) {
    return COG_FILE_FAILED;
}

TEST(a_failed_lookup_is_its_own_error_naming_the_chain) {
    const char *root = "\n#include ./a.wgsl\n";
    cog_wgsl *w = cog_wgsl_preprocess("root.wgsl", (cog_bytes){root, strlen(root)}, nullptr, 0, failing, nullptr);
    CHECK_ERROR(w, {"root.wgsl", 2});
    CHECK_EQ_STR("root.wgsl:2: #include \"a.wgsl\" could not be read", w->error);
    cog_wgsl_destroy(w);
}

// A sub-id names no directory: the root's own includes resolve against the part of its name before '#'.
TEST(a_sub_ids_root_resolves_against_the_part_before_its_label) {
    cog_wgsl *w = PREPROCESS(FILES({"shaders/lit.wgsl#A/B", "#include ./common.wgsl\n#include ../top.wgsl\n"},
                                   {"shaders/common.wgsl", "#include ./x#y.wgsl\n"}, {"shaders/x#y.wgsl", "fn xy() {}\n"},
                                   {"top.wgsl", "fn top() {}\n"}));
    CHECK_LINES(w, "", "", "fn xy() {}", "", "fn top() {}");
    cog_wgsl_destroy(w);
}

// The scan of a source's #include lines resolves each as preprocessing would, live or commented, and leaves out what
// preprocessing would refuse.
static void collect(void *payload, const char *path) {
    char *paths = payload;
    strcat(paths, path);
    strcat(paths, ";");
}

TEST(scanning_a_source_gives_its_include_paths_resolved) {
    char paths[256] = "";
    const char *text = "#include ./a.wgsl\n/* #include ./no.wgsl */\n//#include ../b.wgsl\n#include c.wgsl // c\n"
                       "#include ../../../above.wgsl\n#include\n#if X\n#include cog:wgsl/scene\n#endif\n";
    cog_wgsl_scan_includes("d/e/root.wgsl#L/M", true, (cog_bytes){text, strlen(text)}, collect, paths);
    CHECK_EQ_STR("d/e/a.wgsl;d/b.wgsl;c.wgsl;cog:wgsl/scene;", paths);
    paths[0] = '\0';
    cog_wgsl_scan_includes("d/e#f/x.wgsl", false, (cog_bytes){text, strlen(text)}, collect, paths);
    CHECK_EQ_STR("d/e#f/a.wgsl;d/b.wgsl;c.wgsl;cog:wgsl/scene;", paths);
}

// Each source is one lookup, so a lookup that layers its sources replaces one included source and keeps the rest.
static cog_file_state layered(void *payload, const char *path, cog_bytes *text) {
    const struct file *const *layers = payload;
    cog_file_state state = serve((void *)layers[0], path, text);
    return state == COG_FILE_READY ? state : serve((void *)layers[1], path, text);
}

TEST(includes_come_through_the_lookup_given) {
    const struct file *layers[] = {
        FILES({"builtin/a.wgsl", "fn game_a() {}\n"}),
        FILES({"builtin/a.wgsl", "fn stock_a() {}\n"}, {"builtin/b.wgsl", "fn stock_b() {}\n"}),
    };
    const char *root = "#include ./a.wgsl\n#include ./b.wgsl\n";
    cog_wgsl *w =
        cog_wgsl_preprocess("builtin/root.wgsl", (cog_bytes){root, strlen(root)}, nullptr, 0, layered, layers);
    CHECK(has(w, "fn game_a()"));
    CHECK(!has(w, "fn stock_a()"));
    CHECK(has(w, "fn stock_b()"));
    cog_wgsl_destroy(w);
}

// ---- #define and #const

// Every declaration is collected before any branch is chosen, so a #define below the #if that reads it counts.
TEST(declarations_are_collected_wherever_they_stand) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "//#if LATE\nfn kept() {}\n//#endif\n//#include ./tail.wgsl\n"},
                                   {"tail.wgsl", "//#define LATE\n"}));
    CHECK(has(w, "fn kept()"));
    cog_wgsl_destroy(w);
}

TEST(a_define_takes_a_bare_name) {
    cog_wgsl *w = PREPROCESS(ONE("#define A 1\n"));
    CHECK_ERROR(w, {"s.wgsl", 1});
    check_message(w, "never carries a value");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("\n#define\n"));
    CHECK_ERROR(w, {"s.wgsl", 2});
    cog_wgsl_destroy(w);
}

// A duplicate #define is silent: defining a flag again changes nothing.
TEST(a_duplicate_define_is_silent) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#define A\n#include ./a.wgsl\n//#if A\nfn kept() {}\n//#endif\n"},
                                   {"a.wgsl", "#define A\n"}));
    CHECK(has(w, "fn kept()"));
    cog_wgsl_destroy(w);
}

// A #const is declared exactly once across the sources, referenced or not.
TEST(a_const_declared_twice_is_an_error_at_both_lines) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#const N=16\n#include ./a.wgsl\n"}, {"a.wgsl", "\n#const N=4\n"}));
    CHECK_ERROR(w, {"a.wgsl", 2}, {"root.wgsl", 1});
    CHECK_CHAIN(w, {"root.wgsl", 2});
    check_message(w, "declared twice");
    cog_wgsl_destroy(w);
}

TEST(a_const_with_no_value_or_name_is_an_error) {
    static const char *const cases[] = {"#const N\n", "#const N=\n", "#const N= \n", "#const =16\n", "#const A B=1\n"};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_wgsl *w = PREPROCESS(ONE(cases[i]));
        CHECK_ERROR(w, {"s.wgsl", 1});
        cog_wgsl_destroy(w);
    }
}

// Defines and consts share one namespace, in the sources and in the defines given alike.
TEST(defines_and_consts_share_one_namespace) {
    cog_wgsl *w = PREPROCESS(ONE("#define N\n#const N=16\n"));
    CHECK_ERROR(w, {"s.wgsl", 2}, {"s.wgsl", 1});
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("#const N=16\n#define N\n"));
    CHECK_ERROR(w, {"s.wgsl", 2}, {"s.wgsl", 1});
    cog_wgsl_destroy(w);
    // A define given has no line: the error is at the declaration.
    w = PREPROCESS_WITH(ONE("#const N=16\nfn a() {}\n"), "N");
    CHECK_ERROR(w, {"s.wgsl", 1});
    check_message(w, "given as a flag but declared as a const");
    cog_wgsl_destroy(w);
    w = PREPROCESS_WITH(ONE("#define N\nfn a() {}\n"), "N=4");
    CHECK_ERROR(w, {"s.wgsl", 1});
    check_message(w, "given a value but declared as a define");
    cog_wgsl_destroy(w);
}

// A #const becomes a WGSL const on its own line, so the line count holds. The value is text, never interpreted.
TEST(a_const_becomes_a_wgsl_const_in_place) {
    cog_wgsl *w = PREPROCESS(ONE("//#const SCENE_MAX_LIGHTS=16\n  //#const F0=vec3<f32>(0.04, 0.04, 0.04)\nfn a() {}\n"));
    CHECK_EQ_UINT(3, w->line_count);
    CHECK_EQ_STR("const SCENE_MAX_LIGHTS = 16;", line_of(w, 1));
    CHECK_EQ_STR("  const F0 = vec3<f32>(0.04, 0.04, 0.04);", line_of(w, 2));
    cog_wgsl_destroy(w);
}

// A value given overrides the #const of its name and introduces no name a source does not declare.
TEST(a_value_overrides_the_const_and_never_introduces_a_name) {
    cog_wgsl *w = PREPROCESS_WITH(ONE("//#const N=16\nfn a() {}\n"), "N=4", "NOBODY_DECLARES_THIS=1");
    CHECK(has(w, "const N = 4;"));
    CHECK(!has(w, "NOBODY_DECLARES_THIS"));
    cog_wgsl_destroy(w);
}

// A value given is WGSL text kept as written: 16 and 16u stay distinct.
TEST(a_value_given_is_kept_as_written) {
    cog_wgsl *w = PREPROCESS_WITH(ONE("\n#const N=4\nfn a() {}\n"), "N=16u");
    CHECK_EQ_STR("const N = 16u;", line_of(w, 2));
    cog_wgsl_destroy(w);
    w = PREPROCESS_WITH(ONE("\n#const N=4\nfn a() {}\n"), "N=16");
    CHECK_EQ_STR("const N = 16;", line_of(w, 2));
    CHECK_EQ_UINT(3, w->line_count);
    cog_wgsl_destroy(w);
}

// ---- conditionals

// One source under two sets of defines declares two sets of bindings, both in as many lines as the source.
TEST(a_conditional_cuts_wherever_it_is_asked) {
    const char *source = "//#if SKIN\n"
                         "@group(0) @binding(2) var<storage, read> poses: array<vec4<f32>>;\n"
                         "//#endif\n"
                         "struct VertexIn {\n"
                         "    @location(0) position: vec3<f32>,\n"
                         "//#if SKIN\n"
                         "    @location(6) joints: vec4<u32>,\n"
                         "//#endif\n"
                         "}\n"
                         "fn deform() -> f32 {\n"
                         "//#if SKIN\n"
                         "    return 1.0;\n"
                         "//#else\n"
                         "    return 0.0;\n"
                         "//#endif\n"
                         "}\n";
    cog_wgsl *off = PREPROCESS(ONE(source));
    cog_wgsl *on = PREPROCESS_WITH(ONE(source), "SKIN");
    CHECK_EQ_UINT(lines_in(source), off->line_count);
    CHECK_EQ_UINT(lines_in(source), on->line_count);
    CHECK(!has(off, "poses") && !has(off, "joints"));
    CHECK(has(off, "return 0.0;") && !has(off, "return 1.0;"));
    CHECK(has(on, "poses") && has(on, "joints") && has(on, "return 1.0;") && !has(on, "return 0.0;"));
    cog_wgsl_destroy(off);
    cog_wgsl_destroy(on);
}

// & and | have no precedence between them, so mixing them at one level is an error at its line.
TEST(mixed_operators_must_be_parenthesised) {
    cog_wgsl *w = PREPROCESS(ONE("fn a() {}\n//#if A | B & C\n//#endif\n"));
    CHECK_ERROR(w, {"s.wgsl", 2});
    check_message(w, "parentheses");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("//#if X\n//#elif A & B | C\n//#endif\n"));
    CHECK_ERROR(w, {"s.wgsl", 2});
    check_message(w, "parentheses");
    cog_wgsl_destroy(w);
    static const char *const fine[] = {"//#if A | (B & C)\nfn a() {}\n//#endif\n", "//#if (A | B) & C\n//#endif\n",
                                       "//#if !A & B\n//#endif\n", "//#if !(A | B)\n//#endif\n", "//#if A\n//#endif\n"};
    for (size_t i = 0; i < sizeof fine / sizeof *fine; i++) {
        w = PREPROCESS(ONE(fine[i]));
        CHECK_EQ_STR(nullptr, w->error);
        cog_wgsl_destroy(w);
    }
}

TEST(conditions_evaluate_over_the_defines) {
    static const struct {
        const char *source;
        const char *defines[3];
        bool kept;
    } cases[] = {
        {"//#if A\nfn kept() {}\n//#endif\n", {"A"}, true},
        {"//#if A\nfn kept() {}\n//#endif\n", {}, false},
        {"//#if !A\nfn kept() {}\n//#endif\n", {}, true},
        {"//#if A & B\nfn kept() {}\n//#endif\n", {"A"}, false},
        {"//#if A & B\nfn kept() {}\n//#endif\n", {"A", "B"}, true},
        {"//#if A | B\nfn kept() {}\n//#endif\n", {"B"}, true},
        {"//#if SKIN | MORPH\nfn kept() {}\n//#endif\n", {}, false},
        {"//#if !A & B\nfn kept() {}\n//#endif\n", {"B"}, true},
        {"//#if A | (B & C)\nfn kept() {}\n//#endif\n", {"B", "C"}, true},
        {"//#if (A | B) & C\nfn kept() {}\n//#endif\n", {"A"}, false},
        {"//#if !!A\nfn kept() {}\n//#endif\n", {"A"}, true},
        {"//#if !(A & (B | !C))\nfn kept() {}\n//#endif\n", {"A", "C"}, true},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        uint32_t count = 0;
        while (count < 3 && cases[i].defines[count]) count++;
        cog_wgsl *w = run(ONE(cases[i].source), cases[i].defines, count);
        CHECK_EQ_STR(nullptr, w->error);
        if (has(w, "fn kept()") != cases[i].kept) printf("    case %zu: %s", i, cases[i].source);
        CHECK(has(w, "fn kept()") == cases[i].kept);
        cog_wgsl_destroy(w);
    }
}

TEST(a_malformed_condition_is_an_error_at_its_line) {
    static const char *const cases[][2] = {
        {"//#if\n//#endif\n", "empty condition"},
        {"//#if A &\n//#endif\n", "ends after an operator"},
        {"//#if (A\n//#endif\n", "unclosed `(`"},
        {"//#if A B\n//#endif\n", "unexpected `B`"},
        {"//#if A == 1\n//#endif\n", "unexpected `=`"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_wgsl *w = PREPROCESS(ONE(cases[i][0]));
        CHECK_ERROR(w, {"s.wgsl", 1});
        check_message(w, cases[i][1]);
        cog_wgsl_destroy(w);
    }
}

TEST(conditionals_nest_with_no_depth_limit) {
    static char source[2048];
    source[0] = '\0';
    for (int i = 0; i < 64; i++) strcat(source, "//#if A\n");
    strcat(source, "fn deep() {}\n");
    for (int i = 0; i < 64; i++) strcat(source, "//#endif\n");
    cog_wgsl *on = PREPROCESS_WITH(ONE(source), "A");
    cog_wgsl *off = PREPROCESS(ONE(source));
    CHECK(has(on, "fn deep()"));
    CHECK(off->text && !has(off, "fn deep()"));
    cog_wgsl_destroy(on);
    cog_wgsl_destroy(off);
}

// A dropped branch still tracks nesting, so its #endif lines match, and still reserves the sigils.
TEST(dropped_branches_still_track_nesting_and_reserve_sigils) {
    cog_wgsl *w = PREPROCESS(ONE("//#if OFF\n//#if OFF\n//#endif\n//#endif\nfn a() {}\n"));
    CHECK(has(w, "fn a()"));
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("//#if OFF\n#pragma once\n//#endif\n"));
    CHECK_ERROR(w, {"s.wgsl", 2});
    check_message(w, "#pragma");
    cog_wgsl_destroy(w);
}

TEST(conditional_structure_errors_name_their_lines) {
    cog_wgsl *w = PREPROCESS(ONE("//#endif\n"));
    CHECK_ERROR(w, {"s.wgsl", 1});
    check_message(w, "#endif with no open #if");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("//#else\n"));
    CHECK_ERROR(w, {"s.wgsl", 1});
    check_message(w, "#else with no open #if");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("//#elif A\n"));
    CHECK_ERROR(w, {"s.wgsl", 1});
    check_message(w, "#elif with no open #if");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("//#if A\n//#else\n//#else\n//#endif\n"));
    CHECK_ERROR(w, {"s.wgsl", 3}, {"s.wgsl", 2});
    CHECK_EQ_UINT(0, w->chain_count);
    check_message(w, "s.wgsl:3: #else after the #else at s.wgsl:2");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("//#if A\n//#else\n//#elif B\n//#endif\n"));
    CHECK_ERROR(w, {"s.wgsl", 3}, {"s.wgsl", 2});
    cog_wgsl_destroy(w);
    // An #if never closed is named where it opened as well as at its source's end.
    w = PREPROCESS(ONE("fn a() {}\n//#if A\n//#if B\n//#endif\nfn b() {}\n"));
    CHECK_ERROR(w, {"s.wgsl", 5}, {"s.wgsl", 2});
    check_message(w, "the #if at s.wgsl:2 is never closed");
    cog_wgsl_destroy(w);
    // Every #if closes in the source that opened it.
    w = PREPROCESS(FILES({"root.wgsl", "#include ./a.wgsl\nfn x() {}\n"}, {"a.wgsl", "//#if A\n"}));
    CHECK_ERROR(w, {"a.wgsl", 1}, {"a.wgsl", 1});
    CHECK_CHAIN(w, {"root.wgsl", 1});
    check_message(w, "a.wgsl:1: the #if at a.wgsl:1 is never closed; included through root.wgsl:1");
    cog_wgsl_destroy(w);
}

// Conditionals gate WGSL text and nothing else, so declarations are never conditionally present.
TEST(declarations_may_not_stand_inside_a_conditional) {
    static const char *const cases[] = {
        "//#if X\n#include ./a.wgsl\n//#endif\n",
        "//#if X\n#define A\n//#endif\n",
        "//#if X\n#const N=1\n//#endif\n",
        "//#if X\n//#else\n#define A\n//#endif\n",
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        cog_wgsl *w = PREPROCESS(FILES({"s.wgsl", cases[i]}, {"a.wgsl", "fn a() {}\n"}));
        if (i < 3) CHECK_ERROR(w, {"s.wgsl", 2}, {"s.wgsl", 1});
        else CHECK_ERROR(w, {"s.wgsl", 3}, {"s.wgsl", 1});
        check_message(w, "may not stand inside the conditional opened at s.wgsl:1");
        cog_wgsl_destroy(w);
    }
}

// An #elif chain keeps exactly its first branch whose condition holds, nested chains only inside a kept branch.
TEST(nested_conditions_and_elif_chains_keep_exactly_the_right_lines) {
    const char *source = "//#if A & !B\n"    // 1
                         "a_not_b\n"         // 2
                         "//#elif (B | C) & !D\n" // 3
                         "b_or_c\n"          // 4
                         "//#if C\n"         // 5
                         "  c\n"             // 6
                         "//#elif !A\n"      // 7
                         "  not_a\n"         // 8
                         "//#else\n"         // 9
                         "  neither\n"       // 10
                         "//#endif\n"        // 11
                         "//#elif D\n"       // 12
                         "d\n"               // 13
                         "//#else\n"         // 14
                         "rest\n"            // 15
                         "//#endif\n"        // 16
                         "end\n";            // 17
    static const struct {
        const char *defines[4];
        const char *kept; // the words kept, in order
    } cases[] = {
        {{}, "rest end"},
        {{"A"}, "a_not_b end"},
        {{"A", "B"}, "b_or_c neither end"},
        {{"B"}, "b_or_c not_a end"},
        {{"C"}, "b_or_c c end"},
        {{"A", "B", "C"}, "b_or_c c end"},
        {{"C", "D"}, "d end"},
        {{"A", "B", "D"}, "d end"},
        {{"A", "D"}, "a_not_b end"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        uint32_t count = 0;
        while (count < 4 && cases[i].defines[count]) count++;
        cog_wgsl *w = run(ONE(source), cases[i].defines, count);
        CHECK_EQ_UINT(17, w->line_count);
        char kept[256] = "";
        for (uint32_t n = 1; n <= 17; n++) {
            const char *line = line_of(w, n);
            if (!*line) continue;
            if (*kept) strcat(kept, " ");
            strcat(kept, line[0] == ' ' ? line + 2 : line);
        }
        CHECK_EQ_STR(cases[i].kept, kept);
        cog_wgsl_destroy(w);
    }
}

// ---- WGSL's enable, requires and diagnostic directives

// WGSL wants these before every declaration, which splicing breaks, so they move to the top: enable and requires as
// one line each, naming the union, and each blanked where it was.
TEST(enable_and_requires_are_merged_at_the_top) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "enable a, b;\nrequires r1;\n#include ./x.wgsl\nfn main() {}\n"},
                                   {"x.wgsl", "enable b,c;\nfn x() {}\n"}));
    CHECK_LINES(w, "enable a, b, c;", "requires r1;", "", "", "", "", "fn x() {}", "fn main() {}");
    cog_wgsl_destroy(w);
}

// A shader with none of them gains no lines.
TEST(no_directives_means_no_prologue) {
    cog_wgsl *w = PREPROCESS(ONE("fn a() {}\n"));
    CHECK_EQ_UINT(1, w->line_count);
    CHECK_EQ_STR("fn a() {}\n", w->text);
    cog_wgsl_destroy(w);
}

// They are recognised only in a source's prologue, as WGSL places them: one after WGSL was already invalid, and is
// left as it is. A #const does not end the prologue.
TEST(directives_are_recognised_only_in_the_prologue) {
    cog_wgsl *w = PREPROCESS(ONE("//#const N=1\n\n// a comment\nenable f16;\nfn a() {}\nenable f32;\n"));
    CHECK_EQ_STR("enable f16;", line_of(w, 1));
    CHECK_EQ_INT(1, count_of(w->text, "enable f32;"));
    CHECK_EQ_STR("enable f32;", line_of(w, w->line_count));
    cog_wgsl_destroy(w);
}

// A directive spread over lines is merged whole, and one with code after its ';' is left to the device.
TEST(a_directive_reads_on_to_its_semicolon) {
    cog_wgsl *w = PREPROCESS(ONE("enable\n  f16,\n  clip_distances;\nfn a() {}\n"));
    CHECK_LINES(w, "enable clip_distances, f16;", "", "", "", "fn a() {}");
    cog_wgsl_destroy(w);
    w = PREPROCESS(ONE("enable f16; const x = 1;\n"));
    CHECK_LINES(w, "enable f16; const x = 1;");
    cog_wgsl_destroy(w);
}

// @diagnostic as a statement or function attribute starts with '@', and is never moved.
TEST(a_diagnostic_attribute_is_never_moved) {
    cog_wgsl *w = PREPROCESS(ONE("fn a() {\n  @diagnostic(off, derivative_uniformity)\n  let x = 1;\n}\n"));
    CHECK_EQ_STR("  @diagnostic(off, derivative_uniformity)", line_of(w, 2));
    CHECK_EQ_UINT(4, w->line_count);
    cog_wgsl_destroy(w);
}

TEST(diagnostic_lines_are_kept_once_by_their_text) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "diagnostic(off,  derivative_uniformity);\n#include ./x.wgsl\nfn main() {}\n"},
                                   {"x.wgsl", "diagnostic (off, derivative_uniformity) ;\nfn x() {}\n"}));
    CHECK_EQ_INT(1, count_of(w->text, "diagnostic"));
    CHECK_EQ_STR("diagnostic(off, derivative_uniformity);", line_of(w, 1));
    cog_wgsl_destroy(w);
}

// Two diagnostics giving one rule different severities are an error WGSL makes and splicing manufactures.
TEST(conflicting_diagnostic_severities_are_an_error_naming_both_lines) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "diagnostic(off, derivative_uniformity);\n#include ./x.wgsl\n"},
                                   {"x.wgsl", "diagnostic(error, derivative_uniformity);\n"}));
    CHECK_ERROR(w, {"x.wgsl", 1}, {"root.wgsl", 1});
    CHECK_CHAIN(w, {"root.wgsl", 2});
    check_message(w, "derivative_uniformity");
    check_message(w, "root.wgsl:1");
    cog_wgsl_destroy(w);
}

// requires moves like the other two, though a device may not implement it.
TEST(requires_moves_with_no_special_case) {
    cog_wgsl *w = PREPROCESS(ONE("requires readonly_and_readwrite_storage_textures;\nfn a() {}\n"));
    const char *moved = "requires readonly_and_readwrite_storage_textures;\n";
    CHECK(w->text && strncmp(w->text, moved, strlen(moved)) == 0);
    cog_wgsl_destroy(w);
}

// ---- the line map

// Across a root with two includes, kept lines are unchanged, comments and dropped lines are blank, and the map
// gives every line's source and line.
TEST(the_line_map_gives_every_lines_source_and_line) {
    cog_wgsl *w = PREPROCESS_WITH(
        FILES({"shaders/root.wgsl", "enable f16;\n"                       // 1
                                    "// the root\n"                       // 2
                                    "#include ./common.wgsl\n"            // 3
                                    "//#if SKIN\n"                        // 4
                                    "fn skin() {}\n"                      // 5
                                    "//#else\n"                           // 6
                                    "fn rigid() {} /* still */\n"         // 7
                                    "//#endif\n"                          // 8
                                    "#include ../lib/util.wgsl\n"         // 9
                                    "fn main() {}\n"},                    // 10
              {"shaders/common.wgsl", "//#const N=4\n"                    // 1
                                      "fn common() {} // note\n"},        // 2
              {"lib/util.wgsl", "enable f16, clip_distances;\n"           // 1
                                "\n"                                      // 2
                                "fn util() {}\n"}),                       // 3
        "N=8");
    static const struct {
        const char *text, *source;
        uint32_t line;
    } want[] = {
        {"enable clip_distances, f16;", "shaders/root.wgsl", 1},
        {"", "shaders/root.wgsl", 1},
        {"", "shaders/root.wgsl", 2},
        {"", "shaders/root.wgsl", 3},
        {"const N = 8;", "shaders/common.wgsl", 1},
        {"fn common() {}", "shaders/common.wgsl", 2},
        {"", "shaders/root.wgsl", 4},
        {"", "shaders/root.wgsl", 5},
        {"", "shaders/root.wgsl", 6},
        {"fn rigid() {}", "shaders/root.wgsl", 7},
        {"", "shaders/root.wgsl", 8},
        {"", "shaders/root.wgsl", 9},
        {"", "lib/util.wgsl", 1},
        {"", "lib/util.wgsl", 2},
        {"fn util() {}", "lib/util.wgsl", 3},
        {"fn main() {}", "shaders/root.wgsl", 10},
    };
    CHECK_EQ_STR(nullptr, w->error);
    CHECK_EQ_UINT(sizeof want / sizeof *want, w->line_count);
    for (uint32_t i = 0; i < w->line_count; i++) {
        CHECK_EQ_STR(want[i].text, line_of(w, i + 1));
        CHECK_EQ_STR(want[i].source, w->lines[i].source);
        CHECK_EQ_UINT(want[i].line, w->lines[i].line);
    }
    // Kept lines are unchanged, their trailing comments blanked to the same width.
    CHECK_EQ_STR("fn rigid() {}            ", nth_line(w, 10, false));
    CHECK_EQ_STR("fn common() {}        ", nth_line(w, 6, false));
    CHECK_EQ_UINT(strlen(w->text), w->size);
    cog_wgsl_destroy(w);
}

// A diamond is spliced once, and a flag defined in an include selects branches in the root.
TEST(a_diamond_is_spliced_once_and_its_flags_reach_the_root) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "#include ./a.wgsl\n#include ./b.wgsl\n"
                                                 "//#if SHARED\nfn on() {}\n//#else\nfn off() {}\n//#endif\n"},
                                   {"a.wgsl", "#include ./common.wgsl\nfn a() {}\n"},
                                   {"b.wgsl", "#include ./common.wgsl\nfn b() {}\n"},
                                   {"common.wgsl", "//#define SHARED\nfn common() {}\n"}));
    CHECK_LINES(w, "", "", "", "fn common() {}", "fn a() {}", "", "", "fn b() {}", "", "fn on() {}", "", "", "");
    CHECK_EQ_STR("common.wgsl", w->lines[3].source);
    CHECK_EQ_UINT(2, w->lines[3].line);
    CHECK_EQ_STR("b.wgsl", w->lines[6].source);
    CHECK_EQ_UINT(1, w->lines[6].line);
    cog_wgsl_destroy(w);
}

// The flags stand in the order met, each once, a const's with a value: those of branches dropped and of includes too,
// but no name in a comment, in WGSL alone or only defined.
TEST(the_flags_are_the_names_ifs_test_and_consts_declare_in_every_source_each_once) {
    cog_wgsl *w = PREPROCESS(FILES({"root.wgsl", "// #if LINE_COMMENT\n"
                                                 "/*\n#if BLOCK_COMMENT\n#endif\n*/\n"
                                                 "//#if A & (!B | C)\n"
                                                 "//#if NESTED\nfn in_wgsl() {}\n//#endif\n"
                                                 "//#elif OTHER\n"
                                                 "//#endif\n"
                                                 "#include ./lib.wgsl\n"
                                                 "#if A | LAST\n#endif\n"},
                                   {"lib.wgsl", "#define ONLY_DEFINED\n#const COUNT=4\n#if B | IN_LIB\n#endif\n"}));
    static const cog_wgsl_flag want[] = {{"A"},     {"B"},           {"C"},      {"NESTED"},
                                         {"OTHER"}, {"COUNT", true}, {"IN_LIB"}, {"LAST"}};
    CHECK_EQ_STR(nullptr, w->error);
    CHECK_EQ_UINT(sizeof want / sizeof *want, w->flag_count);
    for (uint32_t i = 0; i < w->flag_count; i++) {
        CHECK_EQ_STR(want[i].name, w->flags[i].name);
        CHECK_EQ_INT(want[i].has_value, w->flags[i].has_value);
    }
    cog_wgsl_destroy(w);
}

// A source with CRLF lines preprocesses as one with LF lines, and one with no final newline gains one.
TEST(crlf_and_a_missing_final_newline_preprocess_as_lf) {
    cog_wgsl *w = PREPROCESS(ONE("//#if A\r\nfn a() {}\r\n//#endif\r\nfn b() {}"));
    CHECK_EQ_STR("       \n         \n        \nfn b() {}\n", w->text);
    cog_wgsl_destroy(w);
}
