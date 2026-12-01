module github.com/dvoyni/cog

go 1.27

require (
	github.com/dvoyni/oggvorbis v1.0.6-0.20261201170749-76dbc2ecacd3
	github.com/ebitengine/oto/v3 v3.5.1
	github.com/ebitengine/purego v0.11.0
	github.com/go-text/typesetting v0.3.5
	github.com/gogpu/gogpu v0.0.0
	github.com/gogpu/gpucontext v0.32.0
	github.com/gogpu/gputypes v0.8.2
	github.com/gogpu/naga v0.21.10
	github.com/gogpu/wgpu v0.34.13
	golang.org/x/image v0.23.0
	golang.org/x/sys v0.47.0
)

require (
	github.com/dvoyni/vorbis v1.0.3-0.20261201170708-7a8d05aca004 // indirect
	github.com/go-webgpu/goffi v0.6.8 // indirect
	github.com/go-webgpu/webgpu v0.5.5 // indirect
	github.com/jfreymuth/pulse v0.1.3 // indirect
)

// Cog's forks of gogpu, wgpu and goffi, at commits pushed to them. A go.work
// copied from go.work.example builds from local checkouts of them instead.
replace (
	github.com/go-webgpu/goffi => github.com/dvoyni/goffi v0.6.9-0.20261113205304-00e16bfefe15
	github.com/gogpu/gogpu => github.com/dvoyni/gogpu v0.54.1-0.20261113182503-4a10da1e5a6d
	github.com/gogpu/wgpu => github.com/dvoyni/wgpu v0.34.6-0.20261201170035-8b7ae97e0915
)
