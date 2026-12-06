package sdl3_test

import "github.com/ebitengine/purego/objc"

// isMetalLayer answers whether the Objective-C object at object is a
// CAMetalLayer.
func isMetalLayer(object uintptr) bool {
	return objc.Send[bool](objc.ID(object), objc.RegisterName("isKindOfClass:"), objc.GetClass("CAMetalLayer"))
}
