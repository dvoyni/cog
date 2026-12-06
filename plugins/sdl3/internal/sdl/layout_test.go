//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl

import (
	"bufio"
	"bytes"
	"flag"
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"regexp"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"testing"
)

// update rewrites testdata/headers.txt from the headers, through clang.
var update = flag.Bool("update", false, "rewrite testdata/headers.txt from the headers, compiling them with clang")

// tablePath is the table of what the headers compile to: the size, alignment
// and member offsets of every C struct the binding mirrors, and the value of
// every integer constant it declares.
const tablePath = "testdata/headers.txt"

// includes are the headers the binding is written from, which the C
// programs include.
var includes = []string{"SDL_events.h", "SDL_init.h", "SDL_video.h", "SDL_metal.h", "SDL_mouse.h", "SDL_hints.h", "SDL_version.h", "SDL_properties.h", "SDL_error.h"}

// structLayout names a Go struct's C struct and the C member each named
// field mirrors, in order.
type structLayout struct {
	cName   string
	goType  reflect.Type
	members []string
}

// layouts are the structs the binding declares.
var layouts = []structLayout{
	{"SDL_Event", reflect.TypeFor[Event](), []string{"type"}},
	{"SDL_WindowEvent", reflect.TypeFor[WindowEvent](), []string{"type", "reserved", "timestamp", "windowID", "data1", "data2"}},
}

// constant is an integer constant the binding declares: its C name, its Go
// name, which TestEveryConstantAndStructIsCompared finds in sdl.go, and its
// value.
type constant struct {
	cName, goName string
	value         uint64
}

var constants = []constant{
	{"SDL_INIT_VIDEO", "InitVideo", uint64(InitVideo)},
	{"SDL_WINDOW_FULLSCREEN", "WindowFullscreen", uint64(WindowFullscreen)},
	{"SDL_WINDOW_HIDDEN", "WindowHidden", uint64(WindowHidden)},
	{"SDL_WINDOW_RESIZABLE", "WindowResizable", uint64(WindowResizable)},
	{"SDL_WINDOW_INPUT_FOCUS", "WindowInputFocus", uint64(WindowInputFocus)},
	{"SDL_WINDOW_HIGH_PIXEL_DENSITY", "WindowHighPixelDensity", uint64(WindowHighPixelDensity)},
	{"SDL_WINDOW_MOUSE_RELATIVE_MODE", "WindowMouseRelativeMode", uint64(WindowMouseRelativeMode)},
	{"SDL_EVENT_WINDOW_MOUSE_ENTER", "EventWindowMouseEnter", uint64(EventWindowMouseEnter)},
	{"SDL_EVENT_WINDOW_MOUSE_LEAVE", "EventWindowMouseLeave", uint64(EventWindowMouseLeave)},
	{"SDL_EVENT_WINDOW_CLOSE_REQUESTED", "EventWindowCloseRequested", uint64(EventWindowCloseRequested)},
	{"SDL_EVENT_MOUSE_MOTION", "EventMouseMotion", uint64(EventMouseMotion)},
	{"SDL_SYSTEM_CURSOR_TEXT", "SystemCursorText", uint64(SystemCursorText)},
	{"SDL_SYSTEM_CURSOR_WAIT", "SystemCursorWait", uint64(SystemCursorWait)},
	{"SDL_SYSTEM_CURSOR_CROSSHAIR", "SystemCursorCrosshair", uint64(SystemCursorCrosshair)},
	{"SDL_SYSTEM_CURSOR_NWSE_RESIZE", "SystemCursorNWSEResize", uint64(SystemCursorNWSEResize)},
	{"SDL_SYSTEM_CURSOR_NESW_RESIZE", "SystemCursorNESWResize", uint64(SystemCursorNESWResize)},
	{"SDL_SYSTEM_CURSOR_EW_RESIZE", "SystemCursorEWResize", uint64(SystemCursorEWResize)},
	{"SDL_SYSTEM_CURSOR_NS_RESIZE", "SystemCursorNSResize", uint64(SystemCursorNSResize)},
	{"SDL_SYSTEM_CURSOR_MOVE", "SystemCursorMove", uint64(SystemCursorMove)},
	{"SDL_SYSTEM_CURSOR_NOT_ALLOWED", "SystemCursorNotAllowed", uint64(SystemCursorNotAllowed)},
	{"SDL_SYSTEM_CURSOR_POINTER", "SystemCursorPointer", uint64(SystemCursorPointer)},
	{"SDL_HINT_OVERRIDE", "HintOverride", uint64(HintOverride)},
	{"SDL_VERSION", "Version", Version},
}

// stringConstant is a property name or a hint the binding declares, its C
// name, its Go name and its value.
type stringConstant struct {
	cName, goName, value string
}

var stringConstants = []stringConstant{
	{"SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER", "PropWindowWin32InstancePointer", PropWindowWin32InstancePointer},
	{"SDL_PROP_WINDOW_WIN32_HWND_POINTER", "PropWindowWin32HWNDPointer", PropWindowWin32HWNDPointer},
	{"SDL_PROP_WINDOW_X11_DISPLAY_POINTER", "PropWindowX11DisplayPointer", PropWindowX11DisplayPointer},
	{"SDL_PROP_WINDOW_X11_WINDOW_NUMBER", "PropWindowX11WindowNumber", PropWindowX11WindowNumber},
	{"SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER", "PropWindowWaylandDisplayPointer", PropWindowWaylandDisplayPointer},
	{"SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER", "PropWindowWaylandSurfacePointer", PropWindowWaylandSurfacePointer},
	{"SDL_HINT_NO_SIGNAL_HANDLERS", "HintNoSignalHandlers", HintNoSignalHandlers},
	{"SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE", "HintQuitOnLastWindowClose", HintQuitOnLastWindowClose},
	{"SDL_HINT_VIDEO_DRIVER", "HintVideoDriver", HintVideoDriver},
}

// table is testdata/headers.txt, read.
type table struct {
	// sizes and aligns are each struct's, and offsets each member's, by
	// "struct.member".
	sizes, aligns, offsets map[string]uint64
	constants              map[string]uint64
}

func readTable(t *testing.T) table {
	t.Helper()
	source, err := os.ReadFile(tablePath)
	if err != nil {
		t.Fatal(err)
	}
	tb := table{sizes: map[string]uint64{}, aligns: map[string]uint64{}, offsets: map[string]uint64{}, constants: map[string]uint64{}}
	for line := range strings.Lines(string(source)) {
		fields := strings.Fields(line)
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		number := func(i int) uint64 {
			n, err := strconv.ParseUint(fields[i], 10, 64)
			if err != nil {
				t.Fatalf("%s: %q: %v", tablePath, line, err)
			}
			return n
		}
		switch {
		case fields[0] == "struct" && len(fields) == 4:
			tb.sizes[fields[1]], tb.aligns[fields[1]] = number(2), number(3)
		case fields[0] == "member" && len(fields) == 4:
			tb.offsets[fields[1]+"."+fields[2]] = number(3)
		case fields[0] == "const" && len(fields) == 3:
			tb.constants[fields[1]] = number(2)
		default:
			t.Fatalf("%s: the line %q is none the table holds", tablePath, line)
		}
	}
	return tb
}

// goFields answers the fields of a struct but its blank ones.
func goFields(typ reflect.Type) []reflect.StructField {
	var fields []reflect.StructField
	for field := range typ.Fields() {
		if field.Name != "_" {
			fields = append(fields, field)
		}
	}
	return fields
}

func TestStructLayoutsMatchTheHeaders(t *testing.T) {
	tb := readTable(t)
	for _, s := range layouts {
		size, found := tb.sizes[s.cName]
		if !found {
			t.Errorf("%s: the table holds no such struct", s.cName)
			continue
		}
		if uint64(s.goType.Size()) != size || uint64(s.goType.Align()) != tb.aligns[s.cName] {
			t.Errorf("%s: %s is %d bytes aligned to %d, the C struct %d aligned to %d", s.cName, s.goType, s.goType.Size(), s.goType.Align(), size, tb.aligns[s.cName])
		}
		fields := goFields(s.goType)
		if len(fields) != len(s.members) {
			t.Errorf("%s: %s has %d fields for %d C members", s.cName, s.goType, len(fields), len(s.members))
			continue
		}
		for i, field := range fields {
			key := s.cName + "." + s.members[i]
			offset, found := tb.offsets[key]
			switch {
			case !found:
				t.Errorf("%s: the table holds no such member", key)
			case uint64(field.Offset) != offset:
				t.Errorf("%s: %s.%s is at %d, the C member at %d", key, s.goType, field.Name, field.Offset, offset)
			}
		}
	}
}

func TestConstantsMatchTheHeaders(t *testing.T) {
	tb := readTable(t)
	for _, c := range constants {
		value, found := tb.constants[c.cName]
		switch {
		case !found:
			t.Errorf("%s: the table holds no such constant", c.cName)
		case c.value != value:
			t.Errorf("%s: the binding's is %#x, the header's %#x", c.cName, c.value, value)
		}
	}
}

// stringDefine matches a header's definition of a string constant.
var stringDefine = regexp.MustCompile(`(?m)^#define\s+(SDL_\w+)\s+"([^"]*)"`)

func TestStringConstantsMatchTheHeaders(t *testing.T) {
	defined := map[string]string{}
	for _, name := range includes {
		contents, err := os.ReadFile(filepath.Join("headers", "SDL3", name))
		if err != nil {
			t.Fatal(err)
		}
		for _, match := range stringDefine.FindAllStringSubmatch(string(contents), -1) {
			defined[match[1]] = match[2]
		}
	}
	for _, c := range stringConstants {
		value, found := defined[c.cName]
		switch {
		case !found:
			t.Errorf("%s: the headers define no such string", c.cName)
		case c.value != value:
			t.Errorf("%s: the binding's is %q, the header's %q", c.cName, c.value, value)
		}
	}
}

// TestEveryConstantAndStructIsCompared checks that every constant and struct
// sdl.go declares is in constants, stringConstants or layouts.
func TestEveryConstantAndStructIsCompared(t *testing.T) {
	compared := map[string]bool{}
	for _, c := range constants {
		compared[c.goName] = true
	}
	for _, c := range stringConstants {
		compared[c.goName] = true
	}
	for _, s := range layouts {
		compared[s.goType.Name()] = true
	}
	parsed, err := parser.ParseFile(token.NewFileSet(), "sdl.go", nil, 0)
	if err != nil {
		t.Fatal(err)
	}
	for _, declaration := range parsed.Decls {
		general, isGeneral := declaration.(*ast.GenDecl)
		if !isGeneral {
			continue
		}
		for _, spec := range general.Specs {
			switch spec := spec.(type) {
			case *ast.ValueSpec:
				for _, name := range spec.Names {
					if general.Tok == token.CONST && !compared[name.Name] {
						t.Errorf("sdl.go: the constant %s is compared with no header", name.Name)
					}
				}
			case *ast.TypeSpec:
				if _, isStruct := spec.Type.(*ast.StructType); isStruct && !compared[spec.Name.Name] {
					t.Errorf("sdl.go: the struct %s is compared with no header", spec.Name.Name)
				}
			}
		}
	}
}

// targets are the targets the binding builds for, as clang names them.
var targets = []string{
	"x86_64-pc-windows-msvc", "aarch64-pc-windows-msvc",
	"x86_64-unknown-linux-gnu", "aarch64-unknown-linux-gnu",
	"x86_64-apple-macos11", "arm64-apple-macos11",
}

// stubs stand in for the system headers SDL's headers include beyond the
// ones every clang has of its own, each empty or defining what SDL reads of
// it from clang's predefined macros, so the headers compile for every target
// with clang alone, alike on any host: endian.h gives Linux its byte order,
// AvailabilityMacros.h macOS its deployment target and TargetConditionals.h
// says macOS, not iOS. winapifamily.h is left out, which SDL takes for
// desktop Windows.
var stubs = map[string]string{
	"string.h":   "#include <stddef.h>\n",
	"wchar.h":    "#include <stddef.h>\n",
	"inttypes.h": "#include <stdint.h>\n",
	"malloc.h":   "",
	"process.h":  "",
	"endian.h": "#define __LITTLE_ENDIAN __ORDER_LITTLE_ENDIAN__\n" +
		"#define __BIG_ENDIAN __ORDER_BIG_ENDIAN__\n" +
		"#define __BYTE_ORDER __BYTE_ORDER__\n",
	"AvailabilityMacros.h": "#define MAC_OS_X_VERSION_MIN_REQUIRED __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__\n",
	"TargetConditionals.h": "#define TARGET_OS_MAC 1\n#define TARGET_OS_OSX 1\n#define TARGET_OS_IPHONE 0\n",
}

// TestTheTableIsWhatTheHeadersCompileTo checks, through static assertions
// clang compiles freestanding, from stubs and none of the host's system
// headers, that every target the binding builds for lays the headers out as
// the table says, and that the table holds what the binding declares and
// nothing else. With -update it first rewrites the table from a program
// compiled and run on this machine, which needs a C library beside clang. It
// skips where there is no clang.
func TestTheTableIsWhatTheHeadersCompileTo(t *testing.T) {
	clang, err := exec.LookPath("clang")
	if err != nil {
		t.Skip("no clang to compile the headers with")
	}
	headers, err := filepath.Abs("headers")
	if err != nil {
		t.Fatal(err)
	}
	directory := t.TempDir()
	if *update {
		writeTable(t, clang, headers, directory)
	}
	committed, err := os.ReadFile(tablePath)
	if err != nil {
		t.Fatal(err)
	}
	if want := tableKeys(); !slices.Equal(tableLines(committed), want) {
		t.Errorf("%s does not name what the binding declares, %d lines: run go test -run TestTheTableIsWhatTheHeadersCompileTo -update", tablePath, len(want))
	}
	stubDirectory := filepath.Join(directory, "stubs")
	if err := os.Mkdir(stubDirectory, 0o755); err != nil {
		t.Fatal(err)
	}
	for name, contents := range stubs {
		if err := os.WriteFile(filepath.Join(stubDirectory, name), []byte(contents), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	assertions := filepath.Join(directory, "assertions.c")
	if err := os.WriteFile(assertions, assertionProgram(t, committed), 0o644); err != nil {
		t.Fatal(err)
	}
	for _, target := range targets {
		// -nostdlibinc keeps out the host's system headers, an SDK or a C
		// library, leaving clang's own; SDL_DISABLE_ANALYZE_MACROS keeps out
		// the annotations of MSVC's sal.h.
		command := exec.Command(clang, "-std=c11", "-target", target, "-ffreestanding", "-nostdlibinc", "-fsyntax-only", "-DSDL_DISABLE_ANALYZE_MACROS", "-I", stubDirectory, "-I", headers, assertions)
		if output, err := command.CombinedOutput(); err != nil {
			t.Errorf("%s lays the headers out otherwise than %s says: %v\n%s", target, tablePath, err, output)
		}
	}
}

// writeTable compiles and runs tableProgram on this machine, in directory,
// and writes what it prints to the table.
func writeTable(t *testing.T, clang, headers, directory string) {
	t.Helper()
	program := filepath.Join(directory, "table.c")
	if err := os.WriteFile(program, tableProgram(), 0o644); err != nil {
		t.Fatal(err)
	}
	executable := filepath.Join(directory, "table")
	if runtime.GOOS == "windows" {
		executable += ".exe"
	}
	if output, err := exec.Command(clang, "-std=c11", "-I", headers, "-o", executable, program).CombinedOutput(); err != nil {
		t.Fatalf("clang: %v\n%s", err, output)
	}
	computed, err := exec.Command(executable).Output()
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(tablePath, append([]byte(tableHeader), computed...), 0o644); err != nil {
		t.Fatal(err)
	}
}

// tableKeys answers what each line of the table names, in the order
// tableProgram prints them: "struct name", "member struct name" and "const
// name".
func tableKeys() []string {
	var keys []string
	for _, s := range layouts {
		keys = append(keys, "struct "+s.cName)
		for _, m := range s.members {
			keys = append(keys, "member "+s.cName+" "+m)
		}
	}
	for _, c := range constants {
		keys = append(keys, "const "+c.cName)
	}
	return keys
}

// tableLines answers what each line of table names, as tableKeys does.
func tableLines(table []byte) []string {
	var keys []string
	for line := range strings.Lines(string(table)) {
		fields := strings.Fields(line)
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		if fields[0] == "member" {
			keys = append(keys, strings.Join(fields[:3], " "))
		} else {
			keys = append(keys, strings.Join(fields[:2], " "))
		}
	}
	return keys
}

// tableHeader opens testdata/headers.txt.
const tableHeader = `# What headers/SDL3 compiles to, for every struct and integer constant the
# binding mirrors: "struct name size alignment", "member struct name offset"
# and "const name value". Every target the binding builds for compiles them
# alike. Written by
# go test -run TestTheTableIsWhatTheHeadersCompileTo -update, with clang.
`

// includeLines answers the C lines including the headers.
func includeLines() string {
	var w strings.Builder
	for _, name := range includes {
		fmt.Fprintf(&w, "#include \"SDL3/%s\"\n", name)
	}
	return w.String()
}

// tableProgram is a C program that prints the table.
func tableProgram() []byte {
	var w bytes.Buffer
	w.WriteString("#include <stdio.h>\n#include <stddef.h>\n" + includeLines() + "\nint main(void) {\n")
	for _, s := range layouts {
		fmt.Fprintf(&w, "\tprintf(\"struct %s %%zu %%zu\\n\", sizeof(%s), _Alignof(%s));\n", s.cName, s.cName, s.cName)
		for _, m := range s.members {
			fmt.Fprintf(&w, "\tprintf(\"member %s %s %%zu\\n\", offsetof(%s, %s));\n", s.cName, m, s.cName, m)
		}
	}
	for _, c := range constants {
		fmt.Fprintf(&w, "\tprintf(\"const %s %%llu\\n\", (unsigned long long)(%s));\n", c.cName, c.cName)
	}
	w.WriteString("\treturn 0;\n}\n")
	return w.Bytes()
}

// assertionProgram is a C file that compiles only for a target that lays the
// headers out as table says.
func assertionProgram(t *testing.T, table []byte) []byte {
	t.Helper()
	var w bytes.Buffer
	w.WriteString("#include <stddef.h>\n" + includeLines() + "\n")
	lines := bufio.NewScanner(bytes.NewReader(table))
	for lines.Scan() {
		fields := strings.Fields(lines.Text())
		if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
			continue
		}
		switch fields[0] {
		case "struct":
			fmt.Fprintf(&w, "_Static_assert(sizeof(%s) == %s && _Alignof(%s) == %s, \"%s\");\n", fields[1], fields[2], fields[1], fields[3], fields[1])
		case "member":
			fmt.Fprintf(&w, "_Static_assert(offsetof(%s, %s) == %s, \"%s.%s\");\n", fields[1], fields[2], fields[3], fields[1], fields[2])
		case "const":
			fmt.Fprintf(&w, "_Static_assert((unsigned long long)(%s) == %sULL, \"%s\");\n", fields[1], fields[2], fields[1])
		default:
			t.Fatalf("the table's line %q is none it holds", lines.Text())
		}
	}
	return w.Bytes()
}
