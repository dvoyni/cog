package ui

import (
	"math"
	"slices"
	"sort"
)

// line is what the children of a horizontal or vertical element are sized in
// along its main axis, line by line, a grid's columns or rows along theirs, and
// what an element's lines are given their lengths across in. A tree has one,
// which each use fills anew.
//
// It works in float64: in a room of thousands of pixels, float32's sums of a long
// line's fractions are off by more than roundingTolerance, and the line comes out
// a pixel too long.
type line struct {
	items []lineItem
	// sortedLengths is what shrink sorts the items' sizes in, and roundSizes what
	// rounding took off them.
	sortedLengths []float64
}

// addItem adds an item, zero until it is filled, and answers it, good until the
// next is added.
func (line *line) addItem() *lineItem {
	line.items = append(line.items, lineItem{})
	return &line.items[len(line.items)-1]
}

// fit changes the items' sizes so that together they fill room, as far as
// stretching and shrinking can, and makes them whole pixels where scale has
// them whole.
func (line *line) fit(room float64, scale pixelScale) {
	usedRoom := line.sumSizes()
	switch {
	case usedRoom < room:
		line.stretch(room - usedRoom)
	case usedRoom > room:
		line.shrink(room)
	}
	line.roundSizes(scale)
}

// fitStrips changes the sizes of the items, a grid's strips, so that with gap
// between one and the next they fill room, as far as their minimums let them,
// makes them whole pixels where scale has them whole and finds where each starts.
// Room to spare is added by their sizes, in equal shares where none has any, and
// a shortfall is taken from each by its room above its minimum.
func (line *line) fitStrips(room, gap float64, scale pixelScale) {
	room -= gap * float64(len(line.items)-1)
	usedRoom := line.sumSizes()
	switch {
	case usedRoom < room:
		for index := range line.items {
			item := &line.items[index]
			item.weight = item.size
			if usedRoom == 0 {
				item.weight = 1
			}
			item.limit = math.Inf(1)
		}
		line.moveTowardsLimits(room - usedRoom)
	case usedRoom > room:
		line.narrow(usedRoom - room)
	}
	line.roundSizes(scale)
	var offset float64
	for index := range line.items {
		line.items[index].offset = offset
		offset += line.items[index].size + gap
	}
}

// narrow takes shortfall from the items, a grid's strips or an element's lines,
// each by the room it has above its minimum, none below it. A shortfall of zero or
// less takes none.
func (line *line) narrow(shortfall float64) {
	for index := range line.items {
		item := &line.items[index]
		item.weight = item.size - item.minimum
		item.limit = item.minimum
	}
	line.moveTowardsLimits(shortfall)
}

// stretch splits spare room among the items by their stretch weights, none past
// its maximum. A weight of zero or less keeps an item out.
func (line *line) stretch(spareRoom float64) {
	for index := range line.items {
		item := &line.items[index]
		item.weight = item.stretchWeight
		item.limit = item.maximum
	}
	line.moveTowardsLimits(spareRoom)
}

// shrink makes the items, too long together for room, fill it as far as their
// minimums let them: the largest come down until they match the next, and so on.
// Weights split what is taken from equal ones, and a weight of zero or less keeps
// an item out.
func (line *line) shrink(room float64) {
	// ceilings are the sizes the items come down to one after another, the lowest
	// first. Under zero, in front of them, each is at its minimum.
	line.sortedLengths = append(line.sortedLengths[:0], 0)
	for index := range line.items {
		item := &line.items[index]
		if item.canShrink() {
			line.sortedLengths = append(line.sortedLengths, item.size)
		}
	}
	ceilings := line.sortedLengths
	slices.Sort(ceilings)
	// ceilingIndex is that of the lowest under which they are no shorter than room.
	// Under the last they are as they were.
	ceilingIndex := sort.Search(len(ceilings)-1, func(index int) bool { return line.sumSizesUnder(ceilings[index]) >= room })
	ceiling := ceilings[ceilingIndex]
	for index := range line.items {
		item := &line.items[index]
		item.size = item.sizeUnder(ceiling)
	}
	if ceilingIndex == 0 {
		return
	}
	// Those held to the ceiling share what is still to be taken.
	for index := range line.items {
		item := &line.items[index]
		item.weight = 0
		if item.canShrink() && item.size == ceiling {
			item.weight = item.shrinkWeight
			item.limit = max(ceilings[ceilingIndex-1], item.minimum)
		}
	}
	line.moveTowardsLimits(line.sumSizes() - room)
}

// holdSizes keeps the items from being shrunk or narrowed, as what a scroll area holds along an
// axis it scrolls is.
func (line *line) holdSizes() {
	for index := range line.items {
		item := &line.items[index]
		item.minimum = item.size
	}
}

// sumSizes answers how long the items are together.
func (line *line) sumSizes() float64 {
	var sum float64
	for index := range line.items {
		sum += line.items[index].size
	}
	return sum
}

// sumSizesUnder answers how long the items are together where each is held to
// ceiling, as far as it can shrink.
func (line *line) sumSizesUnder(ceiling float64) float64 {
	var sum float64
	for index := range line.items {
		sum += line.items[index].sizeUnder(ceiling)
	}
	return sum
}

// moveTowardsLimits splits amount among the items by their weights, each moving
// its size towards its limit and no further, what one cannot take going to the
// others.
func (line *line) moveTowardsLimits(amount float64) {
	for {
		var totalWeight float64
		for index := range line.items {
			if item := &line.items[index]; item.canMove() {
				totalWeight += item.weight
			}
		}
		if totalWeight == 0 || amount <= 0 {
			return
		}
		sharePerWeight := amount / totalWeight
		// Those whose share reaches past their limit stop there, and the rest is
		// split again among the others.
		reachedLimit := false
		for index := range line.items {
			item := &line.items[index]
			distance := max(item.limit-item.size, item.size-item.limit)
			if item.canMove() && distance <= sharePerWeight*item.weight {
				item.size = item.limit
				amount -= distance
				reachedLimit = true
			}
		}
		if reachedLimit {
			continue
		}
		for index := range line.items {
			item := &line.items[index]
			switch {
			case !item.canMove():
			case item.limit > item.size:
				item.size += sharePerWeight * item.weight
			default:
				item.size -= sharePerWeight * item.weight
			}
		}
		return
	}
}

// roundSizes makes the sizes whole, adding up to what they added up to, rounded
// up: each is rounded down, and the pixels left over go to those that lost the
// most, the earlier first.
func (line *line) roundSizes(scale pixelScale) {
	var lostTotal float64
	for index := range line.items {
		item := &line.items[index]
		wholeSize := scale.roundDown(item.size)
		item.lostFraction = item.size - wholeSize
		item.size = wholeSize
		lostTotal += item.lostFraction
	}
	pixelsLeft := int(math.Ceil(lostTotal - roundingTolerance))
	if pixelsLeft <= 0 {
		return
	}
	line.sortedLengths = line.sortedLengths[:0]
	for index := range line.items {
		line.sortedLengths = append(line.sortedLengths, line.items[index].lostFraction)
	}
	slices.Sort(line.sortedLengths)
	// cutoff is the least an item may have lost and still get a pixel. Those
	// within the tolerance of it count as equal, and the earlier of them win.
	cutoff := line.sortedLengths[len(line.sortedLengths)-pixelsLeft]
	for index := range line.items {
		if item := &line.items[index]; item.lostFraction > cutoff+roundingTolerance {
			item.size++
			pixelsLeft--
		}
	}
	for index := range line.items {
		item := &line.items[index]
		if pixelsLeft > 0 && item.lostFraction >= cutoff-roundingTolerance && item.lostFraction <= cutoff+roundingTolerance {
			item.size++
			pixelsLeft--
		}
	}
}

// lineItem is one child of a line: the length it has, what it is held within
// and the weights it stretches and shrinks by. It is also one of a grid's strips,
// with its size, its minimum and where it starts, or one of the lines of an
// element across its main axis, with its size and its minimum.
type lineItem struct {
	size, minimum, maximum      float64
	stretchWeight, shrinkWeight float64
	// offset is how far into the content box a grid's strip starts.
	offset float64

	// weight and limit are what moveTowardsLimits shares an amount by.
	weight, limit float64
	// lostFraction is what rounding the size down took off it.
	lostFraction float64
}

// canMove is whether moveTowardsLimits still has somewhere to take the item.
func (item *lineItem) canMove() bool {
	return item.weight > 0 && item.size != item.limit
}

// canShrink is whether the item has a weight to shrink by and room above its
// minimum.
func (item *lineItem) canShrink() bool {
	return item.shrinkWeight > 0 && item.size > item.minimum
}

// sizeUnder answers the item's size held to ceiling, as far as it can shrink.
func (item *lineItem) sizeUnder(ceiling float64) float64 {
	if !item.canShrink() || item.size <= ceiling {
		return item.size
	}
	return max(ceiling, item.minimum)
}
