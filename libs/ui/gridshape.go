package ui

// gridShape is how many columns and rows a grid has, and which way its children
// fill them.
type gridShape struct {
	// trackCount is the count of columns at axisX and of rows at axisY.
	trackCount [2]int
	// fillAxis is the axis along which one child lies next after another: X
	// fills row by row, Y column by column.
	fillAxis axis
}

// makeGridShape answers the shape of a grid with cellCount children in its
// cells, whose author set authorTrackCount columns and rows, zero being unset.
// With neither set the grid has one column.
func makeGridShape(authorTrackCount [2]int, cellCount int) gridShape {
	shape := gridShape{trackCount: authorTrackCount, fillAxis: axisX}
	columnCount := authorTrackCount[axisX]
	rowCount := authorTrackCount[axisY]
	// A count that is not set is as many as the children take, one even where
	// there are none.
	switch {
	case columnCount > 0 && rowCount > 0:
	case rowCount > 0:
		shape.fillAxis = axisY
		shape.trackCount[axisX] = max(cellCount-1, 0)/rowCount + 1
	default:
		shape.trackCount[axisX] = max(columnCount, 1)
		shape.trackCount[axisY] = max(cellCount-1, 0)/shape.trackCount[axisX] + 1
	}
	return shape
}

// trackOf answers which column, along X, or row, along Y, the child that is
// cellIndex-th among those with a cell lies in, counting from zero.
func (shape gridShape) trackOf(axis axis, cellIndex int) int {
	if axis == shape.fillAxis {
		return cellIndex % shape.trackCount[axis]
	}
	return cellIndex / shape.trackCount[shape.fillAxis]
}
