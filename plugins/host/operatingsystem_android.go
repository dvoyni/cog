//go:build amd64 || arm64

package host

/*
#include <stdlib.h>
#include <sys/system_properties.h>
*/
import "C"

import (
	"unsafe"

	"github.com/dvoyni/cog/plugins/platform"
)

// operatingSystemName is the name the plugin answers on Android.
const operatingSystemName = platform.OperatingSystemAndroid

// makeOperatingSystem answers Android's release, as 15, and the device's
// model and maker, as moto g06 and motorola, from the system properties
// ro.build.version.release, ro.product.model and ro.product.manufacturer,
// which Java's Build.VERSION.RELEASE, Build.MODEL and Build.MANUFACTURER
// read too, each "" where it is not set.
func makeOperatingSystem() operatingSystem {
	return operatingSystem{
		version:            readSystemProperty("ro.build.version.release"),
		deviceModel:        readSystemProperty("ro.product.model"),
		deviceManufacturer: readSystemProperty("ro.product.manufacturer"),
	}
}

// readSystemProperty answers the system property name's value, "" where it
// is not set.
func readSystemProperty(name string) string {
	propertyName := C.CString(name)
	defer C.free(unsafe.Pointer(propertyName))
	var value [C.PROP_VALUE_MAX]C.char
	length := C.__system_property_get(propertyName, &value[0])
	return C.GoStringN(&value[0], length)
}
