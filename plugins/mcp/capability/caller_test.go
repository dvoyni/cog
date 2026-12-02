package capability_test

import (
	"fmt"
	"strings"
	"testing"
)

// Calling a capability that is not bound, or with the wrong types, is the
// test's mistake, and panics, naming the capability.
func TestACallerPanicsOnACapabilityItCannotCall(t *testing.T) {
	h, caller := spawnCaller(t)
	for _, test := range []struct {
		name string
		call func()
		want string
	}{
		{"absent", func() { caller.Call[emptyMessage](h.kernel, providerName, "absent", emptyMessage{}) }, `"absent"`},
		{"another plugin's", func() { caller.Call[itemsResponse](h.kernel, "test", "items", itemsRequest{}) }, `"items"`},
		{"of other types", func() { caller.Call[emptyMessage](h.kernel, providerName, "items", emptyMessage{}) }, `"items"`},
	} {
		t.Run(test.name, func(t *testing.T) {
			defer func() {
				recovered := recover()
				if recovered == nil || !strings.Contains(fmt.Sprint(recovered), test.want) {
					t.Errorf("the call panicked with %v, want a panic naming %s", recovered, test.want)
				}
			}()
			test.call()
		})
	}
}
