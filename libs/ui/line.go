package ui

import (
	"math"
	"slices"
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
	// lostFractions is what roundSizes ranks the items in.
	lostFractions []float64
}

// fit changes the items' sizes so that together they fill room, as far as
// stretching and shrinking can, and makes them whole pixels where scale has
// them whole.
func (line *line) fit(room float64, scale pixelScale) {
	var usedRoom float64
	for _, item := range line.items {
		usedRoom += item.size
	}
	switch {
	case usedRoom < room:
		line.stretch(room - usedRoom)
	case usedRoom > room:
		line.shrink(usedRoom - room)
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
	var usedRoom float64
	for _, item := range line.items {
		usedRoom += item.size
	}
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

// shrink takes shortfall from the items, the largest first until it matches the
// next, and so on, none below its minimum. Weights split what is taken from
// equal ones, and a weight of zero or less keeps an item out.
func (line *line) shrink(shortfall float64) {
	for shortfall > 0 {
		var largestSize, nextSize float64
		for _, item := range line.items {
			switch {
			case item.shrinkWeight <= 0 || item.size <= item.minimum:
			case item.size > largestSize:
				nextSize = largestSize
				largestSize = item.size
			case item.size < largestSize:
				nextSize = max(nextSize, item.size)
			}
		}
		if largestSize == 0 {
			return
		}
		// excess is what the largest give in coming down to the next size, or
		// to their minimums.
		var excess float64
		for index := range line.items {
			item := &line.items[index]
			item.weight = 0
			if item.shrinkWeight > 0 && item.size > item.minimum && item.size == largestSize {
				item.weight = item.shrinkWeight
				item.limit = max(nextSize, item.minimum)
				excess += item.size - item.limit
			}
		}
		if shortfall < excess {
			line.moveTowardsLimits(shortfall)
			return
		}
		// All of it is taken. Setting the sizes, rather than sharing excess out,
		// leaves the equal ones exactly equal.
		for index := range line.items {
			if item := &line.items[index]; item.weight > 0 {
				item.size = item.limit
			}
		}
		shortfall -= excess
	}
}

// moveTowardsLimits splits amount among the items by their weights, each moving
// its size towards its limit and no further, what one cannot take going to the
// others.
func (line *line) moveTowardsLimits(amount float64) {
	for {
		var totalWeight float64
		for _, item := range line.items {
			if item.canMove() {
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
	line.lostFractions = line.lostFractions[:0]
	for _, item := range line.items {
		line.lostFractions = append(line.lostFractions, item.lostFraction)
	}
	slices.Sort(line.lostFractions)
	// cutoff is the least an item may have lost and still get a pixel. Those
	// within the tolerance of it count as equal, and the earlier of them win.
	cutoff := line.lostFractions[len(line.lostFractions)-pixelsLeft]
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
func (item lineItem) canMove() bool {
	return item.weight > 0 && item.size != item.limit
}
