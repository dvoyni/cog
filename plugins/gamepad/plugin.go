package gamepad

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
)

// PluginName is the gamepad plugin's name.
const PluginName kernel.PluginName = "gamepad"

// Plugin is the gamepad plugin. Its Init binds input.GamepadSocket to a device
// source over the plugin, which holds what the source keeps between runs.
type Plugin struct {
	// deviceLayer is how the devices are read: the machine's, as NewPlugin sets
	// it, or a test's.
	deviceLayer deviceLayer
	// logger is the kernel's, which a failure of the device layer is logged
	// through.
	logger *kernel.Logger
	// slots are the gamepads as the last run reported them, each at its slot.
	slots []slot
	// devices are the devices of the last poll, each at its slot, nil for a
	// slot with none; their capacity is kept between runs.
	devices []device
	// failed is whether the device layer has, which is for good.
	failed bool
}

// NewPlugin returns the gamepad plugin.
func NewPlugin() *Plugin { return &Plugin{deviceLayer: &machineDeviceLayer{}} }

// Name returns PluginName.
func (*Plugin) Name() kernel.PluginName { return PluginName }

// Dependencies names none: binding input's socket is no dependency, since
// bindings resolve after every Init, and Init reads no other plugin's resource.
func (*Plugin) Dependencies() []kernel.PluginName { return nil }

// Init takes the machine's devices for its kernel, and binds the device source
// to input.GamepadSocket. It fails with ErrListedTwice while another kernel of
// the process lists the plugin. It reads no device: the first ProcessInput run
// does.
func (p *Plugin) Init(configurator *kernel.Configurator, _ any) error {
	if err := p.deviceLayer.init(); err != nil {
		return err
	}
	p.logger = configurator.Logger()
	configurator.BindSocket(kernel.Fill[input.GamepadSocket](deviceSource{plugin: p}))
	return nil
}

// Start does nothing.
func (*Plugin) Start(*kernel.Kernel) error { return nil }

// Stop does nothing: a run may still read the devices until the kernel has
// finished its jobs.
func (*Plugin) Stop(*kernel.Kernel) error { return nil }

// Destroy gives the machine's devices up, so that another kernel of the process
// may list the plugin.
func (p *Plugin) Destroy() error {
	p.deviceLayer.destroy()
	return nil
}
