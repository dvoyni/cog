package x11

import (
	"encoding/binary"
	"testing"
)

// makeSettings answers the value of an _XSETTINGS_SETTINGS property in
// order holding a string, a colour and then each of integers, in order, as
// a settings daemon writes it.
func makeSettings(order binary.AppendByteOrder, integers ...struct {
	name  string
	value int32
}) []byte {
	settings := []byte{0, 0, 0, 0}
	if order == binary.BigEndian {
		settings[0] = xsettingsMSBFirstOrder
	}
	settings = order.AppendUint32(settings, 7) // the serial
	settings = order.AppendUint32(settings, uint32(2+len(integers)))
	setting := func(kind uint8, name string) {
		settings = append(settings, kind, 0)
		settings = order.AppendUint16(settings, uint16(len(name)))
		settings = append(settings, name...)
		settings = append(settings, make([]byte, padding(len(name)))...)
		settings = order.AppendUint32(settings, 3) // the serial of its last change
	}
	setting(xsettingsString, "Net/ThemeName")
	settings = order.AppendUint32(settings, 7)
	settings = append(settings, "Adwaita\x00"...) // padded to 4 bytes
	setting(xsettingsColor, "Gtk/Color")
	settings = append(settings, make([]byte, xsettingsColorSize)...)
	for _, integer := range integers {
		setting(xsettingsInteger, integer.name)
		settings = order.AppendUint32(settings, uint32(integer.value))
	}
	return settings
}

// TestAnXSettingsIntegerIsReadPastOtherKindsInEitherOrder reads integers
// from settings that hold a string and a colour before them, in either
// byte order: each is found by its name, allocating nothing, as the pump
// reads them, and a name the settings lack, or settings cut short, give
// none.
func TestAnXSettingsIntegerIsReadPastOtherKindsInEitherOrder(t *testing.T) {
	type integer = struct {
		name  string
		value int32
	}
	for _, order := range []binary.AppendByteOrder{binary.LittleEndian, binary.BigEndian} {
		settings := makeSettings(order, integer{"Xft/DPI", 147456}, integer{"Gdk/WindowScalingFactor", 2})
		for _, want := range []integer{{"Xft/DPI", 147456}, {"Gdk/WindowScalingFactor", 2}} {
			if got, ok := SettingsInteger(settings, want.name); !ok || got != want.value {
				t.Errorf("in %v, %s read %d, found %v, want %d", order, want.name, got, ok, want.value)
			}
		}
		if got, ok := SettingsInteger(settings, "Xft/Hinting"); ok {
			t.Errorf("in %v, a setting the settings lack read %d, want none", order, got)
		}
		if got, ok := SettingsInteger(settings[:len(settings)-2], "Gdk/WindowScalingFactor"); ok {
			t.Errorf("in %v, settings cut short read %d, want none", order, got)
		}
		if allocations := testing.AllocsPerRun(20, func() { SettingsInteger(settings, "Gdk/WindowScalingFactor") }); allocations != 0 {
			t.Errorf("in %v, reading a setting allocated %v times, want none", order, allocations)
		}
	}
}

// TestAResourceIntegerIsReadFromTheDatabasesLine reads Xft.dpi from a
// resource database as xrdb writes it: its digits, wherever its line is,
// allocating nothing, as the pump reads it, and none for a resource it
// lacks, one whose name only starts the same, or one with no digits.
func TestAResourceIntegerIsReadFromTheDatabasesLine(t *testing.T) {
	database := []byte("Xcursor.theme:\tAdwaita\nXft.dpiScale:\t3\n  Xft.dpi :\t144\nXft.hinting:\ttrue")
	if got, ok := ResourceInteger(database, "Xft.dpi"); !ok || got != 144 {
		t.Errorf("Xft.dpi read %d, found %v, want 144", got, ok)
	}
	for _, name := range []string{"Xft.antialias", "Xft.hinting", "Xcursor"} {
		if got, ok := ResourceInteger(database, name); ok {
			t.Errorf("%s read %d, want none", name, got)
		}
	}
	if allocations := testing.AllocsPerRun(20, func() { ResourceInteger(database, "Xft.dpi") }); allocations != 0 {
		t.Errorf("reading a resource allocated %v times, want none", allocations)
	}
}

// TestAResourceTextIsReadFromTheDatabasesLine reads Xcursor.theme from a
// resource database as xrdb writes it: its text with no space around it,
// and none for a resource it lacks or one whose name only starts the same.
func TestAResourceTextIsReadFromTheDatabasesLine(t *testing.T) {
	database := []byte("Xcursor.themeName:\tother\n Xcursor.theme :\tAdwaita Dark \nXft.dpi:\t144")
	if got, ok := ResourceText(database, "Xcursor.theme"); !ok || string(got) != "Adwaita Dark" {
		t.Errorf("Xcursor.theme read %q, found %v, want Adwaita Dark", got, ok)
	}
	if got, ok := ResourceText(database, "Xcursor.size"); ok {
		t.Errorf("Xcursor.size read %q, want none", got)
	}
}
