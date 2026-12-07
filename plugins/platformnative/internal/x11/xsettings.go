package x11

import "encoding/binary"

// The kinds of an XSETTINGS setting; the sizes of the settings' parts: the
// header, to the first setting, and a setting's, to its name and past it to
// its value; and the order their first byte names for the most significant
// byte first.
const (
	xsettingsInteger       = 0
	xsettingsString        = 1
	xsettingsColor         = 2
	xsettingsHeaderSize    = 12
	xsettingsNameAt        = 4
	xsettingsSerialSize    = 4
	xsettingsColorSize     = 8
	xsettingsMSBFirstOrder = 1
)

// SettingsInteger answers the integer setting named name in settings, the
// value of the _XSETTINGS_SETTINGS property the owner of the XSETTINGS
// selection holds, and false where settings hold no integer of that name or
// are cut short.
func SettingsInteger(settings []byte, name string) (int32, bool) {
	if len(settings) < xsettingsHeaderSize {
		return 0, false
	}
	var order binary.ByteOrder = binary.LittleEndian
	if settings[0] == xsettingsMSBFirstOrder {
		order = binary.BigEndian
	}
	count := order.Uint32(settings[8:])
	for at := xsettingsHeaderSize; count > 0; count-- {
		if len(settings) < at+xsettingsNameAt {
			return 0, false
		}
		kind := settings[at]
		nameLength := int(order.Uint16(settings[at+2:]))
		nameEnd := at + xsettingsNameAt + nameLength
		value := nameEnd + padding(nameLength) + xsettingsSerialSize
		if len(settings) < value+4 {
			return 0, false
		}
		switch kind {
		case xsettingsInteger:
			if string(settings[at+xsettingsNameAt:nameEnd]) == name {
				return int32(order.Uint32(settings[value:])), true
			}
			at = value + 4
		case xsettingsString:
			length := int(order.Uint32(settings[value:]))
			at = value + 4 + length + padding(length)
		case xsettingsColor:
			at = value + xsettingsColorSize
		default:
			return 0, false
		}
	}
	return 0, false
}
