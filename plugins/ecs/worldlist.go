package ecs

import (
	"fmt"
	"slices"
	"strings"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// worldList is the ECS's list of the worlds registered in its kernel, in
// registration order, in which an agent's capabilities find the world a call
// names. RegisterWorld adds to it during Init, and it no longer changes once
// the kernel is spawned, so a capability's body reads it from any goroutine.
type worldList struct {
	entries []worldEntry
}

// add adds entry to the list.
func (l *worldList) add(entry worldEntry) {
	l.entries = append(l.entries, entry)
}

// find answers the world name names: the one whose type's short name or
// qualified name it is, or, when name is empty, the only world. No world, a
// name no world has, an empty name among several worlds, and a short name two
// world types share are refused as Unavailable, naming the worlds an agent
// may give instead.
func (l *worldList) find(name string) (worldEntry, error) {
	if len(l.entries) == 0 {
		return worldEntry{}, capability.Unavailable{Reason: "the game has registered no ecs world"}
	}
	if name == "" {
		if len(l.entries) > 1 {
			return worldEntry{}, capability.Unavailable{Reason: fmt.Sprintf("the game has %d worlds: give world as one of %s", len(l.entries), l.listNames())}
		}
		return l.entries[0], nil
	}
	var matches []worldEntry
	for _, entry := range l.entries {
		if entry.name == name || entry.qualifiedName == name {
			matches = append(matches, entry)
		}
	}
	switch len(matches) {
	case 0:
		return worldEntry{}, capability.Unavailable{Reason: fmt.Sprintf("no world is named %q; the worlds are %s", name, l.listNames())}
	case 1:
		return matches[0], nil
	}
	qualifiedNames := make([]string, len(matches))
	for i, match := range matches {
		qualifiedNames[i] = match.qualifiedName
	}
	slices.Sort(qualifiedNames)
	return worldEntry{}, capability.Unavailable{Reason: fmt.Sprintf("%d worlds are named %q: give world as one of %s", len(matches), name, strings.Join(qualifiedNames, ", "))}
}

// listNames answers the short name of every world, sorted, each once, joined
// for a refusal.
func (l *worldList) listNames() string {
	names := make([]string, len(l.entries))
	for i, entry := range l.entries {
		names[i] = entry.name
	}
	slices.Sort(names)
	return strings.Join(slices.Compact(names), ", ")
}
