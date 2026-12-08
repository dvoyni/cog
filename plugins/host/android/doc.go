// Package android holds what host keeps of a game's Android activity for
// other packages to read: the APK's assets as an fs.FS, AssetFS, and the
// app's internal data path, DataPath, which platform's filesystems read on
// Android. host's entry point records the activity's state, its own JNI
// global reference to the asset manager, the APK's path and the data path,
// at the first ANativeActivity_onCreate in the process, before the game's
// main.main starts. Where no activity started the program, its calls answer
// an error; they never panic.
//
// Its calls build for Android alone, with cgo; elsewhere the package holds
// the asset filesystem's core alone, which its tests run on the desktop.
//
// See ../docs/design.md, "Android: assets and the data path".
package android
