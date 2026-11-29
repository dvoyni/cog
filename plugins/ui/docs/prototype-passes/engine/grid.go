package engine

import "math"

// track is a grid's column or row, or a wrapping vertical's column.
type track struct {
	size, floor, offset float32
	fraction            float32
}

// gridContent is pass 1 on a grid: it picks a shape and sums its columns.
func (t *Tree[I, M, D, T]) gridContent(e *Element[I, M, D, T], fixed [2]float32) (width, floor, unwrapped float32) {
	count, widest, tallest, widestFloor := t.cells(e)
	pixelWidth := float32(unknown)
	if l := e.size[X].pixels; l.set {
		pixelWidth = t.pixels(l.number)
	} else if l := e.maximum[X].pixels; l.set {
		pixelWidth = t.pixels(l.number)
	}
	if pixelWidth >= 0 {
		pixelWidth = max(pixelWidth-t.padding(e, X, unknown), 0)
	}
	gapX, gapY := t.gapOf(e, X, fixed[X]), t.gapOf(e, Y, fixed[Y])
	t.shape(e, count, widest, tallest, pixelWidth, t.pixelHeight(e), gapX, gapY)

	t.columnTracks(e, fixed[X])
	columnGaps := gapX * float32(max(len(t.tracks)-1, 0))
	for i := range t.tracks {
		width += t.tracks[i].size
		floor += t.tracks[i].floor
	}
	width += columnGaps
	floor += columnGaps
	if e.columns == 0 && e.rows == 0 {
		floor = widestFloor
	}

	rows := e.found.gridRows
	t.tracks = t.tracks[:0]
	for range rows {
		t.tracks = append(t.tracks, track{})
	}
	index := 0
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		_, row := cell(e, index)
		t.tracks[row].size = max(t.tracks[row].size, c.found.unwrapped)
		index++
	}
	for i := range t.tracks {
		unwrapped += t.tracks[i].size
	}
	return width, floor, unwrapped + gapY*float32(max(rows-1, 0))
}

func (t *Tree[I, M, D, T]) cells(e *Element[I, M, D, T]) (count int, widest, tallest, widestFloor float32) {
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		minimum, _ := t.limits(c, X, unknown, c.found.fixed[X])
		widest = max(widest, c.found.exact[X])
		tallest = max(tallest, c.found.unwrapped)
		widestFloor = max(widestFloor, minimum)
		count++
	}
	return count, widest, tallest, widestFloor
}

func (t *Tree[I, M, D, T]) pixelHeight(e *Element[I, M, D, T]) float32 {
	if l := e.size[Y].pixels; l.set {
		return max(t.pixels(l.number)-t.padding(e, Y, unknown), 0)
	}
	return unknown
}

// shape picks columns and rows, going by the content sizes set in pixels.
func (t *Tree[I, M, D, T]) shape(e *Element[I, M, D, T], count int, widest, tallest, width, height, gapX, gapY float32) {
	columns, rows, columnMajor := e.columns, e.rows, false
	fits := func(room, side, gap float32) int {
		if side+gap <= 0 {
			return 1
		}
		return max(int((room+gap)/(side+gap)), 1)
	}
	switch {
	case columns > 0 && rows > 0:
	case columns > 0:
		rows = divideUp(count, columns)
	case rows > 0:
		columns, columnMajor = divideUp(count, rows), true
	case width >= 0 && height >= 0:
		columns = bestColumns(count, width, height, widest, tallest)
		rows = divideUp(count, columns)
	case width >= 0:
		columns = min(fits(width, widest, gapX), max(count, 1))
		rows = divideUp(count, columns)
	case height >= 0:
		rows = min(fits(height, tallest, gapY), max(count, 1))
		columns, columnMajor = divideUp(count, rows), true
	default:
		columns = max(int(math.Ceil(math.Sqrt(float64(count)))), 1)
		rows = divideUp(count, columns)
	}
	e.found.gridColumns = max(columns, 1)
	e.found.gridRows = max(rows, 1)
	e.found.columnMajor = columnMajor
}

func cell[I comparable, M, D, T any](e *Element[I, M, D, T], index int) (column, row int) {
	if e.found.columnMajor {
		return index / e.found.gridRows, index % e.found.gridRows
	}
	return index % e.found.gridColumns, index / e.found.gridColumns
}

func (t *Tree[I, M, D, T]) columnTracks(e *Element[I, M, D, T], containing float32) {
	t.tracks = t.tracks[:0]
	for range e.found.gridColumns {
		t.tracks = append(t.tracks, track{})
	}
	index := 0
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		column, _ := cell(e, index)
		minimum, _ := t.limits(c, X, containing, c.found.fixed[X])
		t.tracks[column].size = max(t.tracks[column].size, c.found.exact[X])
		t.tracks[column].floor = max(t.tracks[column].floor, minimum)
		index++
	}
}

func (t *Tree[I, M, D, T]) rowTracks(e *Element[I, M, D, T], containing float32) {
	t.tracks = t.tracks[:0]
	for range e.found.gridRows {
		t.tracks = append(t.tracks, track{})
	}
	index := 0
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		_, row := cell(e, index)
		minimum, _ := t.limits(c, Y, containing, c.found.fixed[Y])
		t.tracks[row].size = max(t.tracks[row].size, c.found.exact[Y])
		t.tracks[row].floor = max(t.tracks[row].floor, minimum)
		index++
	}
}

// fitTracks narrows tracks by their room above minimum, or grows them by their
// content.
func (t *Tree[I, M, D, T]) fitTracks(available float32, grows bool) {
	var total, room float32
	for i := range t.tracks {
		total += t.tracks[i].size
		room += t.tracks[i].size - t.tracks[i].floor
	}
	switch {
	case total > available && room > 0:
		take := min(total-available, room)
		for i := range t.tracks {
			t.tracks[i].size -= take * (t.tracks[i].size - t.tracks[i].floor) / room
		}
	case grows && available > total:
		extra := available - total
		for i := range t.tracks {
			if total > 0 {
				t.tracks[i].size += extra * t.tracks[i].size / total
			} else {
				t.tracks[i].size += extra / float32(len(t.tracks))
			}
		}
	}
}

// placeTracks makes the tracks whole pixels, as round does a line, and
// offsets them.
func (t *Tree[I, M, D, T]) placeTracks(gap float32) {
	if !t.FloatingPointPosition {
		var total, floors float32
		for i := range t.tracks {
			total += t.tracks[i].size
			whole := t.down(t.tracks[i].size)
			t.tracks[i].fraction = t.tracks[i].size - whole
			t.tracks[i].size = whole
			floors += whole
		}
		for left := int(t.up(total) - floors); left > 0; left-- {
			most := 0
			for i := range t.tracks {
				if t.tracks[i].fraction > t.tracks[most].fraction+0.001 {
					most = i
				}
			}
			t.tracks[most].size++
			t.tracks[most].fraction = -1
		}
	}
	var offset float32
	for i := range t.tracks {
		t.tracks[i].offset = offset
		offset += t.tracks[i].size + gap
	}
}

// gridWidths is pass 2 on a grid: a width other than the one it asked for
// makes an unshaped grid pick again, then the columns are fitted.
func (t *Tree[I, M, D, T]) gridWidths(e *Element[I, M, D, T], left, content float32) {
	gap := t.gapOf(e, X, content)
	if e.columns == 0 && e.rows == 0 && math.Abs(float64(e.found.size[X]-e.found.exact[X])) > 0.5 {
		count, widest, tallest, _ := t.cells(e)
		t.shape(e, count, widest, tallest, content, t.pixelHeight(e), gap, t.gapOf(e, Y, unknown))
	}
	t.columnTracks(e, content)
	t.fitTracks(content-gap*float32(max(len(t.tracks)-1, 0)), true)
	t.placeTracks(gap)
	index := 0
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		column, _ := cell(e, index)
		room := t.tracks[column]
		alignment := c.alignmentIn(e, X)
		size := t.across(c, X, room.size, room.size, alignment)
		c.found.size[X] = size
		c.found.position[X] = left + room.offset + t.offset(alignment, room.size-size)
		index++
	}
}

// gridHeights is pass 3 on a grid.
func (t *Tree[I, M, D, T]) gridHeights(e *Element[I, M, D, T], top, content float32) {
	gap := t.gapOf(e, Y, content)
	t.rowTracks(e, content)
	t.fitTracks(content-gap*float32(max(len(t.tracks)-1, 0)), true)
	t.placeTracks(gap)
	index := 0
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		_, row := cell(e, index)
		room := t.tracks[row]
		alignment := c.alignmentIn(e, Y)
		size := t.across(c, Y, room.size, room.size, alignment)
		c.found.size[Y] = size
		c.found.position[Y] = top + room.offset + t.offset(alignment, room.size-size)
		index++
	}
}

func bestColumns(count int, width, height, childWidth, childHeight float32) int {
	if width <= 0 || height <= 0 || childWidth <= 0 || childHeight <= 0 {
		return max(int(math.Ceil(math.Sqrt(float64(count)))), 1)
	}
	center := int(math.Round(math.Sqrt(float64(count) * float64(width) * float64(childHeight) / (float64(height) * float64(childWidth)))))
	best, bestScore := max(min(center, count), 1), math.Inf(1)
	for candidate := center - 2; candidate <= center+2; candidate++ {
		columns := max(min(candidate, count), 1)
		rows := divideUp(count, columns)
		cellRatio := float64(width/float32(columns)) / float64(height/float32(rows))
		if score := math.Abs(math.Log(cellRatio / float64(childWidth/childHeight))); score < bestScore {
			best, bestScore = columns, score
		}
	}
	return best
}

func divideUp(value, divisor int) int {
	if value <= 0 {
		return 1
	}
	return 1 + (value-1)/divisor
}
