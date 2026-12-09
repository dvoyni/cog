// Package platformtest is the suite every window plugin passes: the plugin
// that binds platform's WindowsSocket, URLSocket and OperatingSystemSocket
// and input's KeyboardMouseSocket over an operating system's windows, as host
// does. Each test spawns a kernel of platform, input, the plugin and the
// suite's own plugin from the process's main thread, drives it as a game
// does, and asserts only through platform's WindowManager, input's State and
// the events they publish, never the plugin's own state.
//
// A plugin's own test package runs the suite through a Driver it implements,
// and keeps the process's main thread for it from its TestMain:
//
//	func TestMain(m *testing.M) { platformtest.RunMain(m) }
//
//	func TestPlatformSuite(t *testing.T) { platformtest.Run(t, &driver{}) }
//
// The Driver gives the suite the plugin to spawn, makes what only the system
// sends, as the user's close, for the plugin to report, and reads back what
// the system shows, as a window's title. A method answering Unsupported
// skips the test that called it, saying why: a test skips likewise where
// there is no display, and where the system refuses what it needs, as the
// focus a test process in the background is refused.
//
// The windows the tests open are hidden unless a test needs the focus or the
// pointer, so that few take the screen.
//
// Among the tests are the allocation gates, which fail where a pump, idle or
// through a burst of keys, pointer events and text the driver makes,
// allocates at all once warm, the burst leaving out what the driver answers
// Unsupported for, as a phone's touch makes no hover and no wheel; a
// plugin's benchmark reports the same paths' ns/op and allocs/op:
//
//	func BenchmarkPlatformSuite(b *testing.B) { platformtest.Benchmark(b, &driver{}) }
package platformtest
