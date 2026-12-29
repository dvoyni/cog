// Checks cog's public headers against api.md and against the libraries, for `zig build check-headers`.
//
// The headers are those cog.h includes, `cog/<name>.h` under the include dir, and cog.h holds nothing else.
//
//   api_check diff <api.md> <include dir> <expected diff> [--update]
//       Diffs each of api.md's sections, its code blocks, against its own header, the one its prose names first,
//       as `cog/<name>.h`, before its first code block: less the bodies of its inline functions, ignoring COG_API,
//       `static inline`, whitespace and blank lines. The sections and the headers must map one to one. Fails unless
//       the diff is the expected one; --update writes it instead.
//   api_check calls <include dir> <output .c> [<module>/<implementation> <stubs.c>]...
//       Writes a program that takes the address of every function in the headers, composes the builtins and MCP, and
//       gets every api a header declares as `typedef struct cog_<module>_api { ... } cog_<module>_api;`, beside its
//       COG_<MODULE>_API, COG_<MODULE>_API_VERSION and cog_<module>_api_get. It fails unless each is registered at
//       exactly its header's version, its getter returns it, and every field is non-NULL. Run with the argument
//       "others", it checks the same of each other implementation whose plugin a header declares,
//       cog_<module>_<implementation>_register, registered with no builtin there but core's, but for a plugin that
//       takes parameters, as Steam's does, whose zero arguments register nothing. It calls every function an
//       implementation's stub file still defines with zero arguments, directly where a header declares it, else
//       through the field of the implementation's api it fills, the field whose name ends the stub's, and fails unless
//       each returns its zero value.
//   api_check table <include dir> <output .c>
//       Writes the table alone, the address of every function in the headers in `functions`, with no main: a web
//       reactor exporting it keeps every function, and calls nothing that would import from WASI.
//   api_check exports <symbols> <include dir> [--macho <wgpu-native's symbols>] [--entry <symbol>]...
//       Fails unless the symbols, one per line as nm prints them, are exactly the headers' functions,
//       and each --entry symbol, which the system's loader calls, such as Android's ANativeActivity_onCreate.
//       --macho strips Mach-O's leading underscore and passes the two symbols the linker defines in every dylib, and
//       those wgpu-native's archive defines, as nm prints them: Zig's Mach-O linker ignores export lists.

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char **items;
    size_t count, capacity;
} list;

static void push(list *l, char *s) {
    if (l->count == l->capacity) {
        l->capacity = l->capacity ? l->capacity * 2 : 256;
        l->items = realloc(l->items, l->capacity * sizeof *l->items);
    }
    l->items[l->count++] = s;
}

// A growing string.
typedef struct {
    char *text;
    size_t length, capacity;
} buffer;

static void append(buffer *b, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(nullptr, 0, fmt, args);
    va_end(args);
    if (b->length + (size_t)n + 1 > b->capacity) {
        b->capacity = (b->length + (size_t)n + 1) * 2;
        b->text = realloc(b->text, b->capacity);
    }
    va_start(args, fmt);
    vsnprintf(b->text + b->length, (size_t)n + 1, fmt, args);
    va_end(args);
    b->length += (size_t)n;
}

static bool contains(const list *l, const char *s) {
    for (size_t i = 0; i < l->count; i++)
        if (strcmp(l->items[i], s) == 0) return true;
    return false;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "api_check: cannot read %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc((size_t)size + 1);
    text[fread(text, 1, (size_t)size, f)] = 0;
    fclose(f);
    return text;
}

static char *path_join(const char *dir, const char *name) {
    char *p = malloc(strlen(dir) + strlen(name) + 2);
    sprintf(p, "%s/%s", dir, name);
    return p;
}

static char *dup_range(const char *s, size_t n) {
    char *d = malloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

// The text's lines, split in place.
static list lines_of(char *text) {
    list l = {};
    for (char *s = text; *s;) {
        char *end = strchr(s, '\n');
        if (end) *end = 0;
        size_t n = strlen(s);
        if (n && s[n - 1] == '\r') s[n - 1] = 0;
        push(&l, s);
        if (!end) break;
        s = end + 1;
    }
    return l;
}

// The line with whitespace runs collapsed to one space and trimmed.
static char *collapse(const char *s) {
    char *d = malloc(strlen(s) + 1), *o = d;
    for (; *s; s++) {
        if (isspace((unsigned char)*s)) {
            if (o != d && o[-1] != ' ') *o++ = ' ';
        } else {
            *o++ = *s;
        }
    }
    while (o != d && o[-1] == ' ') o--;
    *o = 0;
    return d;
}

static bool is_ident(char c) { return isalnum((unsigned char)c) || c == '_'; }

// The start of the identifier that ends at end.
static char *ident_start(char *begin, char *end) {
    while (end != begin && is_ident(end[-1])) end--;
    return end;
}

static bool starts_with(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

static bool ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

// ---- headers

// The headers cog.h includes, as "cog/<name>.h"; cog.h holds nothing but them, its include guard and comments.
static list read_cog_headers(const char *include_dir) {
    list headers = {}, lines = lines_of(read_file(path_join(include_dir, "cog.h")));
    for (size_t i = 0; i < lines.count; i++) {
        char *c = collapse(lines.items[i]);
        if (starts_with(c, "#include \"cog/") && ends_with(c, ".h\"")) {
            char *name = dup_range(c + strlen("#include \""), strlen(c) - strlen("#include \"") - 1);
            if (contains(&headers, name)) {
                fprintf(stderr, "cog.h includes %s twice\n", name);
                exit(1);
            }
            push(&headers, name);
        } else if (*c && !starts_with(c, "//") && strcmp(c, "#ifndef COG_H") != 0 && strcmp(c, "#define COG_H") != 0 &&
                   !starts_with(c, "#endif")) {
            fprintf(stderr, "cog.h holds only the includes of the headers under include/cog/, not: %s\n", c);
            exit(1);
        }
    }
    return headers;
}

// ---- diff

// A section of api.md: its header and its code blocks' lines.
typedef struct {
    char *heading, *header;
    list lines;
} section;

typedef struct {
    section *items;
    size_t count;
} sections;

// The header a line of prose names first, as `cog/<name>.h`, or NULL.
static char *find_named_header(const char *l) {
    for (const char *s = strstr(l, "`cog/"); s; s = strstr(s + 1, "`cog/")) {
        const char *end = strchr(s + 1, '`');
        if (end && end - s > 3 && strncmp(end - 2, ".h", 2) == 0) return dup_range(s + 1, (size_t)(end - s - 1));
    }
    return nullptr;
}

static sections read_api_sections(const char *api_path) {
    sections out = {};
    list lines = lines_of(read_file(api_path));
    bool in_block = false;
    section *current = nullptr;
    for (size_t i = 0; i < lines.count; i++) {
        const char *l = lines.items[i];
        if (in_block) {
            if (starts_with(l, "```")) {
                in_block = false;
            } else {
                char *c = collapse(l);
                if (*c) push(&current->lines, c);
            }
        } else if (starts_with(l, "## ")) {
            out.items = realloc(out.items, (out.count + 1) * sizeof *out.items);
            current = &out.items[out.count++];
            *current = (section){.heading = strdup(l)};
        } else if (strcmp(l, "```c") == 0) {
            if (!current || !current->header) {
                fprintf(stderr, "%s: a code block in %s, whose prose names no header as `cog/<name>.h` before it\n",
                        api_path, current ? current->heading : "the text before any section");
                exit(1);
            }
            in_block = true;
        } else if (current && !current->header) {
            current->header = find_named_header(l);
        }
    }
    return out;
}

static void header_lines(const char *include_dir, const char *name, list *out) {
    list lines = lines_of(read_file(path_join(include_dir, name)));
    for (size_t i = 0; i < lines.count; i++) {
        char *c = collapse(lines.items[i]);
        if (starts_with(c, "COG_API ")) c += strlen("COG_API ");
        if (starts_with(c, "static inline ")) {
            if (ends_with(c, "{")) {   // an inline function's body, which api.md leaves out
                while (i + 1 < lines.count && strcmp(lines.items[i], "}") != 0) i++;
                continue;
            }
            c += strlen("static inline ");
        }
        if (*c) push(out, c);
    }
}

static char *diff(const list *a, const list *b) {
    size_t n = a->count, m = b->count, w = m + 1;
    unsigned *lcs = calloc((n + 1) * w, sizeof *lcs);   // lcs[i * w + j]: of a[i..] and b[j..]
    for (size_t i = n; i-- > 0;)
        for (size_t j = m; j-- > 0;)
            lcs[i * w + j] = strcmp(a->items[i], b->items[j]) == 0
                                 ? lcs[(i + 1) * w + j + 1] + 1
                                 : (lcs[(i + 1) * w + j] > lcs[i * w + j + 1] ? lcs[(i + 1) * w + j] : lcs[i * w + j + 1]);
    buffer out = {};
    append(&out, "");
    size_t i = 0, j = 0;
    bool in_hunk = false;
    while (i < n || j < m) {
        if (i < n && j < m && strcmp(a->items[i], b->items[j]) == 0) {
            i++, j++;
            in_hunk = false;
            continue;
        }
        if (!in_hunk) append(&out, "@@\n");
        in_hunk = true;
        if (j == m || (i < n && lcs[(i + 1) * w + j] >= lcs[i * w + j + 1]))
            append(&out, "-%s\n", a->items[i++]);
        else
            append(&out, "+%s\n", b->items[j++]);
    }
    free(lcs);
    return out.text;
}

static int run_diff(int argc, char **argv) {
    if (argc < 5) return 2;
    sections api = read_api_sections(argv[2]);
    list headers = read_cog_headers(argv[3]), mapped = {};
    buffer all = {};
    append(&all, "");
    for (size_t i = 0; i < api.count; i++) {
        section *s = &api.items[i];
        if (!s->header) continue;
        if (!contains(&headers, s->header)) {
            fprintf(stderr, "%s: %s names %s, which cog.h does not include\n", argv[2], s->heading, s->header);
            return 1;
        }
        if (contains(&mapped, s->header)) {
            fprintf(stderr, "%s: %s names %s, which another section has\n", argv[2], s->heading, s->header);
            return 1;
        }
        push(&mapped, s->header);
        list lines = {};
        header_lines(argv[3], s->header, &lines);
        char *difference = diff(&s->lines, &lines);
        if (*difference) append(&all, "=== %s\n%s", s->header, difference);
    }
    for (size_t i = 0; i < headers.count; i++) {
        if (!contains(&mapped, headers.items[i])) {
            fprintf(stderr, "%s: no section names %s\n", argv[2], headers.items[i]);
            return 1;
        }
    }
    char *actual = all.text;
    if (argc > 5 && strcmp(argv[5], "--update") == 0) {
        FILE *f = fopen(argv[4], "wb");
        fputs(actual, f);
        fclose(f);
        return 0;
    }
    if (strcmp(actual, read_file(argv[4])) == 0) return 0;
    fprintf(stderr,
            "api.md and the headers differ other than %s says; change both together, or run\n"
            "zig build check-headers -Dupdate-api-diff for a difference that belongs in the headers only.\n"
            "The difference now:\n%s",
            argv[4], actual);
    return 1;
}

// ---- functions

typedef struct {
    char *ret;      // return type
    char *name;
    list params;    // parameter types, "..." for a variadic function's rest
} function;

// An api: the module it is named for and its struct's fields, each a function pointer, parsed as a function.
typedef struct {
    char *module;
    function *fields;
    size_t field_count;
} api;

typedef struct {
    function *items;
    size_t count;
    list names;
    api *apis;
    size_t api_count;
    list versions;   // the modules whose COG_<MODULE>_API_VERSION a header defines, lowercase
} functions;

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e != s && isspace((unsigned char)e[-1])) e--;
    *e = 0;
    return s;
}

static char *skip_space(char *s) {
    while (isspace((unsigned char)*s)) s++;
    return s;
}

// The text with // comments and preprocessor lines blanked out.
static void strip_comments(char *s) {
    bool line_start = true, in_string = false;
    for (; *s; s++) {
        if (in_string) {
            if (*s == '\\' && s[1]) s++;
            else if (*s == '"') in_string = false;
        } else if (*s == '"') {
            in_string = true;
        } else if ((s[0] == '/' && s[1] == '/') || (line_start && *s == '#')) {
            for (bool cont = false; *s && (*s != '\n' || cont); s++) {
                cont = *s == '\\' || (cont && *s == '\r');
                *s = ' ';
            }
            if (!*s) break;
        }
        if (*s == '\n') line_start = true;
        else if (!isspace((unsigned char)*s)) line_start = false;
    }
}

// A function declaration, from after its COG_API to before its ';'.
static function parse_declaration(char *decl) {
    char *open = strchr(decl, '('), *close = strrchr(decl, ')');
    *open = 0, *close = 0;
    char *name = ident_start(decl, open);
    function f = {.name = strdup(name)};
    *name = 0;
    f.ret = trim(decl);
    if (starts_with(f.ret, "COG_THREADSAFE")) f.ret = trim(f.ret + strlen("COG_THREADSAFE"));
    char *params = trim(open + 1);
    if (strcmp(params, "void") == 0) return f;
    for (char *p = strtok(params, ","); p; p = strtok(nullptr, ",")) {
        p = trim(p);
        if (strcmp(p, "...") != 0) {   // drop the parameter's name, a function pointer's inside its (*)
            char *pointer = strstr(p, "(*"), *end = pointer ? strchr(pointer, ')') : p + strlen(p);
            char *start = ident_start(p, end);
            memmove(start, end, strlen(end) + 1);
            p = trim(p);
        }
        push(&f.params, p);
    }
    return f;
}

// Parses the statement, collapsed, as an api's struct, `typedef struct cog_<module>_api { <fields> } cog_<module>_api`,
// each field a function pointer, `ret (*name)(params)`; false if it is no api's.
static bool parse_api(const char *path, char *statement, functions *fs) {
    if (!starts_with(statement, "typedef struct cog_") || !strchr(statement, '{')) return false;
    char *tag = statement + strlen("typedef struct "), *open = strchr(tag, '{'), *close = strrchr(statement, '}');
    char *tag_end = tag;
    while (is_ident(*tag_end)) tag_end++;
    if (tag_end - tag <= (long)strlen("cog__api") || !starts_with(tag_end - strlen("_api"), "_api")) return false;
    char *module = dup_range(tag + strlen("cog_"), (size_t)(tag_end - tag) - strlen("cog_") - strlen("_api"));
    if (strcmp(trim(close + 1), dup_range(tag, (size_t)(tag_end - tag))) != 0) {
        fprintf(stderr, "%s: cog_%s_api is written as typedef struct cog_%s_api { ... } cog_%s_api\n", path, module,
                module, module);
        exit(1);
    }
    api parsed = {.module = module};
    *close = 0;
    // Split by hand: parse_declaration's strtok would lose this one's place.
    for (char *field = open + 1, *next; field; field = next) {
        next = strchr(field, ';');
        if (next) *next++ = 0;
        field = trim(field);
        if (!*field) continue;
        char *pointer = strstr(field, "(*"), *name_end = pointer ? strchr(pointer, ')') : nullptr;
        if (!name_end) {
            fprintf(stderr, "%s: cog_%s_api holds a field that is no function pointer: %s\n", path, module, field);
            exit(1);
        }
        // `ret name(params)`, as a declaration reads.
        buffer declaration = {};
        append(&declaration, "%.*s%.*s%s", (int)(pointer - field), field, (int)(name_end - pointer - 2), pointer + 2,
               name_end + 1);
        parsed.fields = realloc(parsed.fields, (parsed.field_count + 1) * sizeof *parsed.fields);
        parsed.fields[parsed.field_count++] = parse_declaration(declaration.text);
    }
    fs->apis = realloc(fs->apis, (fs->api_count + 1) * sizeof *fs->apis);
    fs->apis[fs->api_count++] = parsed;
    return true;
}

// The modules whose COG_<MODULE>_API_VERSION the header's text defines, lowercase.
static void read_api_versions(const char *text, list *versions) {
    list lines = lines_of(strdup(text));
    for (size_t i = 0; i < lines.count; i++) {
        char *line = collapse(lines.items[i]);
        if (!starts_with(line, "#define COG_")) continue;
        char *name = line + strlen("#define COG_"), *end = name;
        while (is_ident(*end)) end++;
        *end = 0;
        if (strlen(name) <= strlen("_API_VERSION") || !ends_with(name, "_API_VERSION")) continue;
        name[strlen(name) - strlen("_API_VERSION")] = 0;
        for (char *letter = name; *letter; letter++) *letter = (char)tolower((unsigned char)*letter);
        push(versions, name);
    }
}

// The functions a header declares at file scope, every one of which but an inline one must carry COG_API, and its
// apis.
static void parse_functions(const char *path, functions *fs) {
    char *text = read_file(path);
    read_api_versions(text, &fs->versions);
    strip_comments(text);
    int depth = 0;
    char *start = text;   // of the current file-scope statement
    for (char *s = text; *s; s++) {
        if (depth == 0 && starts_with(s, "extern \"C\"")) {   // C++'s linkage block, which nests nothing
            s = strchr(s, '{');
            start = s + 1;
        } else if (*s == '{') {
            depth++;
        } else if (*s == '}') {
            if (depth == 0) start = s + 1;   // the end of the linkage block
            else if (--depth == 0 && starts_with(skip_space(start), "static inline ")) start = s + 1;   // an inline body
        } else if (*s == ';' && depth == 0) {
            char *statement = collapse(dup_range(start, (size_t)(s - start)));
            start = s + 1;
            if (parse_api(path, statement, fs)) continue;
            // An inline function is the header's own, never exported or stubbed, and a layout's static assert declares
            // nothing, nor does a template a macro is made of.
            if (!strchr(statement, '(') || starts_with(statement, "typedef") || starts_with(statement, "template <") || starts_with(statement, "static inline ") ||
                starts_with(statement, "COG_STATIC_ASSERT("))
                continue;
            if (!starts_with(statement, "COG_API ")) {
                fprintf(stderr, "%s declares a function without COG_API: %s\n", path, statement);
                exit(1);
            }
            fs->items = realloc(fs->items, (fs->count + 1) * sizeof *fs->items);
            fs->items[fs->count] = parse_declaration(statement + strlen("COG_API "));
            push(&fs->names, fs->items[fs->count++].name);
        }
    }
}

static functions api_functions(const char *include_dir) {
    functions fs = {};
    list headers = read_cog_headers(include_dir);
    for (size_t i = 0; i < headers.count; i++) parse_functions(path_join(include_dir, headers.items[i]), &fs);
    for (size_t i = 0; i < fs.versions.count; i++) {
        size_t a = 0;
        while (a < fs.api_count && strcmp(fs.apis[a].module, fs.versions.items[i]) != 0) a++;
        if (a == fs.api_count) {
            fprintf(stderr, "a header defines the version of cog_%s_api but no typedef struct cog_%s_api { ... }\n",
                    fs.versions.items[i], fs.versions.items[i]);
            exit(1);
        }
    }
    return fs;
}

// The names of the functions a stub file defines: one per line that starts with neither space, '#', '/' nor '}'.
static void stub_names(const char *path, list *names) {
    list lines = lines_of(read_file(path));
    for (size_t i = 0; i < lines.count; i++) {
        char *l = lines.items[i];
        if (!*l || isspace((unsigned char)*l) || *l == '#' || *l == '/' || *l == '}') continue;
        char *open = strchr(l, '(');
        if (!open) continue;
        char *name = ident_start(l, open);
        push(names, dup_range(name, (size_t)(open - name)));
    }
}

// A call of f, by callee, with each parameter's zero value, as a statement checking its return.
static void write_call(FILE *out, const char *callee, const function *f) {
    buffer call = {};
    append(&call, "%s(", callee);
    bool first = true;
    for (size_t p = 0; p < f->params.count; p++) {
        if (strcmp(f->params.items[p], "...") == 0) continue;
        append(&call, "%s(%s){}", first ? "" : ", ", f->params.items[p]);
        first = false;
    }
    append(&call, ")");
    if (strcmp(f->ret, "void") == 0)
        fprintf(out, "    %s;\n", call.text);
    else if (strcmp(f->ret, "const char *") == 0)
        fprintf(out, "    check_empty(\"%s\", %s);\n", callee, call.text);
    else
        fprintf(out, "    { typeof(%s) r = %s; check_zero(\"%s\", &r, sizeof r); }\n", call.text, call.text, callee);
    free(call.text);
}

// The field of module_api whose name ends the stub's name after a '_', or is it, the longest such; NULL for none.
static const function *find_stubbed_field(const api *module_api, const char *stub) {
    const function *found = nullptr;
    size_t stub_length = strlen(stub);
    for (size_t i = 0; i < module_api->field_count; i++) {
        const char *name = module_api->fields[i].name;
        size_t length = strlen(name);
        const char *tail = stub + stub_length - length;
        bool ends = strcmp(stub, name) == 0 || (stub_length > length && tail[-1] == '_' && strcmp(tail, name) == 0);
        if (ends && (!found || length > strlen(found->name))) found = &module_api->fields[i];
    }
    return found;
}

// The table of every function in the headers, `functions`.
static void write_table(FILE *out, const functions *fs) {
    fputs("typedef void (*any_fn)(void);\n\n"
          "// Linking this, which has external linkage so it stays, links every function.\n"
          "any_fn const functions[] = {\n",
          out);
    for (size_t i = 0; i < fs->count; i++) fprintf(out, "    (any_fn)%s,\n", fs->items[i].name);
    fputs("};\n", out);
}

// The stubs, each with the implementation whose file defines it, as "<module>/<implementation>".
typedef struct {
    list names, implementations;
} stub_list;

// The checks of module_api as implementation fills it, registered first by register_plugin, called with zero arguments,
// or NULL where the program's composition has registered it: at its header's version, every field filled, and its
// stubs, those no header declares, called through the fields they fill.
static void write_api_checks(FILE *out, const functions *fs, const api *module_api, const char *implementation,
                             const function *register_plugin, const stub_list *stubs) {
    const char *module = module_api->module;
    char *upper = strdup(module), *path = path_join(module, implementation);
    for (char *letter = upper; *letter; letter++) *letter = (char)toupper((unsigned char)*letter);
    if (register_plugin) write_call(out, register_plugin->name, register_plugin);
    fprintf(out, "    if (check_registered(COG_%s_API, COG_%s_API_VERSION, cog_%s_api_get())) {\n", upper, upper,
            module);
    fprintf(out, "    const cog_%s_api *%s_api = registered;\n", module, module);
    for (size_t i = 0; i < module_api->field_count; i++)
        fprintf(out, "    check_field(\"%s %s_api->%s\", %s_api->%s);\n", implementation, module,
                module_api->fields[i].name, module, module_api->fields[i].name);
    for (size_t i = 0; i < stubs->names.count; i++) {
        if (strcmp(stubs->implementations.items[i], path) != 0 || contains(&fs->names, stubs->names.items[i])) continue;
        const function *field = find_stubbed_field(module_api, stubs->names.items[i]);
        if (!field) continue;
        buffer callee = {};
        append(&callee, "%s_api->%s", module, field->name);
        write_call(out, callee.text, field);
        free(callee.text);
    }
    fputs("    }\n", out);
    free(upper);
    free(path);
}

// The implementation of module whose register function name is, cog_<module>_<implementation>_register; NULL for none,
// as for cog_<module>_mcp_register, which registers the module's tools for agents.
static char *find_registered_implementation(const char *name, const char *module) {
    buffer prefix = {};
    append(&prefix, "cog_%s_", module);
    bool registers = starts_with(name, prefix.text) && ends_with(name, "_register") &&
                     !ends_with(name, "_mcp_register") &&
                     strlen(name) > prefix.length + strlen("_register");
    char *implementation =
        registers ? dup_range(name + prefix.length, strlen(name) - prefix.length - strlen("_register")) : nullptr;
    free(prefix.text);
    return implementation;
}

// The implementation of module that cog_plugin_register_builtins registers: standalone where the headers declare its
// register function, as storefront's do, else builtin.
static const char *get_default_implementation(const functions *fs, const char *module) {
    buffer standalone = {};
    append(&standalone, "cog_%s_standalone_register", module);
    bool declared = contains(&fs->names, standalone.text);
    free(standalone.text);
    return declared ? "standalone" : "builtin";
}

static int run_calls(int argc, char **argv) {
    if (argc < 4 || (argc - 4) % 2) return 2;
    functions fs = api_functions(argv[2]);
    stub_list stubs = {};
    for (int i = 4; i < argc; i += 2) {
        stub_names(argv[i + 1], &stubs.names);
        while (stubs.implementations.count < stubs.names.count) push(&stubs.implementations, argv[i]);
    }
    FILE *out = fopen(argv[3], "wb");
    fputs("// Written by api_check calls: every function of the headers, linked; every api, composed, at its header's\n"
          "// version with every field filled; and every stub called.\n\n"
          "#include <stdio.h>\n#include <string.h>\n\n#include \"cog.h\"\n\n",
          out);
    write_table(out, &fs);
    fputs("\nstatic int failures;\n\n"
          "static void check_zero(const char *name, const void *value, size_t size) {\n"
          "    static const unsigned char zero[4096];\n"
          "    if (memcmp(value, zero, size) != 0) {\n"
          "        fprintf(stderr, \"%s: the stub returned a non-zero value\\n\", name);\n"
          "        failures++;\n"
          "    }\n"
          "}\n\n"
          "static void check_empty(const char *name, const char *value) {\n"
          "    if (!value || *value) {\n"
          "        fprintf(stderr, \"%s: the stub returned a string other than \\\"\\\"\\n\", name);\n"
          "        failures++;\n"
          "    }\n"
          "}\n\n"
          "// What is registered under a name, which an API constructor keeping it is given.\n"
          "static const void *registered;\n"
          "static uint32_t registered_version;\n\n"
          "static void *keep(void *, const void *current, uint32_t *out_version) {\n"
          "    registered = current;\n"
          "    registered_version = *out_version;\n"
          "    return (void *)current;\n"
          "}\n\n"
          "// Fails unless what is registered under name is there, at version, and is what get returns.\n"
          "static bool check_registered(const char *name, uint32_t version, const void *got) {\n"
          "    cog_api_register(name, keep, nullptr);\n"
          "    if (!registered) {\n"
          "        fprintf(stderr, \"%s: nothing is registered under it\\n\", name);\n"
          "        failures++;\n"
          "        return false;\n"
          "    }\n"
          "    if (registered_version != version) {\n"
          "        fprintf(stderr, \"%s: registered at version %u, its header's is %u\\n\", name,\n"
          "                (unsigned)registered_version, (unsigned)version);\n"
          "        failures++;\n"
          "    } else if (got != registered) {\n"
          "        fprintf(stderr, \"%s: its typed getter does not return what is registered\\n\", name);\n"
          "        failures++;\n"
          "    }\n"
          "    return true;\n"
          "}\n\n"
          "static void check_field(const char *name, bool filled) {\n"
          "    if (!filled) {\n"
          "        fprintf(stderr, \"%s: NULL\\n\", name);\n"
          "        failures++;\n"
          "    }\n"
          "}\n\n"
          "int main(int argc, char **argv) {\n"
          "    if (argc < 2) {\n",
          out);
    if (fs.api_count) fputs("    cog_plugin_register_builtins();\n", out);
    // skeletal_anim's plugin, which the one above leaves out.
    if (contains(&fs.names, "cog_plugin_register_builtins_3d")) fputs("    cog_plugin_register_builtins_3d();\n", out);
    // terrain's, which they both do.
    if (contains(&fs.names, "cog_terrain_builtin_register")) fputs("    cog_terrain_builtin_register();\n", out);
    if (contains(&fs.names, "cog_mcp_builtin_register")) fputs("    cog_mcp_builtin_register(0, \"calls\", nullptr);\n", out);
    for (size_t a = 0; a < fs.api_count; a++)
        write_api_checks(out, &fs, &fs.apis[a], get_default_implementation(&fs, fs.apis[a].module), nullptr, &stubs);
    fputs("    } else if (strcmp(argv[1], \"others\") == 0) {\n", out);
    // core, which every other registers after: gfx's and audio's register their loaders with it.
    if (contains(&fs.names, "cog_core_builtin_register")) fputs("    cog_core_builtin_register();\n", out);
    for (size_t a = 0; a < fs.api_count; a++)
        for (size_t i = 0; i < fs.count; i++) {
            char *implementation = find_registered_implementation(fs.items[i].name, fs.apis[a].module);
            if (!implementation || fs.items[i].params.count ||
                strcmp(implementation, get_default_implementation(&fs, fs.apis[a].module)) == 0)
                continue;
            write_api_checks(out, &fs, &fs.apis[a], implementation, &fs.items[i], &stubs);
        }
    fputs("    } else {\n        return 2;\n    }\n", out);
    for (size_t i = 0; i < fs.count; i++)
        if (contains(&stubs.names, fs.items[i].name)) write_call(out, fs.items[i].name, &fs.items[i]);
    fputs("    return failures != 0;\n}\n", out);
    fclose(out);
    for (size_t i = 0; i < stubs.names.count; i++) {
        const char *stub = stubs.names.items[i], *implementation = stubs.implementations.items[i];
        if (contains(&fs.names, stub)) continue;
        const api *module_api = nullptr;
        for (size_t a = 0; a < fs.api_count; a++)
            if (starts_with(implementation, fs.apis[a].module) && implementation[strlen(fs.apis[a].module)] == '/')
                module_api = &fs.apis[a];
        if (!module_api || !find_stubbed_field(module_api, stub)) {
            fprintf(stderr, "%s is stubbed but no header declares it, nor a field of the api %s fills\n", stub,
                    implementation);
            return 1;
        }
    }
    return 0;
}

// ---- exports

// wgpu-native's tens of thousands of symbols are searched sorted, rather than through contains.
static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// The symbols nm printed, one per line after its address and type; a Mach-O one without its leading underscore. An
// archive's member headers, ending in ':', are left out.
static list symbols_of(const char *path, bool macho) {
    list symbols = {}, lines = lines_of(read_file(path));
    for (size_t i = 0; i < lines.count; i++) {
        char *l = trim(lines.items[i]);
        if (!*l || ends_with(l, ":")) continue;
        char *symbol = strrchr(l, ' ');
        symbol = symbol ? symbol + 1 : l;
        if (macho && *symbol == '_') symbol++;
        push(&symbols, symbol);
    }
    return symbols;
}

static int run_exports(int argc, char **argv) {
    if (argc < 4) return 2;
    functions fs = api_functions(argv[3]);
    list declared = fs.names, exported = {};
    const char *wgpu_symbols = nullptr;
    for (int i = 4; i < argc; i += 2) {
        if (i + 1 == argc) return 2;
        if (strcmp(argv[i], "--macho") == 0) wgpu_symbols = argv[i + 1];
        else if (strcmp(argv[i], "--entry") == 0) push(&declared, argv[i + 1]);
        else return 2;
    }
    bool macho = wgpu_symbols != nullptr;
    list linked = symbols_of(argv[2], macho), wgpu = macho ? symbols_of(wgpu_symbols, true) : (list){};
    if (wgpu.count) qsort(wgpu.items, wgpu.count, sizeof *wgpu.items, compare_names);
    for (size_t i = 0; i < linked.count; i++) {
        char *symbol = linked.items[i];
        if (macho && (strcmp(symbol, "_mh_dylib_header") == 0 || strcmp(symbol, "__dso_handle") == 0)) continue;
        if (wgpu.count && bsearch(&symbol, wgpu.items, wgpu.count, sizeof *wgpu.items, compare_names)) continue;
        push(&exported, symbol);
    }
    int failures = 0;
    for (size_t i = 0; i < declared.count; i++)
        if (!contains(&exported, declared.items[i]))
            fprintf(stderr, "not exported: %s\n", declared.items[i]), failures++;
    for (size_t i = 0; i < exported.count; i++)
        if (!contains(&declared, exported.items[i]))
            fprintf(stderr, "exported but not in the headers or the entry points: %s\n", exported.items[i]),
                failures++;
    return failures != 0;
}

// The table of every function in the headers, for check-web's reactor.
static int run_table(int argc, char **argv) {
    if (argc != 4) return 2;
    functions fs = api_functions(argv[2]);
    FILE *out = fopen(argv[3], "wb");
    fputs("// Written by api_check table: every function of the headers, linked.\n\n#include \"cog.h\"\n\n", out);
    write_table(out, &fs);
    fclose(out);
    return 0;
}

int main(int argc, char **argv) {
    int result = 2;
    if (argc > 1 && strcmp(argv[1], "diff") == 0) result = run_diff(argc, argv);
    else if (argc > 1 && strcmp(argv[1], "calls") == 0) result = run_calls(argc, argv);
    else if (argc > 1 && strcmp(argv[1], "table") == 0) result = run_table(argc, argv);
    else if (argc > 1 && strcmp(argv[1], "exports") == 0) result = run_exports(argc, argv);
    if (result == 2) fprintf(stderr, "usage: see the top of api_check.c\n");
    return result;
}
