package rendertest

import "github.com/dvoyni/cog/plugins/gfx"

// harnessDevice is a recording device, or wgpunative's on the software adapter,
// as the harness wraps it. Its GPU finishes the work submitted to it only
// when the harness's next Step begins, as a GPU a frame behind would, or
// later on the software adapter: a frame submitted in one beat is seen
// complete in the next, so FrameEvent's GPULatency reads FrameInterval. It
// notes the bindings each module's reflection answers, for Frames to name a
// bind group's parameters.
type harnessDevice struct {
	gfx.BackendDevice
	harness *Harness
}

// Submit submits buffers to the wrapped device, and keeps the index it
// answers as the newest submitted.
func (d harnessDevice) Submit(buffers ...gfx.CommandBuffer) (uint64, error) {
	index, err := d.BackendDevice.Submit(buffers...)
	if err == nil {
		d.harness.submittedIndex.Store(index)
	}
	return index, err
}

// Poll answers the newest submission the wrapped device finished, but none
// after the newest the harness's last Step found submitted.
func (d harnessDevice) Poll() uint64 {
	return min(d.BackendDevice.Poll(), d.harness.finishedIndex.Load())
}

// ReflectBindings answers the wrapped device's reflection of module's
// bindings, noting a copy of it.
func (d harnessDevice) ReflectBindings(module gfx.ShaderModule) ([]gfx.ShaderBinding, error) {
	bindings, err := d.BackendDevice.ReflectBindings(module)
	if err == nil {
		noted := make([]gfx.ShaderBinding, len(bindings))
		for index, binding := range bindings {
			noted[index] = binding.Clone()
		}
		d.harness.mutex.Lock()
		d.harness.answeredBindings[module] = noted
		d.harness.mutex.Unlock()
	}
	return bindings, err
}
