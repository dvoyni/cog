// WGSL reflection (architecture.md, Graphics, Shaders and pipelines): a module read at the level of its declarations,
// as tokens, with no device. At module scope it reads attributes, then a var, fn or struct; every other declaration
// is skipped to its ';', and a function's body to its closing brace, so nothing inside one is read. A vertex entry
// point's struct parameters are resolved once the whole module is read, since WGSL declares in any order.

#include "core/core.h"
#include "gfx/gfx.h"
#include "core/api.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr size_t block_size = 4 * 1024;

typedef enum token_kind { TOKEN_END, TOKEN_NAME, TOKEN_NUMBER, TOKEN_PUNCT } token_kind;

typedef struct token {
    token_kind kind;
    const char *ptr;
    size_t len;
    uint32_t line;
} token;

// A declaration's attributes, as far as reflection reads them.
typedef struct attributes {
    bool group, binding, location, builtin, vertex, fragment, compute;
    uint32_t group_value, binding_value, location_value;
} attributes;

// A struct member or a function parameter: its attributes, name and type.
typedef struct field {
    attributes at;
    const char *name, *type;
    struct field *next;
} field;

typedef struct structure {
    const char *name;
    field *members;
    struct structure *next;
} structure;

// A list built in the arena, kept in order.
typedef struct node {
    void *item;
    struct node *next;
} node;

typedef struct list {
    node *first, *last;
    uint32_t count;
} list;

typedef struct reader {
    const char *p, *end;
    uint32_t line;
    token tok;
    cog_wgsl_reflection *out;
    cog_arena *arena;
    list bindings, entries; // of cog_wgsl_binding and of parsed_entry
    structure *structures;
} reader;

// An entry point, with a vertex one's parameters until its inputs are resolved.
typedef struct parsed_entry {
    cog_wgsl_entry entry;
    field *params;
} parsed_entry;

static void append(reader *r, list *l, void *item) {
    node *n = core_api->arena_alloc_zero(r->arena, sizeof *n, alignof(node));
    n->item = item;
    if (l->last) l->last->next = n;
    else l->first = n;
    l->last = n;
    l->count++;
}

[[gnu::format(printf, 3, 4)]] static void fail(reader *r, uint32_t line, const char *fmt, ...) {
    if (r->out->error) return;
    char message[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof message, fmt, args);
    va_end(args);
    size_t size = strlen(message) + 1;
    r->out->error = memcpy(core_api->arena_alloc(r->arena, size, 1), message, size);
    r->out->error_line = line;
}

static bool failed(const reader *r) {
    return r->out->error != nullptr;
}

// ---- tokens

static bool is_name_start(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

// Skips spaces and comments, counting lines. Block comments nest.
static void skip_space(reader *r) {
    while (r->p < r->end) {
        char c = *r->p;
        if (c == '\n') {
            r->line++;
            r->p++;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f') {
            r->p++;
        } else if (c == '/' && r->p + 1 < r->end && r->p[1] == '/') {
            while (r->p < r->end && *r->p != '\n') r->p++;
        } else if (c == '/' && r->p + 1 < r->end && r->p[1] == '*') {
            uint32_t depth = 0;
            do {
                if (r->p + 1 < r->end && r->p[0] == '/' && r->p[1] == '*') depth++, r->p += 2;
                else if (r->p + 1 < r->end && r->p[0] == '*' && r->p[1] == '/') depth--, r->p += 2;
                else r->line += *r->p++ == '\n';
            } while (depth && r->p < r->end);
        } else {
            return;
        }
    }
}

static void next(reader *r) {
    skip_space(r);
    const char *start = r->p;
    token_kind kind = TOKEN_PUNCT;
    if (r->p == r->end) {
        kind = TOKEN_END;
    } else if (is_name_start((unsigned char)*r->p)) {
        kind = TOKEN_NAME;
        while (r->p < r->end && (is_name_start((unsigned char)*r->p) || is_digit(*r->p))) r->p++;
    } else if (is_digit(*r->p) || (*r->p == '.' && r->p + 1 < r->end && is_digit(r->p[1]))) {
        kind = TOKEN_NUMBER;
        while (r->p < r->end) {
            char c = *r->p++;
            bool exponent = c == 'e' || c == 'E' || c == 'p' || c == 'P';
            if (exponent && r->p < r->end && (*r->p == '+' || *r->p == '-')) r->p++;
            else if (!(is_name_start((unsigned char)c) || is_digit(c) || c == '.')) {
                r->p--;
                break;
            }
        }
    } else {
        r->p++;
    }
    r->tok = (token){kind, start, (size_t)(r->p - start), r->line};
}

static bool is(const reader *r, const char *text) {
    return r->tok.kind != TOKEN_END && strlen(text) == r->tok.len && memcmp(r->tok.ptr, text, r->tok.len) == 0;
}

// Takes the token if it is text.
static bool take(reader *r, const char *text) {
    if (!is(r, text)) return false;
    next(r);
    return true;
}

static const char *copy_token(reader *r, const token *t) {
    char *text = core_api->arena_alloc(r->arena, t->len + 1, 1);
    memcpy(text, t->ptr, t->len);
    text[t->len] = '\0';
    return text;
}

// Takes a name, or fails saying what it should have named.
static const char *take_name(reader *r, const char *what) {
    if (r->tok.kind != TOKEN_NAME) {
        fail(r, r->tok.line, "expected %s's name", what);
        return nullptr;
    }
    const char *name = copy_token(r, &r->tok);
    next(r);
    return name;
}

// Skips a balanced group the current token opens, '(', '[' or '{', through its closing token.
static void skip_group(reader *r) {
    char open = *r->tok.ptr;
    char close = open == '(' ? ')' : open == '[' ? ']' : '}';
    uint32_t depth = 0;
    do {
        if (r->tok.kind == TOKEN_PUNCT && *r->tok.ptr == open) depth++;
        else if (r->tok.kind == TOKEN_PUNCT && *r->tok.ptr == close) depth--;
        next(r);
    } while (depth && r->tok.kind != TOKEN_END);
}

// Passes a type's tokens, up to the first of stops outside its template and brackets, copying them into text when
// given; their length.
static size_t pass_type(reader *r, const char *stops, char *text) {
    size_t len = 0;
    int depth = 0;
    while (r->tok.kind != TOKEN_END) {
        char c = r->tok.kind == TOKEN_PUNCT ? *r->tok.ptr : 0;
        if (depth == 0 && c && strchr(stops, c)) break;
        if (c == '<' || c == '(' || c == '[') depth++;
        else if (c == '>' || c == ')' || c == ']') depth--;
        if (text) memcpy(text + len, r->tok.ptr, r->tok.len);
        len += r->tok.len;
        next(r);
    }
    return len;
}

// Takes a type, its tokens joined without spaces.
static const char *take_type(reader *r, const char *stops) {
    reader start = *r;
    char *text = core_api->arena_alloc(r->arena, pass_type(r, stops, nullptr) + 1, 1);
    *r = start;
    text[pass_type(r, stops, text)] = '\0';
    return text;
}

// Skips a declaration reflection does not read, through its ';', or a stray token.
static void skip_declaration(reader *r) {
    while (r->tok.kind != TOKEN_END) {
        if (take(r, ";")) return;
        if (is(r, "(") || is(r, "[") || is(r, "{")) skip_group(r);
        else next(r);
    }
}

// ---- attributes

// An attribute's one argument, an integer literal, as @group, @binding and @location take it.
static bool take_integer(reader *r, const char *attribute, uint32_t *value) {
    uint32_t line = r->tok.line;
    if (!take(r, "(")) {
        fail(r, line, "@%s has no argument", attribute);
        return false;
    }
    token t = r->tok;
    char *end = nullptr;
    unsigned long long parsed = t.kind == TOKEN_NUMBER ? strtoull(copy_token(r, &t), &end, 0) : 0;
    bool literal = end && (*end == '\0' || ((*end == 'u' || *end == 'i') && end[1] == '\0')) && parsed <= UINT32_MAX;
    if (!literal) {
        fail(r, t.line, "@%s's argument is not an integer literal", attribute);
        return false;
    }
    next(r);
    take(r, ",");
    if (!take(r, ")")) {
        fail(r, r->tok.line, "@%s takes one argument", attribute);
        return false;
    }
    *value = (uint32_t)parsed;
    return true;
}

static void read_attributes(reader *r, attributes *a) {
    *a = (attributes){};
    while (!failed(r) && take(r, "@")) {
        if (r->tok.kind != TOKEN_NAME) {
            fail(r, r->tok.line, "expected an attribute's name after '@'");
            return;
        }
        token name = r->tok;
        next(r);
        if (name.len == 5 && memcmp(name.ptr, "group", 5) == 0) {
            a->group = take_integer(r, "group", &a->group_value);
        } else if (name.len == 7 && memcmp(name.ptr, "binding", 7) == 0) {
            a->binding = take_integer(r, "binding", &a->binding_value);
        } else if (name.len == 8 && memcmp(name.ptr, "location", 8) == 0) {
            a->location = take_integer(r, "location", &a->location_value);
        } else {
            a->builtin |= name.len == 7 && memcmp(name.ptr, "builtin", 7) == 0;
            a->vertex |= name.len == 6 && memcmp(name.ptr, "vertex", 6) == 0;
            a->fragment |= name.len == 8 && memcmp(name.ptr, "fragment", 8) == 0;
            a->compute |= name.len == 7 && memcmp(name.ptr, "compute", 7) == 0;
            if (is(r, "(")) skip_group(r);
        }
    }
}

// ---- declarations

// The sampled textures, by the name before their template.
static const struct {
    const char *name;
    cog_wgsl_dimension dimension;
    bool depth, multisampled;
} sampled_textures[] = {
    {"texture_2d", COG_WGSL_2D},
    {"texture_2d_array", COG_WGSL_2D_ARRAY},
    {"texture_cube", COG_WGSL_CUBE},
    {"texture_3d", COG_WGSL_3D},
    {"texture_multisampled_2d", COG_WGSL_2D, false, true},
    {"texture_depth_2d", COG_WGSL_2D, true},
    {"texture_depth_2d_array", COG_WGSL_2D_ARRAY, true},
    {"texture_depth_cube", COG_WGSL_CUBE, true},
    {"texture_depth_multisampled_2d", COG_WGSL_2D, true, true},
};

static const struct {
    const char *name;
    cog_wgsl_dimension dimension;
} storage_textures[] = {
    {"texture_storage_2d", COG_WGSL_2D},
    {"texture_storage_2d_array", COG_WGSL_2D_ARRAY},
    {"texture_storage_3d", COG_WGSL_3D},
};

// WGSL's names of cog_wgsl_texel's formats, by their value.
static const char *const texels[] = {
    [COG_WGSL_RGBA8UNORM] = "rgba8unorm", [COG_WGSL_RGBA8SNORM] = "rgba8snorm", [COG_WGSL_RGBA8UINT] = "rgba8uint",
    [COG_WGSL_RGBA8SINT] = "rgba8sint", [COG_WGSL_RGBA16UINT] = "rgba16uint", [COG_WGSL_RGBA16SINT] = "rgba16sint",
    [COG_WGSL_RGBA16FLOAT] = "rgba16float", [COG_WGSL_R32UINT] = "r32uint", [COG_WGSL_R32SINT] = "r32sint",
    [COG_WGSL_R32FLOAT] = "r32float", [COG_WGSL_RG32UINT] = "rg32uint", [COG_WGSL_RG32SINT] = "rg32sint",
    [COG_WGSL_RG32FLOAT] = "rg32float", [COG_WGSL_RGBA32UINT] = "rgba32uint", [COG_WGSL_RGBA32SINT] = "rgba32sint",
    [COG_WGSL_RGBA32FLOAT] = "rgba32float", [COG_WGSL_BGRA8UNORM] = "bgra8unorm",
};

// WGSL's access modes, by cog_wgsl_access's value.
static const char *const accesses[] = {
    [COG_WGSL_READ] = "read", [COG_WGSL_WRITE] = "write", [COG_WGSL_READ_WRITE] = "read_write"};

// The index of name in names, a table of count, or 0 for none: the tables' 0 is their NO_ value.
static uint32_t lookup(const char *name, const char *const *names, uint32_t count) {
    for (uint32_t i = 1; i < count; i++)
        if (names[i] && strcmp(names[i], name) == 0) return i;
    return 0;
}

// A type split at its template: its name and up to two arguments, "" where it has fewer; false for more, or text after
// the template. A type has no spaces, so "texture_storage_2d<r32float,write>" gives texture_storage_2d, r32float and
// write. A trailing comma is WGSL's.
typedef struct split_type {
    char name[48], args[2][24];
    uint32_t count;
} split_type;

static bool split(const char *type, split_type *t) {
    *t = (split_type){};
    size_t len = strcspn(type, "<");
    if (len >= sizeof t->name) return false;
    memcpy(t->name, type, len);
    if (!type[len]) return true;
    const char *p = type + len + 1;
    while (*p != '>') {
        size_t arg = strcspn(p, ",>");
        if (t->count == 2 || arg >= sizeof t->args[0] || !p[arg]) return false;
        memcpy(t->args[t->count++], p, arg);
        p += arg;
        if (*p == ',') p++;
    }
    return p[1] == '\0';
}

// A texture's kind, dimension, sample type, format and access from its type; false if it is none reflection reads.
static bool classify_texture(const char *type, cog_wgsl_binding *b) {
    split_type t;
    if (!split(type, &t)) return false;
    for (size_t i = 0; i < sizeof sampled_textures / sizeof sampled_textures[0]; i++) {
        if (strcmp(t.name, sampled_textures[i].name) != 0) continue;
        b->kind = COG_WGSL_TEXTURE;
        b->dimension = sampled_textures[i].dimension;
        b->multisampled = sampled_textures[i].multisampled;
        if (sampled_textures[i].depth) {
            b->sample = COG_WGSL_DEPTH;
            return t.count == 0;
        }
        static const char *const samples[] = {[COG_WGSL_F32] = "f32", [COG_WGSL_I32] = "i32", [COG_WGSL_U32] = "u32"};
        b->sample = lookup(t.args[0], samples, sizeof samples / sizeof samples[0]);
        return t.count == 1 && b->sample;
    }
    for (size_t i = 0; i < sizeof storage_textures / sizeof storage_textures[0]; i++) {
        if (strcmp(t.name, storage_textures[i].name) != 0) continue;
        b->kind = COG_WGSL_STORAGE_TEXTURE;
        b->dimension = storage_textures[i].dimension;
        b->format = lookup(t.args[0], texels, sizeof texels / sizeof texels[0]);
        b->access = lookup(t.args[1], accesses, sizeof accesses / sizeof accesses[0]);
        return t.count == 2 && b->format && b->access;
    }
    return false;
}

// The kind of a binding declared in space, with access, of type; false if it is not one reflection reads.
static bool classify(const char *space, const char *access, const char *type, cog_wgsl_binding *b) {
    if (strcmp(space, "uniform") == 0) {
        b->kind = COG_WGSL_UNIFORM;
        return !*access;
    }
    if (strcmp(space, "storage") == 0) {
        cog_wgsl_access mode = *access ? lookup(access, accesses, sizeof accesses / sizeof accesses[0]) : COG_WGSL_READ;
        b->kind = mode == COG_WGSL_READ_WRITE ? COG_WGSL_STORAGE_READ_WRITE : COG_WGSL_STORAGE_READ;
        return mode == COG_WGSL_READ || mode == COG_WGSL_READ_WRITE;
    }
    if (*space) return false;
    if (strcmp(type, "sampler") == 0) {
        b->kind = COG_WGSL_SAMPLER;
        return true;
    }
    if (strcmp(type, "sampler_comparison") == 0) {
        b->kind = COG_WGSL_SAMPLER_COMPARISON;
        return true;
    }
    return classify_texture(type, b);
}

bool cog_wgsl_writable(const cog_wgsl_binding *binding) {
    return binding->kind == COG_WGSL_STORAGE_READ_WRITE ||
           (binding->kind == COG_WGSL_STORAGE_TEXTURE && binding->access != COG_WGSL_READ);
}

// var<space, access> name: type = initializer; a binding when it has @group and @binding.
static void read_var(reader *r, const attributes *a, uint32_t line) {
    const char *space = "", *access = "";
    if (take(r, "<")) {
        space = take_name(r, "the address space");
        if (take(r, ",")) access = take_name(r, "the access mode");
        if (!take(r, ">") && !failed(r)) fail(r, r->tok.line, "expected '>' after var's address space");
    }
    const char *name = failed(r) ? nullptr : take_name(r, "var");
    const char *type = name && take(r, ":") ? take_type(r, ";=") : "";
    skip_declaration(r);
    if (failed(r) || !a->group || !a->binding) return;
    cog_wgsl_binding *b = core_api->arena_alloc_zero(r->arena, sizeof *b, alignof(cog_wgsl_binding));
    *b = (cog_wgsl_binding){.group = a->group_value, .binding = a->binding_value, .name = name, .type = type};
    if (!classify(space, access, type, b)) {
        fail(r, line, "%s: var%s%s%s%s%s: %s is not a binding gfx reflects", name, *space ? "<" : "", space,
             *access ? ", " : "", access, *space ? ">" : "", type);
        return;
    }
    append(r, &r->bindings, b);
}

// A parameter or struct member list's fields, up to its closing token: attributes, then name: type.
static field *read_fields(reader *r, const char *close, const char *what) {
    field *first = nullptr, **at = &first;
    while (!failed(r) && !take(r, close)) {
        if (r->tok.kind == TOKEN_END) {
            fail(r, r->tok.line, "expected '%s' to end %s", close, what);
            break;
        }
        field *f = core_api->arena_alloc_zero(r->arena, sizeof *f, alignof(field));
        read_attributes(r, &f->at);
        f->name = failed(r) ? nullptr : take_name(r, what);
        if (failed(r)) break;
        if (!take(r, ":")) {
            fail(r, r->tok.line, "expected ':' after %s", f->name);
            break;
        }
        f->type = take_type(r, close[0] == ')' ? ",)" : ",}");
        take(r, ",");
        *at = f;
        at = &f->next;
    }
    return first;
}

static void read_struct(reader *r) {
    structure *s = core_api->arena_alloc_zero(r->arena, sizeof *s, alignof(structure));
    s->name = take_name(r, "struct");
    if (failed(r)) return;
    if (!take(r, "{")) {
        fail(r, r->tok.line, "expected '{' after struct %s", s->name);
        return;
    }
    s->members = read_fields(r, "}", "a struct member");
    s->next = r->structures;
    r->structures = s;
}

// fn name(params) -> result { body }; an entry point when a is @vertex, @fragment or @compute.
static void read_fn(reader *r, const attributes *a) {
    const char *name = take_name(r, "fn");
    if (failed(r)) return;
    if (!take(r, "(")) {
        fail(r, r->tok.line, "expected '(' after fn %s", name);
        return;
    }
    field *params = read_fields(r, ")", "a parameter");
    while (!failed(r) && r->tok.kind != TOKEN_END && !is(r, "{")) {
        if (is(r, "(") || is(r, "[")) skip_group(r);
        else next(r);
    }
    if (is(r, "{")) skip_group(r);
    if (failed(r) || !(a->vertex || a->fragment || a->compute)) return;
    parsed_entry *e = core_api->arena_alloc_zero(r->arena, sizeof *e, alignof(parsed_entry));
    cog_wgsl_stage stage = a->vertex ? COG_WGSL_VERTEX : a->fragment ? COG_WGSL_FRAGMENT : COG_WGSL_COMPUTE;
    e->entry = (cog_wgsl_entry){.stage = stage, .name = name};
    if (a->vertex) e->params = params;
    append(r, &r->entries, e);
}

// ---- the result

static const structure *find_structure(const reader *r, const char *name) {
    for (const structure *s = r->structures; s; s = s->next)
        if (strcmp(s->name, name) == 0) return s;
    return nullptr;
}

// Adds f as an input when it has a @location; passes when given an array.
static uint32_t add_input(const field *f, cog_wgsl_input *inputs, uint32_t count) {
    if (!f->at.location) return count;
    if (inputs) inputs[count] = (cog_wgsl_input){.location = f->at.location_value, .name = f->name, .type = f->type};
    return count + 1;
}

// A vertex entry point's inputs into inputs, or their count when inputs is NULL.
static uint32_t collect_inputs(const reader *r, const field *params, cog_wgsl_input *inputs) {
    uint32_t count = 0;
    for (const field *p = params; p; p = p->next) {
        const structure *s = p->at.location || p->at.builtin ? nullptr : find_structure(r, p->type);
        if (!s) count = add_input(p, inputs, count);
        for (const field *m = s ? s->members : nullptr; m; m = m->next) count = add_input(m, inputs, count);
    }
    return count;
}

static void finish(reader *r) {
    cog_wgsl_reflection *out = r->out;
    cog_wgsl_binding *bindings =
        core_api->arena_alloc_zero(r->arena, (r->bindings.count + 1) * sizeof *bindings, alignof(cog_wgsl_binding));
    uint32_t i = 0;
    for (node *n = r->bindings.first; n; n = n->next, i++) {
        bindings[i] = *(cog_wgsl_binding *)n->item;
        if (bindings[i].group + 1 > out->group_count) out->group_count = bindings[i].group + 1;
    }
    out->bindings = bindings;
    out->binding_count = r->bindings.count;

    cog_wgsl_entry *entries =
        core_api->arena_alloc_zero(r->arena, (r->entries.count + 1) * sizeof *entries, alignof(cog_wgsl_entry));
    i = 0;
    for (node *n = r->entries.first; n; n = n->next, i++) {
        parsed_entry *e = n->item;
        entries[i] = e->entry;
        uint32_t count = collect_inputs(r, e->params, nullptr);
        cog_wgsl_input *inputs = core_api->arena_alloc_zero(r->arena, (count + 1) * sizeof *inputs, alignof(cog_wgsl_input));
        collect_inputs(r, e->params, inputs);
        entries[i].inputs = inputs;
        entries[i].input_count = count;
    }
    out->entries = entries;
    out->entry_count = r->entries.count;
}

cog_wgsl_reflection *cog_wgsl_reflect(cog_bytes text) {
    cog_arena *arena = core_api->arena_create(block_size);
    cog_wgsl_reflection *out = core_api->arena_alloc_zero(arena, sizeof *out, alignof(cog_wgsl_reflection));
    out->arena = arena;
    const char *p = text.size ? text.ptr : "";
    reader r = {.p = p, .end = p + text.size, .line = 1, .out = out, .arena = arena};
    next(&r);
    while (r.tok.kind != TOKEN_END && !failed(&r)) {
        attributes a;
        uint32_t line = r.tok.line;
        read_attributes(&r, &a);
        if (failed(&r)) break;
        if (take(&r, "var")) read_var(&r, &a, line);
        else if (take(&r, "fn")) read_fn(&r, &a);
        else if (take(&r, "struct")) read_struct(&r);
        else skip_declaration(&r);
    }
    if (!failed(&r)) finish(&r);
    return out;
}

void cog_wgsl_reflection_destroy(cog_wgsl_reflection *reflection) {
    if (reflection) core_api->arena_destroy(reflection->arena);
}

const cog_wgsl_binding *cog_wgsl_find_binding(const cog_wgsl_reflection *reflection, const char *name) {
    if (!reflection || !name) return nullptr;
    for (uint32_t i = 0; i < reflection->binding_count; i++)
        if (strcmp(reflection->bindings[i].name, name) == 0) return &reflection->bindings[i];
    return nullptr;
}
