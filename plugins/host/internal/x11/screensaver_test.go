package x11

import (
	"bytes"
	"testing"
)

func TestTheScreenSaverIsResetAndSuspendedWhereTheServerHasMITScreenSaver11(t *testing.T) {
	c, transport := started()
	c.extensions.ScreenSaver = Extension{Present: true, Opcode: 144, Major: 1, Minor: 1}
	for _, err := range []error{c.ResetScreenSaver(), c.SuspendScreenSaver(true), c.SuspendScreenSaver(false)} {
		if err != nil {
			t.Fatal(err)
		}
	}
	written := requestsWritten(t, c, transport)
	want := [][]byte{
		{opcodeForceScreenSaver, 0, 1, 0},
		{144, screenSaverSuspend, 2, 0, 1, 0, 0, 0},
		{144, screenSaverSuspend, 2, 0, 0, 0, 0, 0},
	}
	if len(written) != len(want) {
		t.Fatalf("wrote %v, want %v", written, want)
	}
	for i := range want {
		if !bytes.Equal(written[i], want[i]) {
			t.Errorf("request %d = %v, want %v", i, written[i], want[i])
		}
	}
}

func TestNoSuspendIsSentWithoutMITScreenSaver11(t *testing.T) {
	for _, extension := range []Extension{{}, {Present: true, Opcode: 144, Major: 1, Minor: 0}} {
		c, transport := started()
		c.extensions.ScreenSaver = extension
		if err := c.SuspendScreenSaver(true); err != nil {
			t.Fatal(err)
		}
		if written := requestsWritten(t, c, transport); len(written) != 0 {
			t.Errorf("with MIT-SCREEN-SAVER %+v, Suspend wrote %v, want nothing", extension, written)
		}
	}
}
