# Prototype: declaring a tree with zero allocations

Throwaway code for [cog#978](https://github.com/dvoyni/cog/issues/978). No part
of cog.

**Question:** what do the calls that declare a tree look like, so that a steady
frame allocates nothing, the declaring included?

## Verdict

Given 2026-11-28: the [checked](checked/screen_test.go) shape.

- Elements are preallocated whole, linked by pointer and handed out again each
  frame. One lives that frame, and using it later panics.
- The caller holds a 16-byte value, and an element is a reference: a setter
  changes it, and it has one parent.
- Constructors come from what holds the elements, `f.Row(…)`.
- The ID is the game's own `comparable` type, a type parameter of the element and
  of what holds it. ui never makes one: every ID comes from the caller.
- Text the game formats each frame is the game's own cost.

## Run

The module is outside the workspace, so from this folder:

```powershell
$env:GOWORK = 'off'
go test -v ./...                                          # trees, allocations, traps
go test -run '^$' -bench . -benchmem -count 5 -p 1 ./...  # time
```

Unpinned runs on the Ryzen 9 7950X3D, whose two core dies differ, moved by up to
half. Pin the shell first, which the tests it starts inherit:

```powershell
(Get-Process -Id $PID).ProcessorAffinity = 0xFFFF
```

[results.txt](results.txt) holds the pinned runs the numbers below come from.

## The shapes

Each declares the same screen: a header, a looped list of items, a visual of the
game's own, an ID per item and a tooltip on the hovered one. Each checks its tree
against `common.WantTree`. Read each shape's `screen_test.go`: that is the call
site being judged.

| Shape | An element is | A list in a loop | Same meaning as v1 |
|---|---|---|---|
| [v1](v1/screen_test.go) | a 424-byte value | build a slice | baseline |
| [value](value/screen_test.go) | a 416-byte value, from the frame | `.Each(count, func(i) Element)` | yes |
| [handle](handle/screen_test.go) | whole in one slice, named by index in 16 bytes, linked by index | `list.Add(x)` | **no**: copies are one element, one parent only |
| [closure](closure/screen_test.go) | declared by calling inside `Content(func(){…})` | a plain loop | **no**: components return nothing |
| [chain](chain/screen_test.go) | a 16-byte value naming a chain of small records | `list = list.Children(x)` | yes |
| [pointer](pointer/screen_test.go) | whole in one buffer made beforehand, held by `*Element`, linked by pointer | `list.Children(x)` | **no**, as handle |
| [checked](checked/screen_test.go), **chosen** | whole in chunks that never move, held as pointer and frame number in 16 bytes, linked by pointer; generic over the ID type | `list.Children(x)` | **no**, as handle |

## Results

Medians of 5 on a Ryzen 9 7950X3D, pinned to processors 0-15. 100 items are 411
elements.

| Shape | Allocations, 100 items | 10 items | 100 items | An element with 6 modifiers |
|---|---|---|---|---|
| v1 | 411 (194 KB) | 6.2 µs | 51 µs | |
| value | 0 | 4.1 µs | 32 µs | 54 ns |
| handle | 0 | 1.7 µs | 13.3 µs | 16 ns |
| closure | 0 | 1.7 µs | 13.0 µs | |
| chain | 0 | 2.1 µs | 16.6 µs | 33 ns |
| pointer | 0 | 1.2 µs | 9.9 µs | 10 ns |
| checked | 0 | 1.3 µs | 10.8 µs | 11 ns |

checked comes from a second run, in which pointer measured 1.18 µs, 9.45 µs and
10 ns: compare the two there.

The stand-in element carries as many properties as v1's. v2's will carry more,
which the value shape pays for on every modifier and the others once.

## Siblings in memory

Elements lie in the order of the calls, and Go makes an argument's whole subtree
before the next argument. Siblings that are leaves lie side by side; siblings with
children of their own do not. From `go test -v ./pointer`, three items:

```
column:0 in slot 0, children in slots 4 8 12     the list's rows
button:0 in slot 4, children in slots 1 2 3      one row's leaves
```

Rearranging the tree so that every element's children are side by side, against
one walk of it reading a few properties and writing a result:

| Elements | Walk as declared | Walk side by side | Rearranging |
|---|---|---|---|
| 411 | 1.18 µs | 1.25 µs | 6.9 µs |
| 4011 | 22.0 µs | 18.1 µs | 77 µs |

The rearranging pays for itself after some 20 walks of 4011 elements, and never at
411. The walk is a stand-in for a sizing pass, not one.

## What it showed

- **v1's package calls cannot stay.** A component that returns a container must
  keep its children somewhere that outlives it: two spacers in a returned row
  cost an allocation with no visual involved. Constructors come from the frame,
  `f.Row(…)`.
- **A game's own visual needs no registration and no new call.** v1's
  `Visual(visual, params)` stays: the params are kept in a store per type, and
  the element holds a pointer into it.
- **An element lives one frame** in every shape but v1. v1 let a tree be built
  once and added every frame.
- **A bare pointer cannot be refused after its frame.** One kept from last frame
  silently changes whatever this frame put there (`TestKeptPointer`). checked
  holds the frame's number beside the pointer and panics (`TestKeptElement`), for
  about 14% over pointer.
- **One buffer cannot grow under pointers.** pointer's is made beforehand and
  panics when full; checked adds a chunk.
- **IDs for 1000 items:** `"slot:" + strconv.Itoa(i)` 1900 allocations;
  `ID{Name: "slot", Index: i}` none; the game's own type boxed 744; the same type
  kept in a typed store none.
- **An ID type of the game's own as a type parameter** is kept in the element by
  value and allocates nothing, its zero value an ID like any other (`checked`'s
  `TestOwnIDType`). The other shapes use `common.ID`.

Three ways a caller brings an allocation back, measured on the handle shape
([edges_test.go](handle/edges_test.go)):

- picking a container into a variable (`container := f.Row`) and calling it;
- a visual with state of its own passed by value, where state belongs in params;
- a label's text formatted each frame, which is the game's own string.

## Limits

The prototype only declares. It lays out and draws nothing, gives no way to read
interactions back, and does not say how long a pointer into a typed store must
last for whoever reads it next frame.
