# filesystemsandroid

`github.com/dvoyni/cog/plugins/filesystemsandroid` gives an Android game
[platform](../platform)'s filesystems: the APK's assets as a read mount, and
the app's private files directory for the writable filesystem. These are
adapters, not plugins. They reach the activity through our
[gogpu fork](https://github.com/dvoyni/gogpu), whose bootstrap runs the game
on Android, and read the assets through cgo, in files built for Android alone,
so desktop builds don't change. Its words are platform's, in
[CONTEXT.md](../platform/CONTEXT.md).

## Shape

- **`NewAssetFS() (*AssetFS, error)`** answers the APK's assets, the files
  packed under its `assets/` folder, read through Android's `AAssetManager`.
  `AssetFS` is an `fs.FS`, `fs.ReadDirFS`, `fs.StatFS` and `fs.ReadFileFS`,
  read-only, which the game binds as a `platform.ReadMountSocket`. A file opened
  from it reads and seeks in place, and folders list their files and folders, so
  `fs.WalkDir` and `fs.Glob` reach every asset. It holds nothing to close.
- **`InternalDataPath() (string, error)`** answers the activity's internal
  data path, the app's private files directory, which survives restarts and
  updates and goes with the app. The game gives it to
  `filesystems.NewDiskWriteFS`.
- **`ErrNotAndroid`** is what both answer off Android, and `NewAssetFS` on
  Android built without cgo. **`ErrNoActivity`** is what `NewAssetFS` answers
  before the first activity is created, and `InternalDataPath` while no
  activity lives. `NewAssetFS` also answers why when the APK can't be read.

## Kernel surface

None of its own: an adapter has no `NewPlugin`, `PluginName` or lifecycle, so
there is no plugin order to keep. Its values are what the game's plugin binds to
platform's [`ReadMountSocket` and `WriteFSSocket`](../platform/docs/design.md#the-filesystem-adapters).

## Binding

The game's plugin makes both in its `Init`, in a file built for Android, and
closes the disk filesystem in its `Destroy`:

```go
//go:build android

func (p *game) Init(c *kernel.Configurator, _ any) error {
	assets, err := filesystemsandroid.NewAssetFS()
	if err != nil {
		return err
	}
	dataPath, err := filesystemsandroid.InternalDataPath()
	if err != nil {
		return err
	}
	p.writable, err = filesystems.NewDiskWriteFS(dataPath)
	if err != nil {
		return err
	}
	c.BindSocket[platform.WriteFSSocket](p.writable)
	c.BindSocket(platform.ReadMountSocket{FS: assets})
	return nil
}
```

## The assets

- **They outlive the activity.** The first `NewAssetFS` keeps the current
  activity's `AssetManager` for the process, through a JNI global reference
  never deleted. The activity can be destroyed and created again while
  `main.main` runs, and the assets, a file held open included, still read. A
  later `NewAssetFS` answers the same assets, whether an activity lives or not.
- **They are the APK's alone.** Their names, sizes and folders come from the
  APK's own zip directory, read once by the first `NewAssetFS`. Android's asset
  manager also opens the framework's assets, such as `images/clock_font.png`,
  but the APK doesn't hold them, so here they are missing. A listing, a stat or
  a walk opens no asset; only reading a file goes through the asset manager.
- **Read-only, with no times.** A file's mode is `0o444`, a folder's
  `fs.ModeDir | 0o555`, and `ModTime` is the zero time.
- **Missing and invalid names** are `fs.ErrNotExist` and `fs.ErrInvalid`, as
  path errors.

## Packing them

The APK holds the assets under `assets/`, each entry named with forward
slashes: `assets/sounds/click.ogg`, read as `sounds/click.ogg`. On Windows,
aapt2's `-A` names a nested asset with backslashes, `assets/sounds\click.ogg`,
which Android never finds as `sounds/click.ogg`. So pack them with the step that
adds the `.so`, naming each entry yourself.

## Runs on

Android, arm64, API 29 and later, built with cgo, as the
[gogpu plugin](../gogpu) is. Everywhere else it builds, and its constructors
answer `ErrNotAndroid`.
