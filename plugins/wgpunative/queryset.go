//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// queryTypes are wgpu-native's query types by gfx's, which webgpu.h numbers
// from one.
var queryTypes = map[gfx.QueryType]wgpu.QueryType{
	gfx.QueryTypeOcclusion: wgpu.QueryTypeOcclusion,
	gfx.QueryTypeTimestamp: wgpu.QueryTypeTimestamp,
}

// CreateQuerySet creates wgpu-native's query set and stores it at querySet's
// index. A type gfx does not name answers an error: wgpu-native aborts on
// one.
func (d *device) CreateQuerySet(querySet gfx.QuerySet, descriptor gfx.QuerySetDescriptor) error {
	queryType, found := queryTypes[descriptor.Type]
	if !found {
		return fmt.Errorf("wgpunative: a query set of the type %d, which names none", descriptor.Type)
	}
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.QuerySetDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Type = queryType
	native.Count = descriptor.Count
	*d.querySets.Grow(querySet.Index()) = c.DeviceCreateQuerySet(d.handle, native)
	return d.lossError()
}

// ReleaseQuerySet releases the query set stored at querySet's index;
// wgpu-native keeps it while a submit using it lives.
func (d *device) ReleaseQuerySet(querySet gfx.QuerySet) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.querySets, querySet.Index(), d.caller.QuerySetRelease)
}
