package rendertest

import (
	"io/fs"

	"github.com/dvoyni/cog/libs/wgsl/preprocessor"
	"github.com/dvoyni/cog/plugins/gfx"
)

// harnessInstance is gfx's instance as the harness wraps it, the recording
// one or, on the software adapter, wgpunative's: each adapter it answers is a
// harnessAdapter, and each shader it preprocesses is preprocessed for real.
type harnessInstance struct {
	gfx.BackendSocket
	harness *Harness
}

// RequestAdapter answers the wrapped instance's adapter, wrapped.
func (i harnessInstance) RequestAdapter(options gfx.RequestAdapterOptions) (gfx.BackendAdapter, error) {
	adapter, err := i.BackendSocket.RequestAdapter(options)
	if err != nil {
		return nil, err
	}
	return harnessAdapter{BackendAdapter: adapter, harness: i.harness}, nil
}

// PreprocessShader preprocesses on the wrapped instance, the recording one
// recording the call and answering a failure queued for it, and answers the
// shader at path preprocessed with defines by libs/wgsl/preprocessor, the
// backends' preprocessor, reading the files it includes from files as a
// device does, since the recording instance answers the text as it is.
func (i harnessInstance) PreprocessShader(files fs.FS, path string, defines []gfx.ShaderDefine) (string, error) {
	if _, err := i.BackendSocket.PreprocessShader(files, path, defines); err != nil {
		return "", err
	}
	return preprocessor.Preprocess(files, path, defines)
}
