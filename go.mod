module github.com/dvoyni/cog

go 1.27

require (
	github.com/dvoyni/cog/redist v0.1.0
	github.com/dvoyni/gogpu v0.54.1-0.20261205174856-e4b57a5e7e86
	github.com/dvoyni/naga v0.19.1-0.20261205070550-20917cdf3acf
	github.com/dvoyni/oggvorbis v1.0.6-0.20261205085806-32c9f6aaf5d1
	github.com/dvoyni/wgpu v0.34.6-0.20261205080724-2538bc3f1982
	github.com/ebitengine/oto/v3 v3.5.1
	github.com/ebitengine/purego v0.11.0
	github.com/go-text/typesetting v0.3.5
	github.com/gogpu/gpucontext v0.32.1
	github.com/gogpu/gputypes v0.9.2
	github.com/google/jsonschema-go v0.4.3
	github.com/modelcontextprotocol/go-sdk v1.9.0
	go.yaml.in/yaml/v3 v3.0.4
	golang.org/x/image v0.23.0
	golang.org/x/sys v0.47.0
)

require (
	github.com/dvoyni/goffi v0.6.9-0.20261205072627-ea39576a6ef6 // indirect
	github.com/go-webgpu/goffi v0.6.3 // indirect
	github.com/go-webgpu/webgpu v0.5.5 // indirect
	github.com/jfreymuth/pulse v0.1.3 // indirect
	github.com/segmentio/asm v1.1.3 // indirect
	github.com/segmentio/encoding v0.5.4 // indirect
	github.com/yosida95/uritemplate/v3 v3.0.2 // indirect
	golang.org/x/oauth2 v0.35.0 // indirect
	golang.org/x/sync v0.20.0 // indirect
	golang.org/x/time v0.15.0 // indirect
)

// Until redist/v0.1.0 is tagged and pushed, cog builds against the redist
// module in this repository. The release step that pushes that first tag
// removes this replace; see AGENTS.md's Layout.
replace github.com/dvoyni/cog/redist => ./redist
