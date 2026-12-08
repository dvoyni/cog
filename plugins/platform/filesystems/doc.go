// Package filesystems holds the writable filesystem an application binds to
// platform's WriteFSSocket: NewWriteFS, one call for every system, keeps the
// files in a folder, on disk on the desktop, and in a browser (js) in the
// page's localStorage under the folder as its key. It is an adapter, not a
// plugin: the application's own plugin makes it, binds it in its Init and
// closes it in its Destroy, beside the read mounts it binds, any fs.FS, such
// as an embed.FS or an os.Root's FS. NewMemoryFS makes a memory mount, a read
// mount whose owner puts files into it at run time.
//
//	func (p *game) Init(c *kernel.Configurator, _ any) error {
//		writable, err := filesystems.NewWriteFS("saves")
//		if err != nil {
//			return err
//		}
//		p.writable = writable
//		c.BindSocket(kernel.Fill[platform.WriteFSSocket](writable))
//		c.AttachSocket(platform.ReadMountSocket{FS: assets})
//		return nil
//	}
//
// See ../docs/design.md.
package filesystems
