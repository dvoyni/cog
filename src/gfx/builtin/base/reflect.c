// WGSL reflection (architecture.md, Graphics, Shaders and pipelines): a module read at the level of its declarations,
// as tokens, with no device. At module scope it reads attributes, then a var, fn, struct, alias or const; every other
// declaration is skipped to its ';', and a function's body to its closing brace, so nothing inside one is read. A
// vertex entry point's struct parameters and the fields of uniforms are resolved once the whole module is read, since
// WGSL declares in any order.

#include "gfx/builtin/base/base.h"
#include "core/api.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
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
    const char *align, *size; // the module's, from the argument of @align and of @size on; NULL for none
} attributes;

typedef struct declaration declaration;

// How a type lies in memory, by WGSL's rules.
typedef struct layout {
    uint32_t size, align; // in bytes; a size of 0 = not worked out, and of the rest only structure holds
    cog_wgsl_scalar scalar;
    uint32_t components, count, stride; // as cog_wgsl_field's, but for components, which NO_SCALAR may leave set
    const declaration *structure;       // a struct's own, NULL for any other type
} layout;

// A struct member or a function parameter: its attributes, name and type.
typedef struct field {
    attributes at;
    const char *name;
    const char *text; // the module's, from its type on
    layout layout;    // a member's, once its struct is laid out, or a uniform's
    uint32_t offset;  // a member's, from its struct's start
    struct field *next;
} field;

// A module-scope struct, alias or const. The last two stay unread until a uniform's layout needs them.
struct declaration {
    const char *name;
    field *members;   // a struct's
    const char *text; // the module's, from an alias's type or a const's value on; NULL for a struct
    bool is_const;
    bool worked_out;  // or being worked out, so that one that holds itself ends
    layout layout;    // a struct's or an alias's
    double value;     // a const's, NAN for one that is not worked out
    struct declaration *next;
};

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
    list bindings, fields, entries; // of parsed_binding, of cog_wgsl_field and of parsed_entry
    declaration *declarations;
} reader;

typedef struct parsed_binding {
    cog_wgsl_binding binding;
    const char *text; // the module's, from its type on
} parsed_binding;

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

static bool is_text(const token *t, const char *text) {
    return t->kind != TOKEN_END && strlen(text) == t->len && memcmp(t->ptr, text, t->len) == 0;
}

static bool is(const reader *r, const char *text) {
    return is_text(&r->tok, text);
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

// An integer literal's value, false for any other token and for one past 32 bits.
static bool parse_integer(reader *r, const token *t, uint32_t *value) {
    if (t->kind != TOKEN_NUMBER) return false;
    char *end;
    unsigned long long parsed = strtoull(copy_token(r, t), &end, 0);
    *value = (uint32_t)parsed;
    return (*end == '\0' || ((*end == 'u' || *end == 'i') && end[1] == '\0')) && parsed <= UINT32_MAX;
}

// An attribute's one argument, an integer literal, as @group, @binding and @location take it.
static bool take_integer(reader *r, const char *attribute, uint32_t *value) {
    uint32_t line = r->tok.line;
    if (!take(r, "(")) {
        fail(r, line, "@%s has no argument", attribute);
        return false;
    }
    token t = r->tok;
    if (!parse_integer(r, &t, value)) {
        fail(r, t.line, "@%s's argument is not an integer literal", attribute);
        return false;
    }
    next(r);
    take(r, ",");
    if (!take(r, ")")) {
        fail(r, r->tok.line, "@%s takes one argument", attribute);
        return false;
    }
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
        if (is_text(&name, "group")) {
            a->group = take_integer(r, "group", &a->group_value);
        } else if (is_text(&name, "binding")) {
            a->binding = take_integer(r, "binding", &a->binding_value);
        } else if (is_text(&name, "location")) {
            a->location = take_integer(r, "location", &a->location_value);
        } else {
            a->builtin |= is_text(&name, "builtin");
            a->vertex |= is_text(&name, "vertex");
            a->fragment |= is_text(&name, "fragment");
            a->compute |= is_text(&name, "compute");
            if (is_text(&name, "align")) a->align = r->p;
            if (is_text(&name, "size")) a->size = r->p;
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
    bool typed = name && take(r, ":");
    const char *text = r->tok.ptr;
    const char *type = typed ? take_type(r, ";=") : "";
    skip_declaration(r);
    if (failed(r) || !a->group || !a->binding) return;
    parsed_binding *parsed = core_api->arena_alloc_zero(r->arena, sizeof *parsed, alignof(parsed_binding));
    parsed->text = text;
    cog_wgsl_binding *b = &parsed->binding;
    *b = (cog_wgsl_binding){.group = a->group_value, .binding = a->binding_value, .name = name, .type = type};
    if (!classify(space, access, type, b)) {
        fail(r, line, "%s: var%s%s%s%s%s: %s is not a binding gfx reflects", name, *space ? "<" : "", space,
             *access ? ", " : "", access, *space ? ">" : "", type);
        return;
    }
    append(r, &r->bindings, parsed);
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
        f->text = r->tok.ptr;
        pass_type(r, close[0] == ')' ? ",)" : ",}", nullptr);
        take(r, ",");
        *at = f;
        at = &f->next;
    }
    return first;
}

// struct name { members }; alias name = type; or const name: type = value;
static void read_declaration(reader *r) {
    bool is_struct = is(r, "struct"), is_const = is(r, "const");
    next(r);
    declaration *d = core_api->arena_alloc_zero(r->arena, sizeof *d, alignof(declaration));
    d->is_const = is_const;
    d->name = take_name(r, is_struct ? "struct" : is_const ? "const" : "alias");
    if (failed(r)) return;
    if (is_struct) {
        if (!take(r, "{")) {
            fail(r, r->tok.line, "expected '{' after struct %s", d->name);
            return;
        }
        d->members = read_fields(r, "}", "a struct member");
    } else {
        if (take(r, ":")) pass_type(r, ";=", nullptr);
        d->text = r->p;
        skip_declaration(r);
    }
    d->value = NAN;
    d->next = r->declarations;
    r->declarations = d;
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

// ---- layouts

// The declaration the current token names, NULL for none.
static declaration *find_declaration(const reader *r) {
    for (declaration *d = r->declarations; d; d = d->next)
        if (is(r, d->name)) return d;
    return nullptr;
}

// Moves r to text, a place in the module.
static void go_to(reader *r, const char *text) {
    r->p = text;
    next(r);
}

static void work_out(reader *r, declaration *d);

// Takes integers, consts and sums in parentheses joined by +, -, * and /: at level 0 any of them, at 1 those joined by
// * and / alone, and at 2 a single one. NAN where it starts with any other; what follows is the caller's to check.
static double take_sum(reader *r, int level) {
    double value = NAN;
    uint32_t literal;
    token t = r->tok;
    declaration *d = find_declaration(r);
    next(r);
    if (d) {
        work_out(r, d);
        value = d->value;
    } else if (is_text(&t, "(")) {
        value = take_sum(r, 0);
        if (!take(r, ")")) return NAN;
    } else if (parse_integer(r, &t, &literal)) {
        value = literal;
    }
    while (level < 2) {
        bool product = is(r, "*") || is(r, "/");
        if (!product && (level == 1 || !(is(r, "+") || is(r, "-")))) break;
        char symbol = *r->tok.ptr;
        next(r);
        double right = take_sum(r, product ? 2 : 1);
        if (symbol == '*') value *= right;
        else if (symbol == '/') value = trunc(value / right);
        else value += symbol == '+' ? right : -right;
    }
    return value;
}

// Takes a count or a size, and a comma after it, through close: 0 for one that is not worked out, or past
// cog_gfx_max_uniform_size, so that their sums and products stay within 32 bits.
static uint32_t take_size(reader *r, const char *close) {
    double value = take_sum(r, 0);
    take(r, ",");
    return take(r, close) && value > 0 && value <= cog_gfx_max_uniform_size ? (uint32_t)value : 0;
}

// value up to a multiple of step, a power of 2.
static uint32_t round_up(uint32_t value, uint32_t step) {
    return (value + step - 1) & ~(step - 1);
}

// The argument of an @align or a @size at text, or absent where text is NULL.
static uint32_t read_size_argument(reader *r, const char *text, uint32_t absent) {
    if (!text) return absent;
    go_to(r, text);
    return take_size(r, ")");
}

static void take_type_layout(reader *r, layout *out);

// Lays a struct's members out one after another, each at a multiple of its alignment.
static void lay_out(reader *r, declaration *s) {
    s->layout.structure = s;
    uint32_t end = 0, align = 1;
    for (field *f = s->members; f; f = f->next) {
        go_to(r, f->text);
        take_type_layout(r, &f->layout);
        uint32_t member_align = read_size_argument(r, f->at.align, f->layout.align);
        uint32_t member_size = read_size_argument(r, f->at.size, f->layout.size);
        if (!f->layout.size || !member_align || !member_size) return;
        end = round_up(end, member_align);
        f->offset = end;
        end += member_size;
        if (end > cog_gfx_max_uniform_size) return;
        if (member_align > align) align = member_align;
    }
    s->layout.size = round_up(end, align);
    s->layout.align = align;
}

// Takes a type into out, given zeroed: its size stays 0 for one that no uniform may hold, or that is not worked out.
// Its numbers are of 4 bytes, since cog asks no device for f16.
static void take_type_layout(reader *r, layout *out) {
    token t = r->tok;
    declaration *d = find_declaration(r);
    next(r);
    if (d) {
        work_out(r, d);
        *out = d->layout;
        return;
    }
    if (is_text(&t, "array")) {
        take(r, "<");
        take_type_layout(r, out);
        uint32_t count = take(r, ",") ? take_size(r, ">") : 0;
        out->structure = nullptr;
        if (!out->size) return;
        out->stride = round_up(out->size, out->align);
        if (out->count) out->scalar = COG_WGSL_NO_SCALAR;
        out->size = count <= cog_gfx_max_uniform_size / out->stride ? count * out->stride : 0;
        out->count = count;
        return;
    }

    // f32 and its like, vec3f, vec3<f32>, mat4x3f or mat4x3<f32>.
    size_t prefix = t.len < 4 ? 0 : memcmp(t.ptr, "vec", 3) == 0 ? 4 : memcmp(t.ptr, "mat", 3) == 0 ? 6 : 0;
    if (t.len < prefix) return;
    if (t.len == prefix) {
        if (take(r, "<")) take_type_layout(r, out);
        take(r, ",");
        take(r, ">");
    } else if (prefix ? t.len == prefix + 1 : t.len == 3 && memcmp(t.ptr + 1, "32", 2) == 0) {
        static const char kinds[] = {
            [COG_WGSL_SCALAR_F32] = 'f', [COG_WGSL_SCALAR_I32] = 'i', [COG_WGSL_SCALAR_U32] = 'u'};
        out->scalar = COG_WGSL_SCALAR_U32;
        while (out->scalar && kinds[out->scalar] != t.ptr[prefix]) out->scalar--;
    }
    uint32_t columns = prefix == 6 ? (uint32_t)(t.ptr[3] - '0') : 1;
    uint32_t rows = prefix ? (uint32_t)(t.ptr[prefix - 1] - '0') : 1;
    out->size = 0;
    if (!out->scalar || rows - 1 > 3 || columns - 1 > 3) return;
    out->components = rows;
    out->align = rows == 3 ? 16 : rows * 4;
    out->size = rows * 4;
    if (prefix < 6) return;
    out->scalar = COG_WGSL_NO_SCALAR;
    out->size = columns * out->align;
}

// Works out d's value or layout, once.
static void work_out(reader *r, declaration *d) {
    if (d->worked_out) return;
    d->worked_out = true;
    const char *back = r->tok.ptr;
    if (d->text) go_to(r, d->text);
    if (d->is_const) {
        double value = take_sum(r, 0);
        if (is(r, ";")) d->value = value;
    } else if (d->text) {
        take_type_layout(r, &d->layout);
    } else {
        lay_out(r, d);
    }
    go_to(r, back);
}

// ---- the result

// Adds f as an input when it has a @location; passes when given an array.
static uint32_t add_input(reader *r, const field *f, cog_wgsl_input *inputs, uint32_t count) {
    if (!f->at.location) return count;
    if (inputs) {
        go_to(r, f->text);
        const char *type = take_type(r, ",)}");
        inputs[count] = (cog_wgsl_input){.location = f->at.location_value, .name = f->name, .type = type};
    }
    return count + 1;
}

// A vertex entry point's inputs into inputs, or their count when inputs is NULL.
static uint32_t collect_inputs(reader *r, const field *params, cog_wgsl_input *inputs) {
    uint32_t count = 0;
    for (const field *p = params; p; p = p->next) {
        go_to(r, p->text);
        const declaration *s = p->at.location || p->at.builtin ? nullptr : find_declaration(r);
        if (!s) count = add_input(r, p, inputs, count);
        for (const field *m = s ? s->members : nullptr; m; m = m->next) count = add_input(r, m, inputs, count);
    }
    return count;
}

// Adds the fields of the uniform b to r's. One whose size is not worked out gives names alone, none to be set.
static void add_fields(reader *r, const parsed_binding *b) {
    field uniform = {.name = b->binding.name};
    go_to(r, b->text);
    take_type_layout(r, &uniform.layout);
    const declaration *s = uniform.layout.structure;
    for (const field *f = s ? s->members : &uniform; f; f = f->next) {
        cog_wgsl_field *out = core_api->arena_alloc_zero(r->arena, sizeof *out, alignof(cog_wgsl_field));
        out->group = b->binding.group;
        out->binding = b->binding.binding;
        out->name = f->name;
        append(r, &r->fields, out);
        if (!uniform.layout.size) continue;
        out->scalar = f->layout.scalar;
        out->components = f->layout.scalar ? f->layout.components : 0;
        out->offset = f->offset;
        out->count = f->layout.count;
        out->stride = f->layout.stride;
        out->uniform_size = uniform.layout.size;
    }
}

// l's items, the first size bytes of each, copied into an array.
static void *copy_items(reader *r, const list *l, size_t size) {
    char *items = core_api->arena_alloc_zero(r->arena, (l->count + 1) * size, alignof(max_align_t));
    char *at = items;
    for (node *n = l->first; n; n = n->next, at += size) memcpy(at, n->item, size);
    return items;
}

static void finish(reader *r) {
    cog_wgsl_reflection *out = r->out;
    out->bindings = copy_items(r, &r->bindings, sizeof *out->bindings);
    out->binding_count = r->bindings.count;
    for (node *n = r->bindings.first; n; n = n->next) {
        const parsed_binding *b = n->item;
        if (b->binding.group + 1 > out->group_count) out->group_count = b->binding.group + 1;
        if (b->binding.kind == COG_WGSL_UNIFORM) add_fields(r, b);
    }
    out->fields = copy_items(r, &r->fields, sizeof *out->fields);
    out->field_count = r->fields.count;

    cog_wgsl_entry *entries = copy_items(r, &r->entries, sizeof *entries);
    uint32_t i = 0;
    for (node *n = r->entries.first; n; n = n->next, i++) {
        parsed_entry *e = n->item;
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
        else if (is(&r, "struct") || is(&r, "alias") || is(&r, "const")) read_declaration(&r);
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
