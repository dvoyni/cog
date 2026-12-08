// Package filesystems holds the writable filesystem an application binds to
// platform's WriteFSSocket: NewWriteFS, one call for every system, keeps the
// files in a folder, on disk on the desktop, on disk under the app's data
// path on Android, and in a browser (js) in the page's localStorage under the
// folder as its key. It is an adapter, not a plugin: the application's own
// plugin makes it, binds it in its Init and closes it in its Destroy, beside
// the read mounts it binds, any fs.FS, such as an embed.FS or an os.Root's
// FS. NewResourceFS makes a resource filesystem, a read mount of the
// resource files a plugin carries in its redist tree, the APK's assets on
// Android. NewMemoryFS makes a memory mount, a read mount whose owner puts
// files into it at run time.
//
//	func (p *game) Init(c *kernel.Configurator, _ any) error {
//		writable, err := filesystems.NewWriteFS("saves")
//		if err != nil {
//			return err
//		}
//		p.writable = writable
//		resources, err := filesystems.NewResourceFS(p)
//		if err != nil {
//			return err
//		}
//		c.BindSocket(kernel.Fill[platform.WriteFSSocket](writable))
//		c.AttachSocket(platform.ReadMountSocket{FS: resources})
//		return nil
//	}
//
// See ../docs/design.md.
package filesystems
