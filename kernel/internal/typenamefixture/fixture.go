// Package typenamefixture holds the types kernel.TypeName's table test names:
// named types declared in a package whose import path has an internal
// segment, the shape of every plugin's internal packages. Its path is
// github.com/dvoyni/cog/kernel/internal/typenamefixture, so each of its types
// is named under kernel, the segment before internal. It declares nothing
// else.
package typenamefixture

// Font is a plain named type declared in an internal package.
type Font struct{}

// Frame is a second one, so a composite can hold two different internal
// types.
type Frame struct{}

// Box is a generic declared in an internal package, so a type argument and
// the type it instantiates can both need the rule.
type Box[T any] struct{}
