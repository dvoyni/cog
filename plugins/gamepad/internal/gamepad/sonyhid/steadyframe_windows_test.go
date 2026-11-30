// Added for cog: this file is not the vendored code's.

package sonyhid

import (
	"encoding/binary"
	"fmt"
	"os"
	"runtime"
	"testing"

	"golang.org/x/sys/windows"
)

// openPipe opens a pipe, the one end for the test to write reports into and the
// other to be read as a HID device is.
func openPipe(t *testing.T) (written, read windows.Handle) {
	t.Helper()
	name, err := windows.UTF16PtrFromString(fmt.Sprintf(`\\.\pipe\cog.gamepad.%d.%s`, os.Getpid(), t.Name()))
	if err != nil {
		t.Fatal(err)
	}
	const bufferSize = 4096
	written, err = windows.CreateNamedPipe(name, windows.PIPE_ACCESS_OUTBOUND, windows.PIPE_TYPE_BYTE, 1, bufferSize, bufferSize, 0, nil)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = windows.CloseHandle(written) })
	read, err = windows.CreateFile(name, windows.GENERIC_READ, 0, nil, windows.OPEN_EXISTING, windows.FILE_FLAG_OVERLAPPED, 0)
	if err != nil {
		t.Fatal(err)
	}
	return written, read
}

// A frame of a Sony gamepad's HID device allocates nothing, the device's end a
// pipe's: neither one in which reports arrive nor one in which none does.
func TestSteadyFrameAllocatesNothing(t *testing.T) {
	for _, played := range []struct {
		name      string
		model     model
		bluetooth bool
		reportID  byte
		leftX     int
	}{
		{"DualShock4USB", modelDualShock4, false, 0x01, 1},
		{"DualShock4Bluetooth", modelDualShock4, true, 0x11, 3},
		{"DualSenseUSB", modelDualSense, false, 0x01, 1},
		{"DualSenseBluetooth", modelDualSense, true, 0x31, 2},
	} {
		t.Run(played.name, func(t *testing.T) {
			// A read ends on the thread that began it.
			runtime.LockOSThread()
			defer runtime.UnlockOSThread()

			written, read := openPipe(t)
			report := make([]byte, inputReportSize(played.model, played.bluetooth))
			report[0] = played.reportID
			if played.bluetooth {
				// What marks a DualShock 4's report as one of its state.
				report[1] = 0x80
			}
			device := &Device{
				handle: read,
				model:  played.model,
				bt:     played.bluetooth,
				rbuf:   make([]byte, len(report)),
			}
			t.Cleanup(device.Close)
			var err error
			if device.rov.HEvent, err = windows.CreateEvent(nil, 1, 0, nil); err != nil {
				t.Fatal(err)
			}

			update := func() {
				if !device.UpdateInput() {
					t.Fatal("the device was lost")
				}
				device.Update()
			}
			if got := testing.AllocsPerRun(100, update); got != 0 {
				t.Errorf("a frame with no report allocates %v times, want none", got)
			}
			if !device.rpending {
				t.Fatal("no read waits for a report")
			}
			moved := byte(0)
			var writtenCount uint32
			if got := testing.AllocsPerRun(100, func() {
				moved++
				report[played.leftX] = moved
				if played.bluetooth {
					binary.LittleEndian.PutUint32(report[len(report)-4:], btCRC(btInputHeader, report[:len(report)-4]))
				}
				if err := windows.WriteFile(written, report, &writtenCount, nil); err != nil {
					t.Fatal(err)
				}
				update()
				if device.Input().LX != moved {
					t.Fatalf("the left stick is at %d, want %d", device.Input().LX, moved)
				}
			}); got != 0 {
				t.Errorf("a frame with a report allocates %v times, want none", got)
			}
		})
	}
}
