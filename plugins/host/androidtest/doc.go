// Package androidtest checks host on an Android device with real events: its
// tests, run on the PC, ship the test game in testdata/game with cogship,
// install it on the device adb sees, drive it over adb, as a tap, back, home
// and return, typed text, keys, a turn, a URL, an activity made again, a
// removed task, the game's own end and a trim of memory, and read the lines
// it logs to logcat. They skip, saying why, where adb sees no device: neither
// in ANDROID_HOME's platform-tools nor on PATH, or with no device attached.
// cogship needs the Android SDK, ANDROID_HOME, and a JDK, as its guide says.
//
// The checks change the device's rotation, "Don't keep activities" and media
// volume, and put each back as they found it; they uninstall the game at the
// end.
package androidtest
