# filesystemsandroid

An adapter package, not a plugin: Android's filesystems for platform's sockets, the APK's assets as `AssetFS` and the activity's `InternalDataPath`. See `README.md`.

- `AssetFS` knows the assets from the APK's zip directory (`readAPKAssetSizes`, in `apkassets.go`), and reads their bytes through `assetLibrary`. `nativeAssetLibrary` (`assetlibrary_android.go`) is the real one, over `AAssetManager` with cgo. The tests run on any OS over `fakeAssetLibrary`, which also opens assets the APK lacks, as Android's asset manager opens the framework's.
- Every cgo file is built for Android with cgo alone (`_android.go` and `//go:build cgo`). `assetlibrary_other.go` answers `ErrNotAndroid` everywhere else, so the package builds with cgo off and on, on every OS.
- The cgo build is checked by hand against NDK r29:

  ```bash
  GOWORK=off GOOS=android GOARCH=arm64 CGO_ENABLED=1 \
    CC="<NDK>/toolchains/llvm/prebuilt/<host>/bin/clang --target=aarch64-linux-android29" \
    go vet ./plugins/filesystemsandroid/
  ```

  What only a device shows, an asset read from a real APK and a write surviving a restart, is checked on a device.
