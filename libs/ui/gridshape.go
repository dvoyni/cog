package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
)

// gridShape is how many columns and rows a grid has, and which way its children
// fill them.
type gridShape struct {
	// stripCount is the count of columns at axisX and of rows at axisY, a strip
	// being either.
	stripCount [2]int
	// fillAxis is the axis along which one child lies next after another: X
	// fills row by row, Y column by column.
	fillAxis axis
}

// makeGridShape answers the shape of a grid with cellCount children in its
// cells and the columns and rows of givenStripCount, those its author set or
// those it chose. A count of zero is as many as the children take, and with both
// zero the grid has one column.
func makeGridShape(givenStripCount [2]int, cellCount int) gridShape {
	shape := gridShape{stripCount: givenStripCount, fillAxis: axisX}
	columnCount := givenStripCount[axisX]
	rowCount := givenStripCount[axisY]
	// A count that is not set is as many as the children take, one even where
	// there are none.
	switch {
	case columnCount > 0 && rowCount > 0:
	case rowCount > 0:
		shape.fillAxis = axisY
		shape.stripCount[axisX] = max(cellCount-1, 0)/rowCount + 1
	default:
		shape.stripCount[axisX] = max(columnCount, 1)
		shape.stripCount[axisY] = max(cellCount-1, 0)/shape.stripCount[axisX] + 1
	}
	return shape
}

// makeChosenGridShape answers the shape a grid with neither columns nor rows
// set chooses for cellCount children in its cells, largestChildSize being the
// width of the widest and the height of the tallest. room is the length of the
// grid's content box along each axis it is to go by one, and gap the room it
// leaves between two cells.
//
// With both lengths its cells are as near that size in shape as a count of
// columns gets them. With one, it has as many columns of that width, filled row
// by row, or rows, filled column by column, as fit, and none that no child
// reaches. With neither, or with no size of the children to go by, it is near
// square.
func makeChosenGridShape(cellCount int, room [2]m.Maybe[float32], largestChildSize, gap [2]float32) gridShape {
	width, hasWidth := room[axisX].Get()
	height, hasHeight := room[axisY].Get()
	var chosenStripCount [2]int
	switch {
	case hasWidth && hasHeight && width > 0 && height > 0 && largestChildSize[axisX] > 0 && largestChildSize[axisY] > 0:
		chosenStripCount[axisX] = findBestFitColumnCount(cellCount, [2]float32{width, height}, largestChildSize)
	case hasWidth && !hasHeight && largestChildSize[axisX] > 0:
		chosenStripCount[axisX] = countFittingStrips(cellCount, width, largestChildSize[axisX], gap[axisX])
	case hasHeight && !hasWidth && largestChildSize[axisY] > 0:
		chosenStripCount[axisY] = countFittingStrips(cellCount, height, largestChildSize[axisY], gap[axisY])
	default:
		chosenStripCount[axisX] = int(math.Ceil(math.Sqrt(float64(cellCount))))
	}
	return makeGridShape(chosenStripCount, cellCount)
}

// stripOf answers which strip along an axis, a column along X or a row along Y, the
// child that is cellIndex-th among those with a cell lies in, counting from zero.
func (shape gridShape) stripOf(axis axis, cellIndex int) int {
	if axis == shape.fillAxis {
		return cellIndex % shape.stripCount[axis]
	}
	return cellIndex / shape.stripCount[shape.fillAxis]
}

// findBestFitColumnCount answers how many columns of cellCount children make
// the cells of a room nearest largestChildSize in shape: of the count nearest the
// ideal one and two on either side of it, the gaps aside.
func findBestFitColumnCount(cellCount int, room, largestChildSize [2]float32) int {
	idealColumnCount := math.Sqrt(float64(cellCount) * float64(room[axisX]) * float64(largestChildSize[axisY]) /
		(float64(room[axisY]) * float64(largestChildSize[axisX])))
	// Every count past the children's is theirs, so an ideal one is held near
	// them, within what an int takes.
	nearestColumnCount := int(min(math.Round(idealColumnCount), float64(cellCount+2)))
	bestColumnCount := 1
	smallestDifference := math.Inf(1)
	for candidate := nearestColumnCount - 2; candidate <= nearestColumnCount+2; candidate++ {
		columnCount := max(min(candidate, cellCount), 1)
		rowCount := makeGridShape([2]int{columnCount, 0}, cellCount).stripCount[axisY]
		cellRatio := float64(room[axisX]/float32(columnCount)) / float64(room[axisY]/float32(rowCount))
		difference := math.Abs(math.Log(cellRatio / float64(largestChildSize[axisX]/largestChildSize[axisY])))
		if difference < smallestDifference {
			bestColumnCount = columnCount
			smallestDifference = difference
		}
	}
	return bestColumnCount
}

// countFittingStrips answers how many columns or rows of a length fit side by
// side in room with gap between one and the next: one at least, and cellCount at
// most, one for each child.
func countFittingStrips(cellCount int, room, length, gap float32) int {
	// A gap as far below zero as the length is long lets any number fit.
	fittingCount := float64(cellCount)
	if length+gap > 0 {
		fittingCount = min((float64(room+gap)+stickOutTolerance)/float64(length+gap), fittingCount)
	}
	return max(int(fittingCount), 1)
}
