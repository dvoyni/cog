package filesystemsandroid

import "errors"

// ErrNotAndroid is what NewAssetFS and InternalDataPath answer off Android,
// and NewAssetFS on Android built without cgo.
var ErrNotAndroid = errors.New("filesystemsandroid: the APK's assets and the data path are Android's, built with cgo")

// ErrNoActivity is what NewAssetFS answers before the first activity is
// created, and InternalDataPath while no activity lives.
var ErrNoActivity = errors.New("filesystemsandroid: no Android activity lives")

// errIsDirectory is why a folder's name cannot be read as a file.
var errIsDirectory = errors.New("is a directory")

// errNotDirectory is why a file's name cannot be listed as a folder.
var errNotDirectory = errors.New("not a directory")
