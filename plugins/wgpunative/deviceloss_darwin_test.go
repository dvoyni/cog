//go:build amd64 || arm64

package wgpunative_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/wgpunative"
)

// prepareDeviceLoss skips the test, as no loss can be caused on Metal.
func prepareDeviceLoss(t *testing.T) (*wgpunative.Config, func()) {
	t.Skip("Metal reports no device loss, a documented limit: wgpu-hal maps neither a removed device nor a GPU timeout to one")
	return nil, nil
}
