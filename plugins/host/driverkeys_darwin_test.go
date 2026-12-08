//go:build amd64 || arm64

package host_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/host/internal/appkit"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// errNoNumLock is what Key answers for Num Lock in force, which macOS has
// not, and errUnplacedKey for a key AppKit places nowhere.
var (
	errNoNumLock   = platformtest.Unsupported("macOS has no Num Lock")
	errUnplacedKey = platformtest.Unsupported("AppKit gives that key no code")
)

// madeFlags are the modifier flags the last Key made, in force for the
// mouse's events made after it, for plugin, the plugin the driver made them
// for: the events reach no window server, whose modifiers stay as they are.
var madeFlags struct {
	plugin *host.Plugin
	flags  appkit.ModifierFlags
}

// flags answers the modifier flags the last Key made for d's plugin, 0
// where it made none.
func (d *driver) flags() appkit.ModifierFlags {
	if madeFlags.plugin != d.plugin {
		return 0
	}
	return madeFlags.flags
}

// Key posts the key going down or up, with the modifiers' flags, as AppKit
// gives them: a modifier key's as a change of the modifiers, its device
// flag and the flag it shares with the other side's set while it is held,
// and Caps Lock's as a change of the modifiers as it goes down, macOS
// sending one for each toggle, none as it goes up. A repeat is marked
// isARepeat. A key with ⌘ types its label, which the menu's key equivalents
// read; another types nothing, since the suite makes what a key types apart,
// through Text.
func (d *driver) Key(window platform.Window, key input.Key, modifiers input.Modifiers, pressed, repeat bool) error {
	native, err := d.native(window)
	if err != nil {
		return err
	}
	flags, all := host.Flags(modifiers)
	if !all {
		return errNoNumLock
	}
	code, placed := host.KeyCode(key)
	if !placed {
		return errUnplacedKey
	}
	eventType := appkit.EventKeyUp
	if pressed {
		eventType = appkit.EventKeyDown
	}
	own, either, isModifier := host.ModifierKeyFlags(key)
	switch {
	case key == input.KeyCapsLock:
		eventType = appkit.EventFlagsChanged
	case isModifier && pressed:
		eventType, flags = appkit.EventFlagsChanged, flags|own|either
	case isModifier:
		eventType, flags = appkit.EventFlagsChanged, flags&^either
	}
	madeFlags.plugin, madeFlags.flags = d.plugin, flags
	if key == input.KeyCapsLock && !pressed {
		return nil
	}
	var typed rune
	if flags&appkit.FlagCommand != 0 {
		typed = host.Label(d.plugin, key)
	}
	return appkit.PostKey(native, eventType, code, flags, repeat, typed)
}

// germanLayout is the input source ID of macOS's German keyboard layout.
const germanLayout = "com.apple.keylayout.German"

// errNoGerman is what SwitchLayout answers where macOS has no German layout
// installed.
var errNoGerman = platformtest.Unsupported("this macOS has no German keyboard layout installed")

// layoutSwitch is the switch to German SwitchLayout made, which it takes
// back as it switches back, the zero one while there is none.
var layoutSwitch appkit.LayoutSwitch

// SwitchLayout selects macOS's German layout as the user does from the
// input menu, enabling it for the while where the user has not, or selects
// the input source before again, as its notification tells every
// application, returning once the system told the application of it: the
// system serves the input sources in a process of its own, which tells of a
// change seconds after the call on a busy machine, past the suite's wait,
// and selects another layout where it disables one, or had not enabled it
// yet, while it is selected.
func (*driver) SwitchLayout(_ platform.Window, german bool) error {
	if !german {
		if layoutSwitch == (appkit.LayoutSwitch{}) {
			return nil
		}
		restored := layoutSwitch
		layoutSwitch = appkit.LayoutSwitch{}
		return restored.Restore()
	}
	made, err := appkit.SwitchLayout(germanLayout)
	if errors.Is(err, appkit.ErrNoLayout) {
		return errNoGerman
	}
	if err != nil {
		return err
	}
	layoutSwitch = made
	return nil
}
