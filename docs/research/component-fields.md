# A component's fields: the ways to describe them, and what each costs

For [ecs: how a component's fields can be described, from C, Zig and Go, and what each way costs](https://github.com/dvoyni/cog/issues/2143), 2026-12-26, at cog 2e2b33c6 with Zig 0.17.1. The choice is made in [the ticket after it](https://github.com/dvoyni/cog/issues/1995).

Every number is measured here and every piece of code compiled, unless marked **read**, with its source. Kilobytes are of 1000 bytes; "gzipped" is `gzip -9`. The code was throwaway and is not in the repository.

## In short

- **There are five ways, and four of them end in the same thing: a table of rows,** each a field's name, offset, kind and count. By hand, by a macro over a list, from the declaration's text and by a generator differ only in who fills the table. The fifth, a function of the game's that names each field to a visitor, has no table.
- **All five work in C11 and C++11, MSVC too.** The differences are what the game writes twice, and what is lost: only a generator gets an enum's names from an ordinary declaration, and none gets the names of bits, `#define`s in cog, without a hint.
- **Zig, Go and Rust can make the table themselves:** Zig as it compiles, from the struct alone, with enums' and bits' names; Go by reflection as it starts; Rust by a macro. A table serves them all with no call back into the game. A visiting function in Go costs 0.2 µs for a component of 8 fields in crossings alone.
- **cog's own 26 public components described add 1.4 KB gzipped to `game.wasm`,** 5.0 KB unpacked, as tables; 1.8 KB as functions; 2.4 KB as text with its parser. Pointing entity ids, writing JSON and reading it add 2.9 KB more, of which most is JSON.
- **A game that uses none of it can carry none, if the description is not given where scene and ui register their components.** In a file of its own, which one register function brings in, the unused program is the same byte for byte, on the web, Linux and Windows. Given at registration, every game carries it: 1.9 KB gzipped on the web.
- **Copying a prefab needs far less than the rest:** 9 of cog's 126 fields hold entity ids, in 2 of its 26 components, `cog_node` and `cog_ui_neighbours`.
- **Resources need one kind, not one for each type:** `core_api->resource_id_of` and `core_api->resource_id` turn any managed handle into its id and back, so ecs need name no module's types.

## The ways side by side

The web's sizes are for all of cog's 26 components, over the minimal example's 839.4 KB, 305.5 gzipped: the description alone, then with entity ids pointed elsewhere, JSON written and JSON read.

| Way | What a game writes beside its struct | Enum's names | Bits' names | A wrong description | Web, KB | gzipped | with all three, gzipped |
|---|---|---|---|---|---|---|---|
| **1. A table by hand** | a row a field | written | written | compiles | 5.0 | 1.4 | 4.2 |
| **1b. The same, a macro a field** | a short row a field | written | written | mostly refused | the same | the same | the same |
| **2. A macro over a list** | nothing twice, but the struct is declared inside a macro | written | written | in the names alone | the same | the same | the same |
| **3. The declaration as text** | nothing twice; the struct inside a macro's brackets | found, if the field's type is the enum | no | refused as the game starts, where the size differs | 6.1 | 2.4 | 4.6 |
| **4. A generator over the header** | nothing, and a step in its build | found, if the field's type is the enum | with a hint | cannot be | the same as 1 | the same | the same |
| **5. A function** | a call a field | written | written | mostly refused | 5.9 | 1.8 | 4.9 |

- **Ways 1, 1b, 2 and 4 give the program the same bytes,** so only 1's are measured.
- **One component of a game's,** the 8 fields below, costs 0.1 KB gzipped as a table, 0.3 as a function, and 1.4 as text, nearly all of it the parser. The table made by Zig is 0.3.
- **Names are 0.3 KB of cog's 1.4:** those of `cog_ui_element`'s 32 flags and its enums. The 6 components scene and ui derive, which no file holds, are under 0.1 KB.
- **A row** is 20 bytes on the web, 32 natively, unpacked.

### In every game, or only in those that ask

cog itself was built three times: as it is, with each table given as scene and ui register the component, and with the tables in files of their own, brought in by `cog_scene_fields_register` and `cog_ui_fields_register`, as each module's MCP tools are today.

| Program | As it is | Given at registration | A file of its own, not called | The same, called |
|---|---|---|---|---|
| minimal, web | 839 260, gzipped 305 198 | +5517, +1862 | **the same bytes** | +5211, +1959 |
| wickwalk, web | 895 143, gzipped 326 320 | +5517, +1758 | **the same bytes** | not measured |
| minimal, Linux x86_64 | 9 704 456 | +7424 | **the same bytes** | +7424 |
| minimal, Windows x86_64 | 12 905 472 | +8704 | **the same bytes** | +9216 |
| `libcog.so`, Linux x86_64 | 10 198 072 | +11 328 | +12 320, exported and so always there | |

- Of the web's 1862 bytes, 29 are ecs's: a pointer kept for each component, and the two functions that set and give it.
- **A register function called before the first `scene_api->create`** has no component ids to give, since scene and ui register then (architecture.md, ECS, Components). The build measured keeps its tables by the component's name.
- The game's own tables follow the same rule: `static const` data that nothing calls for is dropped.

## One component in each way

No component of the examples holds an entity or a resource: the release game's hold vectors, a colour, an enum and a bool. So this is the turret of [the map](https://github.com/dvoyni/cog/issues/2116), with a field of most kinds:

```c
typedef enum turret_aim { TURRET_NEAREST, TURRET_WEAKEST } turret_aim;
#define TURRET_HITS_GROUND (1u << 0)
#define TURRET_HITS_AIR    (1u << 1)

typedef struct turret {
    turret_aim aim;
    uint32_t   hits;         // TURRET_HITS_*
    float      range;        // world units
    cog_vec2   muzzles[2];
    cog_color  tint;
    cog_entity target;       // {0} for none
    cog_sound  shot;
    bool       loaded;
} turret;
```

The names below are the prototype's, not a proposal.

### 1. A table by hand

```c
static const field turret_fields[] = {
    {"aim",     "nearest\0weakest\0", NULL, offsetof(turret, aim),     1, FIELD_ENUM,     sizeof(turret_aim)},
    {"hits",    "ground\0air\0",      NULL, offsetof(turret, hits),    1, FIELD_BITS,     4},
    {"range",   NULL,                 NULL, offsetof(turret, range),   1, FIELD_FLOAT,    4},
    {"muzzles", NULL,                 NULL, offsetof(turret, muzzles), 4, FIELD_FLOAT,    4},
    {"tint",    NULL,                 NULL, offsetof(turret, tint),    1, FIELD_COLOR,    4},
    {"target",  NULL,                 NULL, offsetof(turret, target),  1, FIELD_ENTITY,   8},
    {"shot",    NULL,                 NULL, offsetof(turret, shot),    1, FIELD_RESOURCE, 8},
    {"loaded",  NULL,                 NULL, offsetof(turret, loaded),  1, FIELD_BOOL,     1},
    FIELD_END
};
```

It is plain data, which any language can fill. Nothing checks a kind or a count, and a field left out is only missing: no way that repeats the fields can tell that one was forgotten.

### 1b. A macro a field

```c
static const field turret_fields[] = {
    ENUM_NAMES(turret, aim, "nearest\0weakest\0"),
    BITS_NAMES(turret, hits, "ground\0air\0"),
    INFERRED(turret, range),
    INFERRED(turret, muzzles),
    INFERRED(turret, tint),
    INFERRED(turret, target),
    INFERRED(turret, shot),
    INFERRED(turret, loaded),
    FIELD_END
};
```

- **The macro fills the name, the offset and the count.** The kind can be found from the field's type too, by `_Generic` in C and a template in C++.
- **`_Generic` takes a closed list of types,** so a header that finds `cog_sound` by itself has to know every module's handles, and a game's own type is not in it. A macro for each kind, `RESOURCE(turret, shot)`, needs no list, and can still have the compiler refuse a wrong type: `shot` given as an entity does not compile in any of the compilers below, in C or C++.
- **An enum always needs a macro of its own.** To `_Generic` it is an `unsigned` for gcc and clang, and neither an `int` nor an `unsigned` for MSVC, which refuses it (C7702).

### 2. A macro over a list

```c
#define TURRET(X) \
    X(uint32_t,   aim,     NONE, "nearest\0weakest\0")   /* a turret_aim */ \
    X(uint32_t,   hits,    NONE, "ground\0air\0") \
    X(float,      range,   NONE, NULL)                   /* world units */ \
    X(cog_vec2,   muzzles, [2],  NULL) \
    X(cog_color,  tint,    NONE, NULL) \
    X(cog_entity, target,  NONE, NULL)                   /* {0} for none */ \
    X(cog_sound,  shot,    NONE, NULL) \
    X(bool,       loaded,  NONE, NULL)

typedef struct turret { TURRET(LIST_MEMBER) } turret;
#define OWNER turret
static const field turret_fields[] = { TURRET(LIST_FIELD) FIELD_END };
```

Or one macro, its arguments a pair each:

```c
COMPONENT(turret,
    (float,      range),   // world units
    (cog_entity, target),  // {0} for none
    (cog_sound,  shot),
    (bool,       loaded));
```

- **Nothing can be out of step,** since the struct and the table are one list.
- **It costs the declaration:** an array's `[2]` is an argument apart, a comment in the first form must be `/* */`, and the kinds are found from the types, so 1b's closed list is back unless each row says its kind.
- **The second form** needs a macro for each count of fields up to the most allowed, and one more level of expansion for MSVC's old preprocessor. With it, it compiles there with and without `/Zc:preprocessor`.

### 3. The declaration as text

```c
DECLARE_ENUM(turret_aim, { TURRET_NEAREST, TURRET_WEAKEST });
DECLARE_STRUCT(turret, {
    turret_aim aim;
    uint32_t   hits;         // TURRET_HITS_*
    ...
});

parse_enum("turret_aim", turret_aim_text);
parse_struct("turret", turret_text, sizeof(turret));
```

The macro declares the struct and keeps `#__VA_ARGS__`, comments gone. A parser reads it as the game starts and works out each offset by C's rules of alignment. This is [flecs' `ECS_STRUCT`](https://github.com/SanderMertens/flecs/blob/v4.2.0/include/flecs/addons/meta_c.h).

- **Every type must be known by its name as text,** the game's own registered first, in order. The sketch lists 30 names, cog's handles among them, which is ecs naming other modules' types again.
- **What the parser does not understand fails as the game starts,** not as it compiles. The sketch then compares the size it worked out with the compiler's.
- **No names of bits,** nor of an enum whose field is a `uint8_t`, as 8 of cog's 10 are.
- **flecs' own parser** reads [one field a declaration, an array of a plain number and one dimension, and a bitmask's constants as plain numbers](https://github.com/SanderMertens/flecs/blob/v4.2.0/src/addons/meta/c_utils.c), so `first_child, last_child;` and `1u << 3` are refused (**read**). Measured on the web, its core alone 79.8 KB gzipped, reflection adds 34.2 KB and its JSON 37.2 more: it is a type system, not a table.
- **All 28 of cog's declarations,** taken from `scene.h` and `ui.h`, parse in 22 µs together, once, with every offset right.

### 4. A generator over the header

The game's struct stays as it is above, in a header. A step of its build writes a C file:

```c
// Written by a generator from turret.h: not edited.
#include "turret.h"
const field turret_fields[] = {
    FIELD_NAMED(turret, aim, FIELD_ENUM, "nearest\0weakest\0"),
    FIELD_NAMED(turret, hits, FIELD_BITS, "ground\0air\0"),
    FIELD(turret, range, FIELD_FLOAT, 4),
    ...
```

- **It writes `offsetof`, not numbers,** so the compiler still works out the layout and one file serves every target.
- **38 lines of Python were enough** for this header and for 13 of the structs in `scene.h` and `ui.h`. It takes a comment such as `// TURRET_HITS_*` as the hint for bits. On cog's own headers that hint misleads: `COG_UI_*` begins the flags, the states and a field's flags alike, so they would need a stricter mark. Function pointers needed a case of their own.
- **A real C parser** instead: clang gives the declarations as JSON, 14.8 MB of it for a header that includes `cog.h`, with the types resolved. The game's author then needs clang, or Zig.
- **It asks for a step in the game's own build,** whatever that is. cog ships a tool for each desktop already, `cogtool`, and a Zig game's build runs it.

### 5. A function

```c
static void turret_visit(visitor *v, void *component) {
    turret *t = (turret *)component;
    v->names(v, "aim", &t->aim, sizeof t->aim, "nearest\0weakest\0", false);
    v->names(v, "hits", &t->hits, sizeof t->hits, "ground\0air\0", true);
    v->floats(v, "range", &t->range, 1);
    v->floats(v, "muzzles", &t->muzzles[0].x, 4);
    v->color(v, "tint", &t->tint);
    v->entity(v, "target", &t->target);
    v->resource(v, "shot", &t->shot.id);
    v->boolean(v, "loaded", &t->loaded);
}
```

- **One function serves all:** it names its fields, and the visitor behind it writes, reads or replaces ids. So writing and reading cannot disagree, as two functions could.
- **It alone can do more than copy fields:** follow a pointer to a string, turn a handle that has no id into what made it, read an old form of the component. The others need a function beside the table for those fields.
- **The compiler checks each pointer's type,** but for the `void *` that an enum, bits and an integer of any width go through.
- **cog cannot ask what fields there are without a value to visit,** though a zeroed one does unless the function branches on it.
- **Reading is the awkward side:** the function asks in its order and the file has its own, so an object's keys are found first. The sketch keeps 64.

### Which compilers take them

| | gcc, zig cc, C11 | g++, zig c++, C++11 and C++20 | MSVC 19.29 and 19.51, C, `/std:c11` | MSVC, C, its default | MSVC, C++, its default and C++20 |
|---|---|---|---|---|---|
| 1 by hand | yes | yes | yes | yes | yes |
| 1b, the kind found | yes | yes | yes | no `_Generic` | yes |
| 2, both forms | yes | yes | yes | no `_Generic` | yes |
| 3 text | yes | yes | yes | yes | yes |
| 5 function | yes | yes | yes | yes | yes |

- With no warnings, at `-Wall -Wextra` and `/W4`. The tables were also run and compared, natively, in C and C++, but not those from MSVC.
- **MSVC's default C mode is no loss:** `cog.h` does not compile in it already, since its `_Static_assert` needs `/std:c11`.
- **Reflection in the compiler itself** is no way yet: C has none; C++26's is in [GCC 16 behind `-freflection`](https://gcc.gnu.org/gcc-16/changes.html), and clang's [`__builtin_dump_struct`](https://clang.llvm.org/docs/LanguageExtensions.html), which prints a struct's fields by name, is clang's alone (**read**).

## From other languages

**Zig.** The compiler lists the fields, so a game writes its component and nothing else:

```zig
const Turret = extern struct {
    aim: enum(u32) { nearest, weakest } = .nearest,
    hits: packed struct(u32) { ground: bool = true, air: bool = false, rest: u30 = 0 } = .{},
    range: f32 = 4, // world units
    muzzles: [2]c.cog_vec2,
    tint: c.cog_color,
    target: c.cog_entity = .{}, // {0} for none
    shot: c.cog_sound,
    loaded: bool = false,
};

const fields = cog.makeFields(Turret);
```

- `makeFields`, 86 lines in the binding, gives C's table at compile time, with the names of the enum and of the bits, and a compile error for a type it cannot describe or a struct whose layout is not C's. A field's default is there to be read too.
- **A resource** is told by its shape, a struct of one `id: u64`, so the binding needs no list; a `cog_voice` looks the same.
- **A component declared in C loses its enums:** the translation makes `cog_light_type` a plain `c_uint`. Over cog's own headers all offsets are right, and 15 of the 126 fields lack what C's table has, the names of 10 enums and 5 sets of bits. So cog's components are described once, in C, whatever the game's language.
- **Each other way in C is also open to Zig:** the tables, 1b's among them, and the structs of 2 and 3 translate. Way 5 is a callback, as the binding's others are.

**Go.** Reflection gives names, offsets and types as the game starts:

```go
type Turret struct {
	Aim     Aim
	Hits    Hits
	Range   float32 // world units
	Muzzles [2]C.cog_vec2
	Tint    C.cog_color
	Target  C.cog_entity
	Shot    C.cog_sound
	Loaded  bool
}

fields := makeFields(reflect.TypeFor[Turret]())
```

- It took 15 µs, once, and gave the same table. Reflection cannot list a type's constants, so an enum gives its names by a method. The table and its texts are allocated in C, since cog keeps them.
- **Way 5 costs crossings:** C calling Go for a component and Go calling C for its 8 fields takes 0.21 µs, before any work: 2 ms for 10 000 components.
- cog's Go engine did it so, over [`reflect` and Go's JSON](https://github.com/dvoyni/cog/blob/6986f91c/plugins/ecs/serialization.go) (**read**): a save forgave drift, skipping fields the component lacks and leaving at zero those the save lacks, a field was renamed by editing the file, entities were numbered anew, and a component marked `Transient` was left out. A component could hold [no pointers at all](https://github.com/dvoyni/cog/blob/6986f91c/plugins/ecs/docs/adr/0003-components-are-pointer-free-and-variable-data-lives-in-refs.md).

**Rust.** No reflection, but [`offset_of!`, since 1.77](https://doc.rust-lang.org/std/mem/macro.offset_of.html). A `macro_rules!` of some 15 lines declares the struct and its table from one declaration written as ordinary Rust; the kinds come from a trait, which a game can implement for its own types. Compiled and run, the same table.

**C#.** Not compiled, there being no .NET here (**read**): [`Marshal.OffsetOf<T>`](https://learn.microsoft.com/en-us/dotnet/api/system.runtime.interopservices.marshal.offsetof) gives a field's offset in its unmanaged form, and [`bool` is not of one form in both](https://learn.microsoft.com/en-us/dotnet/framework/interop/blittable-and-non-blittable-types), 1, 2 or 4 bytes once converted, so a component holds a `byte`. [Native AOT trims](https://learn.microsoft.com/en-us/dotnet/core/deploying/native-aot/) what it does not see used.

## The kinds of field cog's components hold

Read from `scene.h` and `ui.h`: scene's 17 public components, ui's 9, and the two structs inside them, 126 fields without `cog_text_data`'s reserved ones. Zig's compiler and the text parser listed them again, with the same offsets.

| Kind | Fields | Where | By the ways |
|---|---|---|---|
| Numbers | 32 `float`, 2 `int32_t`, 9 of a `uint16_t` or `uint32_t` | nearly all | all, by type |
| Vectors and the like | 24: `cog_vec2` 7, `cog_rect` 5, `cog_insets` 4, `cog_vec3` 3, `cog_quat`, `cog_mat4`, `cog_box`, `float[4]` 2 | transform, clip, element, box, scroll and the derived | all, each as a count of floats |
| Colours | 8 `cog_color` | camera, sprite, text, element 2, look | all, by type |
| Booleans | 5 | camera 2, visibility, light, world transform | all, by type; `cog_animation_track`'s `loop` is a `uint32_t` |
| Enums | 10: 2 of an enum's type, 8 `uint8_t` | camera's projection, light's type; element's layout, four alignments, fit and cursor, field's kind | 1, 2 and 5: names written. 3 and 4: the first 2 found, 8 as numbers. Zig: none from C, all from Zig |
| Bits with names | 5 `uint32_t` | element's flags and states, the states of state and look, field's flags | names written, or a generator's hint; Zig from a `packed struct` |
| Bits with none | 4 | `layers` of camera, light and visibility, the game's own to name; sprite data's flags | as numbers |
| Entity ids | 9 | `cog_node` 5, `cog_ui_neighbours` 4 | all, by type |
| Resources | 11 | mesh, material, camera's target, sprite, text, animation track, element 4, look | all: by type where the list of types is known, else said |
| Not a resource, though its handle looks it | 1 | `cog_sound_emitter`'s voice | said to be left out |
| Nested structs | 3 | animation state 2, `cog_ui_looks`' array of 4 | a table inside a table |
| Pointers | 3 | `cog_ui_name`'s text; `cog_ui_field`'s function and payload | 1 to 4: left out, or a string's kind of its own. 5: whatever the function does |
| A component's id | 0 | ui's private `cog_ui_shown` alone | a kind of its own, written as its name: the number is the order of registration |

- **Texts have no id.** `gfx_api` has no `text_get`, and an element's text is one the game makes, so 2 of the 11 resources, `cog_text`'s and the element's, are not named by any id today.
- **`core_api->resource_id` loads nothing:** a reader of a file also has to load the ids it met.
- **Zero is not every component's default.** A zeroed `cog_transform` has no scale and a zeroed `cog_visibility` is hidden. So a file whose missing fields stand at their defaults needs a default value beside the table, a pointer for each component. No sketch here has one.
- **An animation track's `start`** is in the scene's time, so it means nothing in another scene.
- **Two sizes differ between the web and a 64-bit system,** `cog_ui_name`'s, 4 and 8 bytes, and `cog_ui_field`'s, 20 and 32: a table is the compiler's for each target, and a component's bytes as they are cannot go from one to the other.
- **Three components are private,** `cog_ui_shown`, `cog_scene_entity` and `cog_scene_atlas`, and six public ones are derived: world transform, bounds, sprite data, text data, `cog_ui_box`, `cog_ui_state`. A tool that lists an entity's components meets them all.

## A component that changed since its file was written

| | Tables, ways 1 to 4 | A function |
|---|---|---|
| A field added | keeps the value it had before reading, the default | the same |
| A field removed | skipped, and logged | the same: a key no call asked for |
| A field renamed | lost and logged, unless the row says its old name too | asked for under both names, in the function |
| A number's width, an enum's order or a list's length changed | read by the new kind; an enum by its name; what is past the list's end skipped | the same |
| A field split, merged or in other units | not by a table: a function for that component, or the file edited | in the function, with a version in the file |
| The struct changed and its description not | 1: wrong or missing silently, 1b: a changed type mostly refused. 2 to 4: cannot be | a changed type mostly refused, a new field missing silently |

The first two were run over JSON, with a table and with a function; the others follow from how each works. In a file of plain bytes a table has to be written beside the values, its names and kinds once for each component, for any of it to hold; a function has only its version.

## What each costs as a game runs

Nothing in a frame: a description is read as a copy is made or a file read or written. For one component, Linux, the least of 40 runs over 10 000 components, 200 for JSON:

| | Entity ids: the table walked | the function | offsets kept at registration | JSON written, either | JSON read: table | function |
|---|---|---|---|---|---|---|
| `cog_transform`, 3 fields, no id | 7 ns | 5 | 0 | 0.9 µs | 0.09 µs | 0.25 |
| `cog_node`, 5 ids | 10 ns | 11 | 3 | 0.3 µs | 0.12 µs | 0.23 |
| `cog_ui_element`, 40 fields, no id | 42 to 47 ns | 35 to 39 | 0 | 4.4 µs | 2.3 µs | 1.7 |

A prefab of 10 000 nodes with transforms has its ids pointed at the copy's in 0.17 ms by walking tables, and in 0.03 with only the offsets of the ids kept. The JSON is a sketch's, its writing mostly `vsnprintf`: which reader and writer there will be is [another ticket's](https://github.com/dvoyni/cog/issues/2131).

## How it was measured

- **Machine:** Linux x86_64, everything on cores 8 to 11, with another job on the machine.
- **Sizes on the web:** `wasm32-wasi`, `-Os`, a reactor, stripped, over the minimal example linked with cog's ReleaseSmall `libcog.a`. gzip moves by up to 0.2 KB with where the data lies, so each number in the first table is the mean of eight builds with it moved. The other tables' are single builds. Natively, ReleaseFast.
- **Checked against each other:** every one of the 28 structs was filled, written, read back and had its ids replaced, by table and by function, with equal text and equal bytes, natively.
- **The build with the tables inside cog** was a copy of this commit with `scene.c`, `ui.c`, `ecs.h` and `build.zig` changed.
- **MSVC** was run through [Compiler Explorer](https://godbolt.org), 19.29 of Visual Studio 2019 and 19.51 of 2026, each way in one file, with cog's types copied small and every name of cog's changed. `cog.h` itself was not compiled there.
- **flecs** is 4.2.0, its single file, in a build with its core alone, then `FLECS_META`, then `FLECS_JSON`, one struct described, written and read.
- **Not measured:** macOS, iOS and Android; the rename of a field, a default value and a file of bytes, which no sketch has.

## A recommendation

Not a decision: the table as what cog takes, filled in C by a macro for each kind that the compiler checks, by the compiler in Zig and by reflection in Go; a function beside it only for a component a table cannot say. cog's own tables in files that their register functions alone bring in. And the offsets of a component's entity ids apart from the rest, if copying a prefab should not ask for the names, kinds and texts that only files and tools need.
