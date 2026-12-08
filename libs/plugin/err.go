package plugin

import "errors"

// errNoPlugin is the error Library, Resource and Program answer for a nil
// plugin.
var errNoPlugin = errors.New("plugin: no plugin given")
