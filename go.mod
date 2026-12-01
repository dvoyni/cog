module github.com/dvoyni/cog

go 1.27

require (
	github.com/ebitengine/oto/v3 v3.5.1
	github.com/ebitengine/purego v0.11.0
	github.com/go-text/typesetting v0.3.5
	github.com/gogpu/gogpu v0.0.0
	github.com/gogpu/gpucontext v0.32.0
	github.com/gogpu/gputypes v0.8.2
	github.com/gogpu/naga v0.21.10
	github.com/gogpu/wgpu v0.34.13
	github.com/jfreymuth/oggvorbis v1.0.5
	golang.org/x/image v0.23.0
	golang.org/x/sys v0.47.0
)

require (
	github.com/go-webgpu/goffi v0.6.8 // indirect
	github.com/go-webgpu/webgpu v0.5.5 // indirect
	github.com/jfreymuth/pulse v0.1.3 // indirect
	github.com/jfreymuth/vorbis v1.0.2 // indirect
)

// Cog's forks of gogpu, wgpu and goffi, checked out as submodules.
replace (
	github.com/go-webgpu/goffi => ./submodules/goffi
	github.com/gogpu/gogpu => ./submodules/gogpu
	github.com/gogpu/wgpu => ./submodules/wgpu
)

// Cog's permanent forks of jfreymuth's Vorbis decoder: upstream takes none of
// their changes.
replace (
	github.com/jfreymuth/oggvorbis => github.com/dvoyni/oggvorbis v1.0.6-0.20260921150857-546236badfd4
	github.com/jfreymuth/vorbis => github.com/dvoyni/vorbis v1.0.3-0.20260921150454-ab3e6ce988a8
)
