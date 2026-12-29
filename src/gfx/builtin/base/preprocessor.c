// The WGSL preprocessor (api.md, Shaders), carried from the Go engine's libs/wgsl/preprocessor at 6986f91c, itself
// v1's, with its rules. One run splices the root and its includes into a list of output lines, collecting every
// declaration first, then chooses the branches, so a #define holds for its whole shader wherever it stands.

#include "gfx/builtin/base/base.h"
#include "core/api.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// The arenas' block size: the result's, and the scratch a run works in.
constexpr size_t block_size = 16 * 1024;

// The preprocessor's keywords. The set is closed: both sigils are reserved at the start of a line, so a word not in
// it is an error rather than text handed to the device, whose lexer would die in text nobody wrote.
enum kind { KIND_NONE, KIND_INCLUDE, KIND_DEFINE, KIND_CONST, KIND_IF, KIND_ELIF, KIND_ELSE, KIND_ENDIF };

static const char *const keywords[] = {
    [KIND_INCLUDE] = "include", [KIND_DEFINE] = "define", [KIND_CONST] = "const", [KIND_IF] = "if",
    [KIND_ELIF] = "elif",       [KIND_ELSE] = "else",     [KIND_ENDIF] = "endif",
};

// A parsed #if or #elif condition: a name, or an operator over its terms. There is no comparison and no const
// operand: #if never reasons about a value.
struct cond {
    char op;                   // 0 for a name, otherwise '!', '&' or '|'
    const char *name;          // for op 0
    struct cond *terms, *next; // op's operands, and the next operand of the same operator
};

// One output line: its text, where it came from, and the conditional directive it was, if any.
struct line {
    char *text;
    cog_wgsl_location at;
    enum kind kind;
    struct cond *cond;
    struct line *next;
};

// One source line's directive, with what it holds.
struct scanned {
    enum kind kind;
    const char *argument;
    struct cond *cond;
};

// A source spliced, and the #include line that opened it; up is its includer, NULL for the root. Its name is the
// result's, for the line map.
struct frame {
    const char *name;
    cog_wgsl_location from;
    struct frame *up, *next;
};

// A name with the line that declared it, or a define given with its value (NULL for a flag).
struct decl {
    const char *name;
    const char *value;
    cog_wgsl_location at;
    struct decl *next;
};

// One run. Its work is in scratch, freed when it returns; the result keeps only its own.
struct pre {
    cog_wgsl *out;
    cog_arena *scratch;
    cog_wgsl_lookup_fn lookup;
    void *payload;

    struct decl *given;            // the defines given, the last of each name, sorted by name
    struct line *first, *last;     // the output, in order
    struct frame *frames;          // every source spliced so far, so each is spliced once
    struct decl *defines, *consts; // the declarations, by name

    // WGSL's directives: enable's names, then requires', sorted, each with the first line it came from, and the
    // diagnostics by rule, sorted, each value the directive's text.
    struct {
        struct decl *names;
        cog_wgsl_location at;
    } merged[2];
    struct decl *diagnostics;

    struct decl *flags; // the names #ifs test and #consts declare, in the order first met, a const's with its value
};

static const char *const merged_words[] = {"enable", "requires"};

// ---- text in the arena

struct span {
    const char *ptr;
    size_t len;
};

static struct span span_of(const char *text) {
    return (struct span){text, strlen(text)};
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f' || c == '\n';
}

static bool is_keyword_byte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_name_byte(char c) {
    return is_keyword_byte(c) || (c >= '0' && c <= '9') || c == '_';
}

// Whether text is a non-empty run of name bytes.
static bool is_name(struct span text) {
    if (text.len == 0) return false;
    for (size_t i = 0; i < text.len; i++)
        if (!is_name_byte(text.ptr[i])) return false;
    return true;
}

static struct span trim_left(struct span s) {
    while (s.len && (*s.ptr == ' ' || *s.ptr == '\t')) s.ptr++, s.len--;
    return s;
}

static struct span trim(struct span s) {
    while (s.len && is_space(*s.ptr)) s.ptr++, s.len--;
    while (s.len && is_space(s.ptr[s.len - 1])) s.len--;
    return s;
}

static bool span_is(struct span s, const char *text) {
    return strlen(text) == s.len && memcmp(s.ptr, text, s.len) == 0;
}

static char *dup_in(cog_arena *arena, struct span s) {
    char *copy = core_api->arena_alloc(arena, s.len + 1, 1);
    if (s.len) memcpy(copy, s.ptr, s.len);
    copy[s.len] = '\0';
    return copy;
}

static char *dup(struct pre *p, struct span s) {
    return dup_in(p->scratch, s);
}

// A copy of text in the result's arena.
static const char *keep(struct pre *p, const char *text) {
    return dup_in(p->out->arena, span_of(text));
}

static void *zeroed_in(cog_arena *arena, size_t size) {
    return core_api->arena_alloc_zero(arena, size, alignof(max_align_t));
}

static void *zeroed(struct pre *p, size_t size) {
    return zeroed_in(p->scratch, size);
}

[[gnu::format(printf, 2, 0)]] static char *vformat(struct pre *p, const char *fmt, va_list args) {
    va_list measure;
    va_copy(measure, args);
    int size = vsnprintf(nullptr, 0, fmt, measure);
    va_end(measure);
    char *text = core_api->arena_alloc(p->scratch, (size_t)size + 1, 1);
    vsnprintf(text, (size_t)size + 1, fmt, args);
    return text;
}

[[gnu::format(printf, 2, 3)]] static char *format(struct pre *p, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    char *text = vformat(p, fmt, args);
    va_end(args);
    return text;
}

// A growing string in the scratch arena, always terminated once anything is put.
struct buf {
    char *ptr;
    size_t len, cap;
};

static void put(struct pre *p, struct buf *b, struct span s) {
    if (b->len + s.len + 1 > b->cap) {
        size_t cap = 2 * (b->len + s.len + 1);
        char *grown = core_api->arena_alloc(p->scratch, cap, 1);
        if (b->len) memcpy(grown, b->ptr, b->len);
        b->ptr = grown;
        b->cap = cap;
    }
    if (s.len) memcpy(b->ptr + b->len, s.ptr, s.len);
    b->len += s.len;
    b->ptr[b->len] = '\0';
}

int cog_wgsl_place(cog_wgsl_location at, uint32_t column, char *buffer, size_t size) {
    if (!at.source[0])
        return column ? snprintf(buffer, size, "line %u, column %u", at.line, column)
                      : snprintf(buffer, size, "line %u", at.line);
    return column ? snprintf(buffer, size, "%s:%u:%u", at.source, at.line, column)
                  : snprintf(buffer, size, "%s:%u", at.source, at.line);
}

static const char *where(struct pre *p, cog_wgsl_location at) {
    size_t size = (size_t)cog_wgsl_place(at, 0, nullptr, 0) + 1;
    char *text = core_api->arena_alloc(p->scratch, size, 1);
    cog_wgsl_place(at, 0, text, size);
    return text;
}

// ---- errors

static struct frame *find_frame(struct pre *p, const char *name) {
    for (struct frame *f = p->frames; f; f = f->next)
        if (strcmp(f->name, name) == 0) return f;
    return nullptr;
}

// Fails the run at line at, and at a conflict's other line if other isn't NULL; with no line for a NULL at. The error
// reads "<at>: <message>; included through <the #include lines that led to at's source, from the root down>". Every
// caller returns at once, so the first refusal is the one kept.
[[gnu::format(printf, 4, 5)]] static bool refuse(struct pre *p, const cog_wgsl_location *at,
                                                 const cog_wgsl_location *other, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const char *message = vformat(p, fmt, args);
    va_end(args);
    cog_wgsl *out = p->out;
    if (!at) {
        out->error = keep(p, message);
        return false;
    }

    cog_wgsl_location *lines = zeroed_in(out->arena, sizeof *lines * 2);
    lines[0] = *at;
    if (other) lines[1] = *other;
    out->at = lines;
    out->at_count = other ? 2 : 1;

    const struct frame *source = find_frame(p, at->source);
    for (const struct frame *f = source; f && f->up; f = f->up) out->chain_count++;
    cog_wgsl_location *chain = zeroed_in(out->arena, sizeof *chain * (out->chain_count ? out->chain_count : 1));
    uint32_t i = out->chain_count;
    for (const struct frame *f = source; f && f->up; f = f->up) chain[--i] = f->from;
    out->chain = chain;

    struct buf text = {};
    put(p, &text, span_of(format(p, "%s: %s", where(p, *at), message)));
    for (i = 0; i < out->chain_count; i++) {
        put(p, &text, span_of(i == 0 ? "; included through " : ", "));
        put(p, &text, span_of(where(p, chain[i])));
    }
    out->error = keep(p, text.ptr);
    return false;
}

// ---- lines and comments

// Splits a source into lines in one copy of it, without their terminators and any '\r' before each, so a CRLF
// source preprocesses as an LF one does.
static char **split_lines(struct pre *p, cog_bytes text, uint32_t *count) {
    char *copy = dup(p, (struct span){text.size ? text.ptr : "", text.size});
    size_t size = text.size;
    uint32_t parts = 1;
    for (size_t i = 0; i < size; i++) parts += copy[i] == '\n';
    if (parts > 1 && copy[size - 1] == '\n') parts--;
    char **lines = zeroed(p, sizeof *lines * parts);
    char *line = copy;
    for (uint32_t i = 0; i < parts; i++) {
        size_t len = strcspn(line, "\n");
        lines[i] = line;
        line[len] = '\0';
        if (len && line[len - 1] == '\r') line[len - 1] = '\0';
        line += len + 1;
    }
    *count = parts;
    return lines;
}

// Turns every byte but a tab into a space, so a consumed directive, a dropped line or a comment keeps its place.
static void blank(char *text, size_t len) {
    for (size_t i = 0; i < len; i++)
        if (text[i] != '\t') text[i] = ' ';
}

// Whether the "//" at index opens a directive rather than a comment: it is "//#", and the line's first
// non-whitespace.
static bool is_directive_sigil(const char *line, size_t len, size_t index) {
    if (index + 2 >= len || line[index + 2] != '#') return false;
    for (size_t i = 0; i < index; i++)
        if (line[i] != ' ' && line[i] != '\t') return false;
    return true;
}

// Blanks every comment of a source's lines in place. One pass, left to right, the first opener winning: a block
// comment is always a comment, around a line-start #if too, which makes it the reliable way to disable a region;
// block comments nest, as WGSL's do. "//" opens a comment unless it is "//#" at the line's first non-whitespace,
// measured on the text blanked so far. WGSL has no string literals, so the scan is exact without a lexer.
static void blank_comments(char **lines, uint32_t count) {
    int depth = 0;
    for (uint32_t l = 0; l < count; l++) {
        char *line = lines[l];
        size_t len = strlen(line);
        for (size_t at = 0; at < len;) {
            bool opens = at + 1 < len && line[at] == '/' && line[at + 1] == '*';
            if (depth > 0) {
                bool closes = at + 1 < len && line[at] == '*' && line[at + 1] == '/';
                if (closes || opens) {
                    depth += opens ? 1 : -1;
                    blank(line + at, 2);
                    at += 2;
                } else {
                    blank(line + at, 1);
                    at++;
                }
                continue;
            }
            if (opens) {
                depth++;
                blank(line + at, 2);
                at += 2;
                continue;
            }
            if (at + 1 < len && line[at] == '/' && line[at + 1] == '/') {
                if (!is_directive_sigil(line, len, at)) blank(line + at, len - at);
                break;
            }
            at++;
        }
    }
}

// ---- directives

struct directive {
    bool sigil;           // a line-start # or //#, whether or not the keyword is known
    enum kind kind;       // KIND_NONE for an unknown keyword
    struct span keyword;  // as written
    struct span argument; // everything after the keyword, trimmed
};

// Reads a line-start directive from a line whose comments are blanked, which is what makes `/* c */ #if X` live.
static struct directive parse_directive(const char *line) {
    struct span rest = trim_left(span_of(line));
    if (rest.len >= 3 && memcmp(rest.ptr, "//#", 3) == 0) {
        rest.ptr += 3, rest.len -= 3;
    } else if (rest.len >= 1 && rest.ptr[0] == '#') {
        rest.ptr += 1, rest.len -= 1;
    } else {
        return (struct directive){};
    }
    size_t end = 0;
    while (end < rest.len && is_keyword_byte(rest.ptr[end])) end++;
    struct directive d = {
        .sigil = true,
        .keyword = {rest.ptr, end},
        .argument = trim((struct span){rest.ptr + end, rest.len - end}),
    };
    for (enum kind k = KIND_INCLUDE; k <= KIND_ENDIF; k++)
        if (span_is(d.keyword, keywords[k])) d.kind = k;
    return d;
}

// ---- conditions

// Parses one condition by two productions:
//
//     expression := term (('&' term)... | ('|' term)...)
//     term       := '!' term | NAME | '(' expression ')'
//
// & and | have no precedence between them, so mixing them at one level does not parse. ! binds to one name or a
// parenthesised group.
struct parser {
    struct pre *p;
    const char *text;
    size_t at;
    const char *error;
};

static void skip_space(struct parser *c) {
    while (c->text[c->at] == ' ' || c->text[c->at] == '\t') c->at++;
}

static struct cond *parse_expression(struct parser *c);

static struct cond *parse_term(struct parser *c) {
    skip_space(c);
    char at = c->text[c->at];
    if (at == '\0') {
        c->error = "condition ends after an operator";
        return nullptr;
    }
    if (at == '!') {
        c->at++;
        struct cond *term = parse_term(c);
        if (!term) return nullptr;
        struct cond *not = zeroed(c->p, sizeof *not);
        *not = (struct cond){.op = '!', .terms = term};
        return not;
    }
    if (at == '(') {
        c->at++;
        struct cond *inner = parse_expression(c);
        if (!inner) return nullptr;
        skip_space(c);
        if (c->text[c->at] != ')') {
            c->error = "unclosed `(` in condition";
            return nullptr;
        }
        c->at++;
        return inner;
    }
    if (is_name_byte(at)) {
        size_t start = c->at;
        while (is_name_byte(c->text[c->at])) c->at++;
        struct cond *name = zeroed(c->p, sizeof *name);
        name->name = dup(c->p, (struct span){c->text + start, c->at - start});
        return name;
    }
    c->error = format(c->p, "unexpected `%c` in condition", at);
    return nullptr;
}

static struct cond *parse_expression(struct parser *c) {
    struct cond *first = parse_term(c);
    if (!first) return nullptr;
    skip_space(c);
    char op = c->text[c->at];
    if (op != '&' && op != '|') return first;
    struct cond *group = zeroed(c->p, sizeof *group);
    *group = (struct cond){.op = op, .terms = first};
    for (struct cond *last = first;;) {
        skip_space(c);
        char next = c->text[c->at];
        if (next != '&' && next != '|') return group;
        if (next != op) {
            c->error = "`&` and `|` do not mix without parentheses; write `A | (B & C)` or `(A | B) & C`";
            return nullptr;
        }
        c->at++;
        last->next = parse_term(c);
        if (!last->next) return nullptr;
        last = last->next;
    }
}

// The condition of an #if or #elif, or NULL with *error set.
static struct cond *parse_condition(struct pre *p, const char *text, const char **error) {
    struct parser c = {.p = p, .text = text};
    skip_space(&c);
    if (text[c.at] == '\0') {
        *error = "empty condition";
        return nullptr;
    }
    struct cond *parsed = parse_expression(&c);
    if (parsed) {
        skip_space(&c);
        if (text[c.at] != '\0') {
            c.error = format(p, "unexpected `%c` in condition", text[c.at]);
            parsed = nullptr;
        }
    }
    *error = c.error;
    return parsed;
}

static struct decl *find(struct decl *list, const char *name) {
    for (; list; list = list->next)
        if (strcmp(list->name, name) == 0) return list;
    return nullptr;
}

// The entry for name in the sorted list, added at at if it has none.
static struct decl *add_sorted(struct pre *p, struct decl **list, const char *name, cog_wgsl_location at) {
    while (*list && strcmp((*list)->name, name) < 0) list = &(*list)->next;
    if (*list && strcmp((*list)->name, name) == 0) return *list;
    struct decl *added = zeroed(p, sizeof *added);
    *added = (struct decl){.name = name, .at = at, .next = *list};
    return *list = added;
}

// Whether a name is a flag: declared by a #define, or given without a value. An undefined name is false, always:
// there is no #undef, so absent is the only spelling of a flag that is off.
static bool is_flag(struct pre *p, const char *name) {
    if (find(p->defines, name)) return true;
    struct decl *given = find(p->given, name);
    return given && !given->value;
}

static bool evaluate(struct pre *p, const struct cond *c) {
    switch (c->op) {
    case '!':
        return !evaluate(p, c->terms);
    case '&':
        for (const struct cond *t = c->terms; t; t = t->next)
            if (!evaluate(p, t)) return false;
        return true;
    case '|':
        for (const struct cond *t = c->terms; t; t = t->next)
            if (evaluate(p, t)) return true;
        return false;
    default:
        return is_flag(p, c->name);
    }
}

// ---- one source

// An #if still open while a source is scanned.
struct open_if {
    cog_wgsl_location if_at, else_at; // else_at's line is 0 until its #else
    struct open_if *up;
};

// Checks one source's directives before anything is emitted from it. Every conditional opens and closes in one
// source, as no #include stands inside one, so this is the whole structural check and choosing branches only
// evaluates.
static bool scan_source(struct pre *p, const char *name, char **lines, uint32_t count, struct scanned *scanned) {
    struct open_if *open = nullptr;
    for (uint32_t i = 0; i < count; i++) {
        cog_wgsl_location at = {name, i + 1};
        struct directive d = parse_directive(lines[i]);
        if (!d.sigil) continue;
        // The reservation is lexical, so an unknown keyword is an error in a dropped branch too.
        if (d.kind == KIND_NONE) {
            if (d.keyword.len == 0)
                return refuse(p, &at, nullptr,
                              "unknown directive: a keyword must follow the sigil immediately, with no space");
            return refuse(p, &at, nullptr, "unknown directive `#%.*s`", (int)d.keyword.len, d.keyword.ptr);
        }
        scanned[i] = (struct scanned){.kind = d.kind, .argument = dup(p, d.argument)};
        const char *error = nullptr;
        switch (d.kind) {
        case KIND_INCLUDE:
        case KIND_DEFINE:
        case KIND_CONST:
            // Conditionals gate WGSL text and nothing else, so a declaration is never conditionally present and
            // which sources are included depends on the root alone, not on the defines given.
            if (open)
                return refuse(p, &at, &open->if_at, "#%s may not stand inside the conditional opened at %s",
                              keywords[d.kind], where(p, open->if_at));
            break;
        case KIND_IF: {
            scanned[i].cond = parse_condition(p, scanned[i].argument, &error);
            if (!scanned[i].cond) return refuse(p, &at, nullptr, "%s", error);
            struct open_if *pushed = zeroed(p, sizeof *pushed);
            *pushed = (struct open_if){.if_at = at, .up = open};
            open = pushed;
            break;
        }
        case KIND_ELIF:
        case KIND_ELSE:
            if (!open) return refuse(p, &at, nullptr, "#%s with no open #if", keywords[d.kind]);
            if (open->else_at.line)
                return refuse(p, &at, &open->else_at, "#%s after the #else at %s", keywords[d.kind],
                              where(p, open->else_at));
            if (d.kind == KIND_ELSE) {
                open->else_at = at;
                break;
            }
            scanned[i].cond = parse_condition(p, scanned[i].argument, &error);
            if (!scanned[i].cond) return refuse(p, &at, nullptr, "%s", error);
            break;
        case KIND_ENDIF:
            if (!open) return refuse(p, &at, nullptr, "#endif with no open #if");
            open = open->up;
            break;
        default:
            break;
        }
    }
    // The opening line is named too: an unclosed #if reported only at the end of its source is the least useful
    // message there is.
    if (open)
        return refuse(p, &(cog_wgsl_location){name, count}, &open->if_at, "the #if at %s is never closed",
                      where(p, open->if_at));
    return true;
}

// The rule a diagnostic directive's body names: "(off, derivative_uniformity)" names derivative_uniformity.
static const char *diagnostic_rule(struct pre *p, struct span body) {
    const char *open = memchr(body.ptr, '(', body.len);
    const char *shut = nullptr;
    for (size_t i = body.len; i-- > 0;)
        if (body.ptr[i] == ')') {
            shut = body.ptr + i;
            break;
        }
    if (!open || !shut || shut < open) return dup(p, trim(body));
    struct span inner = {open + 1, (size_t)(shut - open - 1)};
    const char *comma = memchr(inner.ptr, ',', inner.len);
    if (!comma) return dup(p, trim(inner));
    struct span second = {comma + 1, (size_t)(inner.ptr + inner.len - comma - 1)};
    const char *next = memchr(second.ptr, ',', second.len);
    if (next) second.len = (size_t)(next - second.ptr);
    return dup(p, trim(second));
}

// Keeps one WGSL directive for the top of the module. enable's and requires' names are unioned across the sources;
// identical diagnostics are kept once, and two giving one rule different severities are an error WGSL makes and
// splicing manufactures: apart, the two sources do not conflict.
static bool collect_hoisted(struct pre *p, struct span keyword, struct span body, cog_wgsl_location at) {
    for (size_t m = 0; m < 2; m++) {
        if (!span_is(keyword, merged_words[m])) continue;
        if (!p->merged[m].at.line) p->merged[m].at = at;
        for (struct span rest = body; rest.ptr;) {
            const char *comma = memchr(rest.ptr, ',', rest.len);
            struct span item = trim((struct span){rest.ptr, comma ? (size_t)(comma - rest.ptr) : rest.len});
            rest = comma ? (struct span){comma + 1, (size_t)(rest.ptr + rest.len - comma - 1)} : (struct span){};
            if (item.len) add_sorted(p, &p->merged[m].names, dup(p, item), at);
        }
        return true;
    }
    // The text, its spaces normalised, for comparing and emitting.
    struct buf text = {};
    put(p, &text, span_of("diagnostic"));
    for (size_t i = 0, words = 0; i < body.len; words++) {
        while (i < body.len && is_space(body.ptr[i])) i++;
        size_t start = i;
        while (i < body.len && !is_space(body.ptr[i])) i++;
        if (words && i > start) put(p, &text, span_of(" "));
        put(p, &text, (struct span){body.ptr + start, i - start});
    }
    put(p, &text, span_of(";"));
    const char *rule = diagnostic_rule(p, body);
    struct decl *kept = add_sorted(p, &p->diagnostics, rule, at);
    if (!kept->value) kept->value = text.ptr;
    if (strcmp(kept->value, text.ptr) == 0) return true;
    return refuse(p, &at, &kept->at,
                  "two diagnostic directives give the rule \"%s\" different severities; the other is at %s", rule,
                  where(p, kept->at));
}

// Reads a hoisted directive's body from rest, on through later lines to its ';', false if it has none or a line
// has anything after the ';', leaving it to the device rather than swallowing the code after it.
static bool read_to_semicolon(struct pre *p, struct span rest, char **lines, uint32_t count, uint32_t start,
                              struct span *body, uint32_t *end) {
    struct buf text = {};
    for (uint32_t i = start; i < count; i++) {
        struct span line = i > start ? span_of(lines[i]) : rest;
        const char *semicolon = memchr(line.ptr, ';', line.len);
        if (!semicolon) {
            put(p, &text, line);
            put(p, &text, span_of(" "));
            continue;
        }
        size_t before = (size_t)(semicolon - line.ptr);
        if (trim((struct span){semicolon + 1, line.len - before - 1}).len) return false;
        put(p, &text, (struct span){line.ptr, before});
        *body = trim((struct span){text.ptr, text.len});
        *end = i;
        return true;
    }
    return false;
}

// Collects one source's enable, requires and diagnostic directives and blanks the lines they took up. They are
// recognised only in its prologue: the blank lines, comments and preprocessor directives at its top, up to its
// first line of WGSL, as WGSL places them. One after WGSL in its own source was already invalid, and is left to the
// device. A #const does not end the prologue: it is not WGSL yet when the prologue is read.
static bool hoist_prologue(struct pre *p, const char *name, char **lines, uint32_t count, struct scanned *scanned) {
    for (uint32_t i = 0; i < count;) {
        if (trim(span_of(lines[i])).len == 0 || scanned[i].kind != KIND_NONE) {
            i++;
            continue;
        }
        // An identifier only starting with a keyword, enableThing, is a word of its own, and an @diagnostic
        // attribute starts with '@'.
        struct span rest = trim_left(span_of(lines[i]));
        struct span word = {rest.ptr, 0};
        while (word.len < rest.len && is_name_byte(rest.ptr[word.len])) word.len++;
        rest.ptr += word.len, rest.len -= word.len;
        if (!span_is(word, "enable") && !span_is(word, "requires") && !span_is(word, "diagnostic")) return true;
        struct span body;
        uint32_t end;
        if (!read_to_semicolon(p, rest, lines, count, i, &body, &end)) return true;
        if (!collect_hoisted(p, word, body, (cog_wgsl_location){name, i + 1})) return false;
        for (; i <= end; i++) {
            blank(lines[i], strlen(lines[i]));
            scanned[i] = (struct scanned){};
        }
    }
    return true;
}

// Lists a flag once, value being a const's, NULL where an #if tests it.
static void list_flag(struct pre *p, const char *name, const char *value) {
    struct decl **at = &p->flags;
    while (*at && strcmp((*at)->name, name) != 0) at = &(*at)->next;
    if (!*at) {
        *at = zeroed(p, sizeof **at);
        (*at)->name = name;
    }
    if (value) (*at)->value = value;
}

static void list_tested(struct pre *p, const struct cond *c) {
    if (!c->op) list_flag(p, c->name, nullptr);
    for (const struct cond *t = c->terms; t; t = t->next) list_tested(p, t);
}

static void append(struct pre *p, char *text, cog_wgsl_location at, enum kind kind, struct cond *cond) {
    struct line *line = zeroed(p, sizeof *line);
    *line = (struct line){.text = text, .at = at, .kind = kind, .cond = cond};
    if (p->last)
        p->last->next = line;
    else
        p->first = line;
    p->last = line;
}

// Records a flag. A define never carries a value, so text after its name is an error rather than a value dropped.
// A duplicate #define is silent: defining a flag again changes nothing.
static bool declare_define(struct pre *p, const char *name, cog_wgsl_location at) {
    if (!*name) return refuse(p, &at, nullptr, "#define with no name");
    if (!is_name(span_of(name)))
        return refuse(p, &at, nullptr, "#define \"%s\" carries trailing text; a define never carries a value", name);
    struct decl *other = find(p->consts, name);
    if (other)
        return refuse(p, &at, &other->at, "\"%s\" is a const at %s and may not also be a define", name,
                      where(p, other->at));
    add_sorted(p, &p->defines, name, at);
    return true;
}

// Records a named value and emits the WGSL const it becomes, on the directive's own line. A #const is declared once
// across the sources, referenced or not: two sources wanting one const put it in a source both include.
static bool declare_const(struct pre *p, const char *line, const char *argument, cog_wgsl_location at) {
    const char *equals = strchr(argument, '=');
    struct span value = equals ? trim(span_of(equals + 1)) : (struct span){};
    if (!equals || value.len == 0) return refuse(p, &at, nullptr, "#const needs a value: write `#const NAME=VALUE`");
    const char *name = dup(p, trim((struct span){argument, (size_t)(equals - argument)}));
    if (!is_name(span_of(name))) return refuse(p, &at, nullptr, "#const has no usable name in \"%s\"", argument);
    struct decl *other = find(p->consts, name);
    if (other)
        return refuse(p, &at, &other->at, "#const \"%s\" is declared twice, first at %s", name, where(p, other->at));
    if ((other = find(p->defines, name)))
        return refuse(p, &at, &other->at, "\"%s\" is a define at %s and may not also be a const", name,
                      where(p, other->at));
    add_sorted(p, &p->consts, name, at);
    // The defines given configure a declaration and never introduce one, so the source's value is the default.
    struct decl *given = find(p->given, name);
    const char *text = given && given->value ? given->value : dup(p, value);
    list_flag(p, name, text);
    struct span indent = {line, strlen(line) - trim_left(span_of(line)).len};
    append(p, format(p, "%.*sconst %s = %s;", (int)indent.len, indent.ptr, name, text), at, KIND_NONE, nullptr);
    return true;
}

// The path an #include names, or NULL after refusing. "./" and "../" resolve against the including source's
// directory, element by element; anything else is a path as it is. The root of the paths is the only boundary, and
// climbing above it is an error rather than a silent clamp.
// The root's own resolve against the part of its name before '#', since a sub-id's label names no directory.
static const char *resolve_include(struct pre *p, const char *includer, bool root, const char *argument,
                                   cog_wgsl_location at) {
    if (!*argument) {
        refuse(p, &at, nullptr, "#include with an empty path");
        return nullptr;
    }
    if (strncmp(argument, "./", 2) != 0 && strncmp(argument, "../", 3) != 0) return argument;
    size_t base = root ? strcspn(includer, "#") : strlen(includer);
    const char *slash = nullptr;
    for (size_t i = 0; i < base; i++)
        if (includer[i] == '/') slash = includer + i;
    const char *joined = slash ? format(p, "%.*s/%s", (int)(slash - includer), includer, argument) : argument;
    struct buf clean = {};
    if (joined[0] == '/') put(p, &clean, span_of("/"));
    size_t rooted = clean.len;
    for (const char *s = joined; *s;) {
        size_t len = strcspn(s, "/");
        struct span element = {s, len};
        s += len + (s[len] == '/');
        if (len == 0 || span_is(element, ".")) continue;
        if (!span_is(element, "..")) {
            if (clean.len > rooted) put(p, &clean, span_of("/"));
            put(p, &clean, element);
            continue;
        }
        if (clean.len == rooted) {
            refuse(p, &at, nullptr, "#include \"%s\" climbs above the root", argument);
            return nullptr;
        }
        char *cut = strrchr(clean.ptr + rooted, '/');
        clean.len = cut ? (size_t)(cut - clean.ptr) : rooted;
        clean.ptr[clean.len] = '\0';
    }
    return clean.ptr ? clean.ptr : ".";
}

static bool emit_source(struct pre *p, struct frame *frame, cog_bytes text);

// Resolves one #include and splices the source it names.
static bool include(struct pre *p, struct frame *frame, const char *argument, cog_wgsl_location at) {
    const char *name = resolve_include(p, frame->name, !frame->up, argument, at);
    if (!name) return false;
    // A cycle is an error: it is always a mistake, and going on would leave out whichever half the cycle cut.
    for (const struct frame *f = frame; f; f = f->up)
        if (strcmp(f->name, name) == 0) return refuse(p, &at, nullptr, "#include cycle through \"%s\"", name);
    // A source already spliced is not spliced again: WGSL rejects duplicate declarations, so splicing it twice would
    // make every diamond a compile error, and once is what makes a shared source's #const one declaration.
    if (find_frame(p, name)) return true;
    cog_bytes text = {};
    cog_file_state state = p->lookup ? p->lookup(p->payload, name, &text) : COG_FILE_NOT_FOUND;
    if (state == COG_FILE_NOT_FOUND) return refuse(p, &at, nullptr, "#include \"%s\" not found", name);
    if (state != COG_FILE_READY) return refuse(p, &at, nullptr, "#include \"%s\" could not be read", name);
    struct frame *child = zeroed(p, sizeof *child);
    *child = (struct frame){.name = keep(p, name), .from = at, .up = frame};
    return emit_source(p, child, text);
}

// Splices one source into the output: checks its conditional structure, hoists WGSL's directives from its
// prologue, collects its declarations and splices its includes where they stand.
static bool emit_source(struct pre *p, struct frame *frame, cog_bytes text) {
    frame->next = p->frames;
    p->frames = frame;
    uint32_t count;
    char **lines = split_lines(p, text, &count);
    blank_comments(lines, count);
    struct scanned *scanned = zeroed(p, sizeof *scanned * count);
    if (!scan_source(p, frame->name, lines, count, scanned)) return false;
    if (!hoist_prologue(p, frame->name, lines, count, scanned)) return false;

    for (uint32_t i = 0; i < count; i++) {
        cog_wgsl_location at = {frame->name, i + 1};
        enum kind kind = scanned[i].kind;
        if (kind == KIND_CONST) {
            if (!declare_const(p, lines[i], scanned[i].argument, at)) return false;
            continue;
        }
        if (kind != KIND_NONE) blank(lines[i], strlen(lines[i]));
        append(p, lines[i], at, kind, scanned[i].cond);
        if (scanned[i].cond) list_tested(p, scanned[i].cond);
        if (kind == KIND_INCLUDE && !include(p, frame, scanned[i].argument, at)) return false;
        if (kind == KIND_DEFINE && !declare_define(p, scanned[i].argument, at)) return false;
    }
    return true;
}

// ---- the whole shader

// Keeps the defines given, the last of each name, sorted by name, and names the shader by its root and them. A
// define with no legal spelling fails the run with no line.
static bool keep_defines(struct pre *p, const char *root, const char *const *defines, uint32_t define_count) {
    for (uint32_t i = 0; i < define_count; i++) {
        const char *define = defines[i] ? defines[i] : "";
        const char *equals = strchr(define, '=');
        const char *name = dup(p, (struct span){define, equals ? (size_t)(equals - define) : strlen(define)});
        add_sorted(p, &p->given, name, (cog_wgsl_location){})->value = equals ? equals + 1 : nullptr;
    }
    struct buf label = {};
    put(p, &label, span_of(root));
    const char *malformed = nullptr;
    for (struct decl *d = p->given; d; d = d->next) {
        // A newline is spaced, so the label stays one line.
        char *spelling = d->value ? format(p, "%s=%s", d->name, d->value) : dup(p, span_of(d->name));
        bool newline = false;
        for (char *c = spelling; *c; c++)
            if (*c == '\n') *c = ' ', newline = true;
        put(p, &label, span_of(d == p->given ? " [" : " "));
        put(p, &label, span_of(spelling));
        if (malformed) continue;
        if (!*d->name)
            malformed = "a define has an empty name";
        else if (newline)
            malformed = format(p, "define \"%s\" contains a newline", spelling);
        else if (d->value && !*d->value)
            malformed = format(p, "define \"%s\" has an empty value", spelling);
    }
    if (p->given) put(p, &label, span_of("]"));
    p->out->shader = keep(p, label.ptr);
    return malformed ? refuse(p, nullptr, nullptr, "%s", malformed) : true;
}

// Refuses a define given as the other kind than the sources declare it: a name both a flag and a const makes "what
// is N" unanswerable at a glance. A value for a name no source declares is ignored, which keeps one set of defines
// usable across a family of shaders.
static bool check_given_kinds(struct pre *p) {
    for (struct decl *d = p->given; d; d = d->next) {
        struct decl *declared = find(d->value ? p->defines : p->consts, d->name);
        if (declared)
            return refuse(p, &declared->at, nullptr,
                          d->value ? "\"%s\" is given a value but declared as a define"
                                   : "\"%s\" is given as a flag but declared as a const",
                          d->name);
    }
    return true;
}

// Evaluates the conditionals over the whole output, blanking the lines of the branches that lose. A dropped line is
// blanked rather than removed, so a WGSL error in the lines kept still lands on a real line.
static void select_branches(struct pre *p) {
    struct open_branch {
        bool taken; // a branch of this conditional has already won
        bool live;  // the text around this conditional is kept
        struct open_branch *up;
    } *open = nullptr;
    bool live = true;
    for (struct line *l = p->first; l; l = l->next) {
        switch (l->kind) {
        case KIND_IF: {
            bool won = live && evaluate(p, l->cond);
            struct open_branch *pushed = zeroed(p, sizeof *pushed);
            *pushed = (struct open_branch){.taken = won, .live = live, .up = open};
            open = pushed;
            live = won;
            break;
        }
        case KIND_ELIF: {
            bool won = open->live && !open->taken && evaluate(p, l->cond);
            open->taken = open->taken || won;
            live = won;
            break;
        }
        case KIND_ELSE:
            live = open->live && !open->taken;
            open->taken = true;
            break;
        case KIND_ENDIF:
            live = open->live;
            open = open->up;
            break;
        default:
            if (!live) blank(l->text, strlen(l->text));
        }
    }
}

// Puts the hoisted directives at the very top of the module, above every source: enable and requires as one line
// each, then each diagnostic by its rule. A shader with none gains no lines.
static void prepend_hoisted(struct pre *p) {
    struct line *body = p->first, *body_last = p->last;
    p->first = p->last = nullptr;
    for (size_t m = 0; m < 2; m++) {
        if (!p->merged[m].names) continue;
        struct buf text = {};
        put(p, &text, span_of(merged_words[m]));
        for (struct decl *d = p->merged[m].names; d; d = d->next) {
            put(p, &text, span_of(d == p->merged[m].names ? " " : ", "));
            put(p, &text, span_of(d->name));
        }
        put(p, &text, span_of(";"));
        append(p, text.ptr, p->merged[m].at, KIND_NONE, nullptr);
    }
    for (struct decl *d = p->diagnostics; d; d = d->next) append(p, (char *)d->value, d->at, KIND_NONE, nullptr);
    if (p->last)
        p->last->next = body;
    else
        p->first = body;
    if (body) p->last = body_last;
}

// Runs every step, then writes the module and its line map into the result.
static void preprocess(struct pre *p, const char *root, cog_bytes root_text, const char *const *defines,
                       uint32_t define_count) {
    struct frame *frame = zeroed(p, sizeof *frame);
    frame->name = keep(p, root ? root : "");
    if (!keep_defines(p, frame->name, defines, define_count)) return;
    if (!emit_source(p, frame, root_text)) return;
    if (!check_given_kinds(p)) return;
    select_branches(p);
    prepend_hoisted(p);

    cog_wgsl *out = p->out;
    for (struct line *l = p->first; l; l = l->next) out->line_count++, out->size += strlen(l->text) + 1;
    char *text = core_api->arena_alloc(out->arena, out->size + 1, 1);
    cog_wgsl_location *map = zeroed_in(out->arena, sizeof *map * (out->line_count ? out->line_count : 1));
    out->text = text;
    out->lines = map;
    for (struct line *l = p->first; l; l = l->next) {
        size_t len = strlen(l->text);
        memcpy(text, l->text, len);
        text[len] = '\n';
        text += len + 1;
        *map++ = l->at;
    }
    *text = '\0';

    for (const struct decl *f = p->flags; f; f = f->next) out->flag_count++;
    if (!out->flag_count) return;
    cog_wgsl_flag *flags = zeroed_in(out->arena, sizeof *flags * out->flag_count);
    out->flags = flags;
    for (const struct decl *f = p->flags; f; f = f->next)
        *flags++ = (cog_wgsl_flag){keep(p, f->name), f->value != nullptr};
}

cog_wgsl *cog_wgsl_preprocess(const char *root, cog_bytes root_text, const char *const *defines,
                              uint32_t define_count, cog_wgsl_lookup_fn lookup, void *payload) {
    cog_arena *arena = core_api->arena_create(block_size);
    cog_wgsl *out = zeroed_in(arena, sizeof *out);
    out->arena = arena;
    struct pre p = {.out = out, .scratch = core_api->arena_create(block_size), .lookup = lookup, .payload = payload};
    preprocess(&p, root, root_text, defines, define_count);
    core_api->arena_destroy(p.scratch);
    return out;
}

void cog_wgsl_scan_includes(const char *name, bool root, cog_bytes text, cog_wgsl_found_fn found, void *payload) {
    // A run of its own, whose refusals go nowhere.
    cog_arena *scratch = core_api->arena_create(block_size);
    struct pre p = {.out = zeroed_in(scratch, sizeof *p.out), .scratch = scratch};
    p.out->arena = scratch;
    uint32_t count;
    char **lines = split_lines(&p, text, &count);
    blank_comments(lines, count);
    for (uint32_t i = 0; i < count; i++) {
        struct directive d = parse_directive(lines[i]);
        if (d.kind != KIND_INCLUDE) continue;
        const char *path = resolve_include(&p, name, root, dup(&p, d.argument), (cog_wgsl_location){name, i + 1});
        if (path) found(payload, path);
    }
    core_api->arena_destroy(scratch);
}

void cog_wgsl_destroy(cog_wgsl *wgsl) {
    if (wgsl) core_api->arena_destroy(wgsl->arena);
}
