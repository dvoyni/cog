package xkb

//go:generate go run ./testdata/compose/keysymnames

// ComposeTable is a Compose table: the sequences of keysyms of the Compose
// files, Compose(5), each with the text and the keysym it composes. It is read
// as libxkbcommon reads one, into the same ternary search tree, so a sequence
// fed to a ComposeState composes what libxkbcommon's xkb_compose_state would.
// A table is read once and only read after, so states on several threads may
// share it.
type ComposeTable struct {
	// nodes are the tree's, nodes[0] a leaf standing for no sequence and
	// nodes[1], where there is one, its root.
	nodes []composeNode
	// text holds every composed text, which a leaf slices.
	text string
}

// composeNode is a node of the ternary search tree: the keysym it matches, the
// nodes of smaller and larger keysyms beside it, and either the node of the
// keysym after it or, for a leaf, what its sequence composes.
type composeNode struct {
	keysym uint32
	lokid  uint32
	hikid  uint32
	// eqkid is an inner node's next node, 0 for a leaf.
	eqkid uint32
	// result is a leaf's keysym, 0 when its line gave none.
	result uint32
	// textStart and textEnd slice a leaf's text out of ComposeTable.text.
	textStart uint32
	textEnd   uint32
	leaf      bool
	// hasText is set for a leaf whose line gave a string, even an empty one.
	hasText bool
}

// ComposeStatus is where a ComposeState is in a sequence, libxkbcommon's
// enum xkb_compose_status.
type ComposeStatus uint8

const (
	// ComposeNothing: no sequence is in progress. The key fed last composes
	// nothing and keeps its own text.
	ComposeNothing ComposeStatus = iota
	// ComposeComposing: a sequence is in progress. The key fed last is part of
	// it, and its own text is dropped.
	ComposeComposing
	// ComposeComposed: the key fed last ended a sequence, whose text and keysym
	// replace the key's own.
	ComposeComposed
	// ComposeCancelled: the key fed last matched no sequence in progress and
	// ended it. The key's own text is dropped with the sequence.
	ComposeCancelled
)

// ComposeState is a Compose sequence in progress over a ComposeTable, fed key
// by key. Its zero value, and a state over a nil table, compose nothing. A
// feed allocates nothing.
type ComposeState struct {
	table *ComposeTable
	// previous and current are the nodes before and after the last feed, which
	// is all Status needs, as libxkbcommon keeps them.
	previous uint32
	current  uint32
}

// NewComposeState returns a state at the start of a sequence over table.
func NewComposeState(table *ComposeTable) ComposeState {
	return ComposeState{table: table}
}

// Feed takes the keysym of a key pressed, as libxkbcommon's
// xkb_compose_state_feed does. A modifier's keysym is passed over, so that a
// Shift in the middle of a sequence does not end it, and Feed reports false;
// any other keysym moves the sequence on, and Feed reports true. A keysym fed
// after a sequence composed or was cancelled starts a new one.
func (s *ComposeState) Feed(keysym uint32) bool {
	if composeKeysymIsModifier(keysym) {
		return false
	}
	if s.table == nil {
		return true
	}
	nodes := s.table.nodes
	next := nodes[s.current].eqkid
	if nodes[s.current].leaf {
		next = 1
		if len(nodes) == 1 {
			next = 0
		}
	}
	for next != 0 {
		node := &nodes[next]
		if keysym < node.keysym {
			next = node.lokid
		} else if keysym > node.keysym {
			next = node.hikid
		} else {
			break
		}
	}
	s.previous, s.current = s.current, next
	return true
}

// Reset ends the sequence in progress, as libxkbcommon's
// xkb_compose_state_reset does: on a layout or keymap change, and when focus
// leaves.
func (s *ComposeState) Reset() {
	s.previous, s.current = 0, 0
}

// Status answers where the sequence is after the last feed.
func (s *ComposeState) Status() ComposeStatus {
	if s.table == nil {
		return ComposeNothing
	}
	nodes := s.table.nodes
	switch {
	case s.current == 0 && !nodes[s.previous].leaf:
		return ComposeCancelled
	case s.current == 0:
		return ComposeNothing
	case !nodes[s.current].leaf:
		return ComposeComposing
	}
	return ComposeComposed
}

// Text answers the text the sequence composed, with Status at
// ComposeComposed, and "" otherwise. It slices the table's text, so it
// allocates nothing. A line that gave a keysym and no string composes no text
// here: libxkbcommon's xkb_compose_state_get_utf8 answers the keysym's
// character in its place, which is the caller's to look up.
func (s *ComposeState) Text() string {
	// An inner node's text is empty, as are its keysym and hasText.
	if s.table == nil {
		return ""
	}
	node := &s.table.nodes[s.current]
	return s.table.text[node.textStart:node.textEnd]
}

// HasText reports whether the sequence that composed gave a string, even an
// empty one, so that a caller can tell a line with no string, whose keysym
// stands for its text, from one with an empty string.
func (s *ComposeState) HasText() bool {
	return s.table != nil && s.table.nodes[s.current].hasText
}

// Keysym answers the keysym the sequence composed, with Status at
// ComposeComposed, and 0, NoSymbol, otherwise or where its line gave none.
func (s *ComposeState) Keysym() uint32 {
	if s.table == nil {
		return 0
	}
	return s.table.nodes[s.current].result
}
