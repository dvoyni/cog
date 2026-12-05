// Package filesystemsandroid holds the filesystems an Android game binds to
// platform's sockets: NewAssetFS reads the APK's assets, a read mount, and
// InternalDataPath answers the app's private files directory, for
// filesystems.NewDiskWriteFS to keep the writable filesystem in. They are
// adapters, not plugins: the game's own plugin makes them in its Init and
// binds them, as it binds an embed.FS and a disk filesystem on desktop.
//
//	func (p *game) Init(c *kernel.Configurator, _ any) error {
//		assets, err := filesystemsandroid.NewAssetFS()
//		if err != nil {
//			return err
//		}
//		dataPath, err := filesystemsandroid.InternalDataPath()
//		if err != nil {
//			return err
//		}
//		writable, err := filesystems.NewDiskWriteFS(dataPath)
//		if err != nil {
//			return err
//		}
//		p.writable = writable
//		c.BindSocket[platform.WriteFSSocket](writable)
//		c.BindSocket(platform.ReadMountSocket{FS: assets})
//		return nil
//	}
//
// Both reach the activity through our gogpu fork, whose bootstrap runs the
// game on Android, and the assets through cgo, in files built for Android
// alone. Off Android, or on Android without cgo, the constructors answer
// ErrNotAndroid.
//
// See ../platform/docs/design.md.
package filesystemsandroid
