//go:build !js && !android

package filesystems

// resolveWriteFolder answers folder as NewWriteFS opens it on the desktop:
// as it is, a relative one resolved against the working directory by the
// open.
func resolveWriteFolder(folder string) (string, error) { return folder, nil }
