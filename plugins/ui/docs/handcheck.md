# ui: hand check

What no test without a window shows. Each part runs `cmd/uidemo` in the repository with
the screen it names. The window stays open until you close it, so read a part's steps
first.

## Colour panels

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen panels`. A window
   titled `uidemo` opens, 960 by 640 points, dark blue-grey to its edges, without flicker.
2. Look at the top. A lighter bar runs across it, the same distance from the window's
   top and sides, and holds three panels in a row: red, green and blue. Red and blue are
   equally wide, and green twice as wide as either.
3. Look at the blue panel's upper right corner. A small yellow square covers it, sticking
   out of the panel above and to the right, over the bar, and nothing cuts it.
4. Look at the left, under the bar. A column holds eight rows of one width, each with a
   yellow square at its left and a green strip at its right. Each strip is longer than the
   one above it, and the last reaches almost to its yellow square.
5. Look at the middle. A grid of three by three fills all the room between the column and
   the box at the right, its cells equally large, red and blue in turn.
6. Look at the right. A tall box holds a white square in its exact middle, and a red one
   in its lower right corner, cut off at the box's edges and not showing past them.
7. Look closely at any panel's edges. They are sharp, with no blurred or half-lit line of
   pixels, at any display scale.
8. Drag the window's corner to make it larger and smaller. The bar stays as wide as the
   window, the grid takes the room that changes, the column and the box keep their widths,
   and the edges stay sharp.
9. Make the window half as wide. The three panels of the bar keep their shares, and the
   grid's columns stay equal.
10. Minimize the window and restore it. It shows what it showed before.
11. Close the window. The command ends by itself within a second.
12. Run the command with `-screen nosuch`. It opens no window, prints that no screen is
    named `nosuch`, with the names there are, and ends.
