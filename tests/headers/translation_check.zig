//! Checks cog.h's translation to Zig, for `zig build check-headers`.
//!
//!   translation_check <translation .zig> <output .zig>
//!       Writes a program that compiles every declaration of cog's in the translation, module "c", but the skipped
//!       ones, and calls none. It fails, naming the declaration, where Zig refuses the translated file, where the
//!       translator could not translate one of cog's whole, and where a skipped one is no longer there.
//!
//! A macro that takes arguments becomes a generic function, whose body Zig compiles only for a call, so of those only
//! the syntax is checked.

const std = @import("std");
const Ast = std.zig.Ast;

/// What Zig cannot use (architecture.md, What Zig cannot call): the inline functions that use the compiler's atomics,
/// and the macros that do not translate.
const skipped_names = [_][]const u8{
    "cog_gfx_sprite_placement", "cog_world_record",  "cog_handle_get",
    "COG_ASSERT",               "COG_STATIC_ASSERT", "COG_GFX_SET_GROUP",
};

/// The macros that fill a row of a component's table, and those they are made of, are skipped by how their names begin,
/// since none translates: a table in Zig is made from the struct.
fn isFieldMacro(name: []const u8) bool {
    return std.mem.startsWith(u8, name, "COG_FIELD_") and !std.mem.startsWith(u8, name, "COG_FIELD_KIND_");
}

/// The program's start. Zig compiles a type's fields only once its size is asked for; a type whose struct the headers
/// never define has none.
const program_start =
    \\const c = @import("c");
    \\
    \\fn compile(comptime declaration: anytype) void {
    \\    if (@TypeOf(declaration.*) == type and @typeInfo(declaration.*) != .@"opaque") _ = @sizeOf(declaration.*);
    \\}
    \\
    \\
;

pub fn main(init: std.process.Init) !u8 {
    const arena = init.arena.allocator();
    const arguments = try init.minimal.args.toSlice(arena);
    const folder = std.Io.Dir.cwd();
    const source = try folder.readFileAllocOptions(init.io, arguments[1], arena, .unlimited, .of(u8), 0);
    const tree = try Ast.parse(arena, source, .{ .mode = .zig });

    if (try reportRefusal(arena, tree)) return 1;

    var program: std.ArrayList(u8) = .empty;
    try program.appendSlice(arena, program_start);
    var found: [skipped_names.len]bool = @splat(false);
    var failed = false;
    var previous_end: usize = 0;
    for (tree.rootDecls()) |node| {
        const comments = source[previous_end..tree.tokenStart(tree.firstToken(node))];
        const last = tree.lastToken(node);
        previous_end = tree.tokenStart(last) + tree.tokenSlice(last).len;
        const name = getName(tree, node) orelse continue;
        if (!isCogName(name) or isFieldMacro(name)) continue;
        if (getSkippedIndex(name)) |index| {
            found[index] = true;
            continue;
        }
        // The translator says in a comment before a declaration what it could not translate there, and gives a
        // function without its body, or a struct without its fields.
        if (std.mem.find(u8, comments, ": warning: ") != null) {
            std.debug.print("{s} does not translate to Zig:\n{s}\n", .{ name, std.mem.trim(u8, comments, "; \r\n") });
            failed = true;
        }
        // A function each, whose name an error in the declaration comes with.
        try program.print(arena, "export fn compile_{s}() void {{\n    compile(&c.{s});\n}}\n", .{ name, name });
    }
    for (skipped_names, found) |name, is_found| if (!is_found) {
        std.debug.print("{s} is skipped by tests/headers/translation_check.zig, but is no longer in the headers\n", .{name});
        failed = true;
    };
    if (failed) return 1;
    try folder.writeFile(init.io, .{ .sub_path = arguments[2], .data = program.items });
    return 0;
}

/// Zig refuses a whole file for one mistake such as a name nothing declares, with no word of the function it is in:
/// prints each mistake after its declaration's name. Whether there was one.
fn reportRefusal(arena: std.mem.Allocator, tree: Ast) !bool {
    const zir = try std.zig.AstGen.generate(arena, tree);
    if (!zir.hasCompileErrors()) return false;
    var errors: std.zig.ErrorBundle.Wip = try .init(arena);
    try errors.addZirErrorMessages(zir, tree, tree.source, "cog.h translated");
    const bundle = try errors.toOwnedBundle("");
    for (bundle.getMessages()) |index| {
        const message = bundle.getErrorMessage(index);
        const location = bundle.getSourceLocation(message.src_loc);
        std.debug.print("{s} does not translate to Zig: {s}\n    {s}\n", .{
            getNameAt(tree, location.span_main) orelse "cog.h",
            bundle.nullTerminatedString(message.msg),
            std.mem.trim(u8, bundle.nullTerminatedString(location.source_line), " "),
        });
    }
    return true;
}

/// The name of the top-level declaration that holds a byte of the file.
fn getNameAt(tree: Ast, offset: usize) ?[]const u8 {
    for (tree.rootDecls()) |node|
        if (offset >= tree.tokenStart(tree.firstToken(node)) and offset <= tree.tokenStart(tree.lastToken(node))) return getName(tree, node);
    return null;
}

fn getName(tree: Ast, node: Ast.Node.Index) ?[]const u8 {
    if (tree.fullVarDecl(node)) |variable| return tree.tokenSlice(variable.ast.mut_token + 1);
    var buffer: [1]Ast.Node.Index = undefined;
    const function = tree.fullFnProto(&buffer, node) orelse return null;
    return tree.tokenSlice(function.name_token orelse return null);
}

/// A name of cog's, a tag's among them, which the translator puts its kind before.
fn isCogName(name: []const u8) bool {
    for ([_][]const u8{ "cog_", "COG_", "struct_cog_", "union_cog_", "enum_cog_" }) |prefix|
        if (std.mem.startsWith(u8, name, prefix)) return true;
    return false;
}

fn getSkippedIndex(name: []const u8) ?usize {
    for (skipped_names, 0..) |skip, index| if (std.mem.eql(u8, name, skip)) return index;
    return null;
}
