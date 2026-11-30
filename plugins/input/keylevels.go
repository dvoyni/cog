package input

// keyLevels is which keys are held, and which went down and up during the last
// run: the keyboard's and mouse's together, or one gamepad's.
type keyLevels struct {
	held     keySet
	pressed  keySet
	released keySet
}

// clearEdges forgets the edges of the run before, as a run starts.
func (l *keyLevels) clearEdges() {
	l.pressed = keySet{}
	l.released = keySet{}
}

// press marks key held, and just pressed if it was not held.
func (l *keyLevels) press(key Key) {
	if !l.held.has(key) {
		l.pressed.add(key)
	}
	l.held.add(key)
}

// release marks key not held, and just released.
func (l *keyLevels) release(key Key) {
	l.held.remove(key)
	l.released.add(key)
}

// keySet is a set of Keys, a bit each.
type keySet [(keyCount + 63) / 64]uint64

// has answers whether key is in the set; a value past the last Key never is.
func (set *keySet) has(key Key) bool {
	return key.isValid() && set[key/64]&(1<<(key%64)) != 0
}

// add puts key in the set.
func (set *keySet) add(key Key) { set[key/64] |= 1 << (key % 64) }

// remove takes key out of the set.
func (set *keySet) remove(key Key) { set[key/64] &^= 1 << (key % 64) }
