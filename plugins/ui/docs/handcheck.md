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

## Images

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen images`. A window
   opens with five rows of pictures from its upper left corner.
2. Look at the first row. It shows a yellow arrow to the right on a blue sky with a black
   outline, eight times, each over a grey panel that shows evenly around it: small; twice
   as large; squeezed into a square; whole inside a square, with grey above and below it;
   filling a square with its left and right sides cut off; pointing left; turned a little
   clockwise, its corners past the panel; and dark red.
3. Look at the second row. Four dice show one pip to four, with sharp texels. A fifth
   shows four pips with blurred edges.
4. Look at the third row. It shows panels with rounded corners: one that is corners alone;
   a wide one; one as wide whose corners are twice as large; an olive one around a green
   box, the same distance from it on every side; and one with nothing in its middle, which
   shows a blue box.
5. Look at the fourth row. It shows frames with a yellow stud in each corner, slanted
   stripes along each side and blue dots on paper in the middle: one that is four studs
   alone; a wide one; one whose studs, stripes and dots are twice as large; and one with
   nothing in its middle. The stripes run on along each side with no seam between tiles.
6. Look at the fifth row. An arrow, a panel, a frame and a square are all shades of grey,
   and a second arrow after them is in colour.
7. Make the window half as wide. The pictures keep their sizes, and those that stick out
   of the window are cut off at its edge.
8. Close the window. The command ends by itself within a second, having logged no error.

## States

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen states`. The window
   holds three lighter rows of cards, one under another, every card of one size: eight in
   the first two rows and four in the third. Each card holds a dark frame.
2. Look at the first row. From left to right its cards are grey-blue, dark grey, green,
   violet, turquoise, blue, near white and orange: the plain card, then one in each state,
   disabled, active, focused, hovered, pressed, editing and the demo's own. The first
   card's frame is empty, and each other holds one dark bar, a place further right than
   the bar of the card before.
3. Look at the frames of that row. Those of the last three cards, pressed, editing and the
   demo's own, are thick, and the rest thin. Every frame is as large as the others.
4. Look at the second row. It has the first row's colours and frames, though each card is
   in every state the one before it is in: the bars grow from none to seven.
5. Look at the third row, whose cards inherit hovered and active from it. The first card
   is turquoise with two bars, the second, without hovered, green with the first of them,
   and the third, in the demo's own state alone, orange with one bar far right and a thick
   frame.
6. Look at the third row's last card. It is turquoise with two bars, and from the middle
   of its bottom edge another card hangs, sticking out of the row, that is grey-blue with
   no bar: what floats takes no state of its anchor's.

## Labels

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen labels`. A window titled
   `uidemo` opens, 960 by 640 points, with white and yellow text on dark boxes.
2. Look at the box at the top left. It is 300 points wide and holds three rows as wide as
   each other: `Sword` and `Healing potion` on one line each, and `A map of the northern
   marshes, torn along one edge` on several, its row taller by as much. No word is split, and
   nothing sticks out of the box.
3. Look at the box under it. The first line reads `Markup: yellow red yellow`, with `red` in
   red and the two others in yellow. The second has a red and a blue word.
4. Look at `Outlined`. Its letters are white with an even red edge around each. `Shadowed`,
   under it, has a black shadow to its lower right.
5. Look at the two last lines of that box. The letters of `Letters apart` stand clearly apart,
   and the two green lines `Lines` and `apart` are twice as far from each other as the lines
   of the map's row.
6. Look at the yellow paragraph at the top right. It fills the width of its column and breaks
   between words.
7. Look at the boxes under it. `start` lies at the left of its box, `centre` in the middle,
   `end` at the right, and `the start, right to left` at the right. Each is halfway down its
   box. In the last box, 100 points wide, `a line cut by its box` starts at the left and is cut
   at the box's right edge.
8. Look at the last box. `Large`, `middling` and `small` stand on one line, whatever their
   sizes.
9. Drag the window's right edge slowly to the left and back. The paragraph takes more lines
   and fewer, what lies under it moves down and up, no word of it is split or shows past the
   window's edge, and no line flickers between two places.
10. Close the window. The command ends by itself within a second.

## Buttons

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen buttons`. The window is
   dark with a lighter box at the left, holding five buttons one under another, each with a
   name and `0`, and one at the right that says `the pointer is the interface's:` and `true`
   or `false`.
2. Move the pointer over a button, over the left box beside it and over the dark middle. The
   right box says `true` over the first two and `false` over the middle, and `false` with
   the pointer outside the window.
3. Press the left button on `plain` and hold it. The button darkens at once, and a line
   appears in the right box: `plain: down, button 0`, with where the pointer is.
4. Move the pointer off the button without releasing. It stays dark, and the right box says
   `true` over the dark middle too.
5. Release there. The button is light again, a line says `plain: up`, and its count is still
   `0`.
6. Click `plain` three times, fast. Its count is `3`, and each click added three lines, down,
   up and click, the box keeping the last twelve.
7. Click `plain` with the right button. Lines say `button 1`, and the count stays.
8. Click `disabled`, which is grey. Nothing changes, and no line appears.
9. Click `covered` on its blue part and then on the red square over its right end. The first
   counts, the second does nothing.
10. Click `under a film` on the green square over its right end. It counts.
11. Look at `cut`, which is cut off at the right, in the middle of its box. Click what shows
    of it, and then just right of where it is cut. The first counts, the second does not.
12. Press a button, hold it, and close the window with Alt+F4 or the like. The command ends
    by itself within a second.

## Focus

A gamepad, where there is one, does the steps' arrows with its d-pad. On macOS without cgo
add `-tags nofakecgo` to the command.

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen focus`. The window holds
   a grid of blue cells in three columns, `cell 1` to `cell 8`, the fifth grey and the last
   row short, a tall blue cell at its right, a cell `right: cell 1` under it, two green
   buttons, a line that reads `focus is on nothing`, and a box at the right that lists what
   happens.
2. Press the arrow keys. Nothing changes.
3. Click `focus cell 1`. The line reads `focus is on cell 1`, the box lists `cell 1: focus in`
   after the click, and no cell changes its colour.
4. Press the down arrow. `cell 1` turns violet, and focus stays on it.
5. Press the down arrow again. `cell 4` is violet instead, and the box lists
   `cell 1: focus out` and `cell 4: focus in`.
6. Press the right arrow. `cell 6` is violet: `cell 5` is disabled and passed over.
7. Press the right arrow. `tall` is violet. Press it again: focus stays.
8. Press the left arrow. Focus is on `cell 6`: of the two cells beside `tall`, the one whose
   middle is nearer to its middle.
9. Press the down arrow until focus moves no more. It ends on `right: cell 1`.
10. Press the right arrow. Focus is on `cell 1`.
11. Hold the down arrow. Focus moves at once, waits a little under half a second, and then
    moves on ten times a second until it is on `right: cell 1`.
12. Press Tab several times, slowly. Focus goes through the cells in the order of their
    numbers, `cell 5` left out, then `right: cell 1`, `tall` and `cell 1` again. Backspace
    goes the other way.
13. Move the mouse. The violet cell turns blue. Press any arrow: the same cell is violet again,
    and focus has not moved.
14. Push W, A, S and D, or a gamepad's left stick. They move focus as the arrows do, a stick
    once it is pushed half way.
15. Press and hold Enter, or a gamepad's OK. The box lists a `down` of the violet cell, by
    button 0. Release it: `up` and `click` follow.
16. Click another cell. The line names it, and no cell is violet. Press Enter: the cell is
    violet, and the box lists nothing.
17. Click `clear the focus`. The line reads `focus is on nothing`, and the arrows do nothing.
18. Close the window. The command ends by itself within a second.

## Dialogs

Enter is OK here and Escape is cancel. A gamepad, where there is one, does the same with its
own: A and B on an Xbox gamepad, a Nintendo gamepad's A and B where it has them, and Cross and
Circle on a PlayStation one.

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen dialogs`. At the left are
   three blue buttons, `count`, `options` and `message`, over `counted: 0` and
   `focus is on count`, and at the right a box that lists what happens.
2. Press Enter. `count` turns violet, and the count stays 0.
3. Press Enter. The count is 1, and the box lists `count: down`, `count: up` and
   `count: click`.
4. Press Escape. Nothing happens.
5. Press Enter and hold it: `count` is darker. Press the down arrow: `options` is violet, and
   `count` stays darker. Release Enter: `count` is blue, the box lists its `up` and no
   `click`, and the count is still 1.
6. Press Enter. A box with `count two`, `reset` and `close` opens over the menu, `close` violet.
7. Press the arrows every way. The violet moves among the three alone.
8. Click `count` with the mouse. The count is 2, and focus stays where it was, the violet gone.
   Press an arrow: it is back.
9. Put focus on `reset` and press Enter. A second box asks `reset the count?`, `yes` violet,
   and the arrows move between `yes` and `no` alone.
10. Press Escape. The question is gone, `reset` is violet, and the box lists
    `the question: dismiss`.
11. Press Escape. The options are gone, and `options` in the menu is violet again.
12. Put focus on `message` and press Enter. A box saying `cancel dismisses this` opens, all of
    it violet, and the line says `focus is on the message`. The arrows do nothing.
13. Press Escape. The box is gone, and `message` is violet.
14. Open the options again and click `close` with the mouse. They are gone, and focus is on
    `options`.
15. Press Enter and hold it, switch to another application with Alt+Tab or Cmd+Tab, release it
    there and return. The box lists a `cancel` and no `click`. With a gamepad, hold its OK, the
    violet showing, and unplug it: the box lists the same.
16. Close the window. The command ends by itself within a second.

## Settings

The arrows are the d-pad here, I, J, K and L the right stick, and Page Up and Page Down the
triggers. A gamepad, where there is one, does the same with its own.

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen settings`. At the left a
   lighter box shows four blue settings whole, from `music: 8` to `brightness: 5`, each over a
   bar, and most of a fifth. Under it another box shows the start of a text, and at the right a
   box lists what happens.
2. Press Right. `music` turns violet and stays at 8, and after just over half a second a tooltip
   shows at its right.
3. Press Right again: `music: 9`, its bar longer, and the box lists a `music: adjust` that ends
   with `right`. Hold it: the value stays at 10 while the lines go on, ten a second. Press Left:
   `music: 9`.
4. Press Down. `effects` is violet, and its tooltip shows at once. Press Down until `speed` is
   violet: each time the list glides just far enough to show the violet one whole.
5. Press Down again, and again. `dead zone` is violet and whole, and then the text's box is
   violet: the grey `rumble` is passed over.
6. Press Down again and again. The text glides up a little each time, until its last line shows,
   and then nothing happens, as nothing is below. Press Up until its first line is back, and once
   more: `dead zone` is violet.
7. Hold I. The list moves smoothly to its start, and `dead zone` goes out of sight. Hold K: it
   moves back to its end. Press Page Up: it glides to its start. Press Up: `speed` is violet, and
   whole.
8. On a gamepad, push the right stick down a little past half of its way, and then to its end.
   The list moves slowly, and then fast. Let it go: it stops. Without one, skip this.
9. Press Up. `contrast` is violet and whole, with its tooltip. Move the pointer onto another
   setting and leave it there. The violet goes, with that tooltip, and the other's shows. Press
   Right: `contrast` is violet, with its tooltip, and the other's is gone, though the pointer is
   on it still. Move the pointer a little there: it is back, and the violet gone.
10. Close the window. The command ends by itself within a second, having logged no error.
## Text fields

The keyboard plays as a gamepad here as on every screen: Enter is OK, Escape is cancel, the arrows
and W, A, S and D move focus, Tab moves it on and Backspace back. While a field is edited only
Escape and Tab do so, as they alone of the keys bound to cancel, next and previous neither print nor
edit. A gamepad, where there is one, does all the same with its own, its shoulder buttons moving
focus on and back.

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen textfields`. At the left are
   `Name:` beside a dark field that reads `Zoë`, the two sitting on one line, and under some room
   five more fields: one reading `say something` dimly, one whose text is in its middle, one
   whose outlined text is cut off at its right edge, one whose text is at its right, and a dim
   one. Under them are a blue button and three lines, `edited is nothing`, `selected is ""` and
   `focus is on nothing`. Beside them is a grey list of fields, the last of which it cuts off.
2. Move the pointer over the fields. It is an I-beam over each, the dim one too, and an arrow
   elsewhere, and all but the dim one turn blue under it.
3. Press the left button behind `Zoë`, in its field, and hold it. At once the field's colour changes
   and a thin caret in the text's colour is behind the `ë`, and the line says `edited is the name` while focus is on
   nothing. Release it: focus is on the name.
4. Wait. The caret goes out after half a second, and blinks evenly.
5. Type `!` and go on typing for a while, without a pause of half a second. The caret does not
   blink, and once the text is wider than the field it moves to the left, the caret staying just
   inside the field and the text cut at the field's edges, not at its padding.
6. Hold Backspace until the field is empty. A letter goes at a time, `ë` at once, and the text
   comes back to the right as it gets shorter, its end staying with the caret.
7. Type `a` with your keyboard's dead key or input method, such as `é`, or an ideograph. It is in
   the text once it is committed.
8. Press Enter. The caret is gone, the colour is back, the lines say nothing is edited and has
   focus, and the list at the right ends with `the name: submit`, `edit end` and `focus out`.
9. Click the field that reads `say something` and type `hello`. The dim words go with the first
   letter. Press Enter: `hello` is over the field, which reads `say something` again.
10. Click behind the text of the field in the middle and type. Its text grows to both sides, the
    caret at its end. Click the empty window beside it: the caret is gone.
11. Click the field whose text is cut off and press End. Its end comes into view with a green caret
    four points wide behind it. Press Escape: the text shows its start again.
12. Click the dim field: nothing happens.
13. Click the name, press Tab and Enter, and type `wasd`, a space and an `i`. Focus moves to the
    chat, and what you type is in it. Press Up and Down and hold them: the chat stays edited, and
    focus stays on it. Press Backspace: the `i` is gone, and focus stays too.
14. Press Escape. Nothing is edited, and focus stays on the chat. Press Escape again: nothing
    happens. Press Up: focus moves to the name. Press W, with focus on the topmost: it stays. Press
    S: focus is on the chat again.
15. Press Enter, type `hold` and press Enter again, and go on holding it for two seconds. `hold` is
    over the field, and nothing is edited, then or as you release it. Press Enter once more and
    release it: the chat is edited. Press Escape.
16. Click the name, switch to another application with Alt+Tab or Cmd+Tab and return. The name is
    still edited: type, and it is in it.
17. Hold down W, click the name while it is held, and go on holding it for two seconds: no `w` is
    typed. Release it and press it again: `w` is typed.
18. Click the field whose text is cut off and press Home. Its start comes into view, with the
    green caret before it. Press Right a few times, and then hold it: the caret goes a letter at a
    time, and once it is held by itself, staying solid, and at the field's right edge the text moves
    under it.
19. Press Home, hold Shift and press Right three times. Three letters lie on blue, in front of it,
    whole letters and no more, and the line says `selected is "a t"`. Still holding Shift press Left:
    one letter less. Release Shift and press Right: the blue is gone, and the caret is where it
    ended.
20. Press Ctrl+Right, and on macOS Option+Right, a few times: the caret goes a word at a time, to
    where each starts on Windows and to where each ends elsewhere, as in your system's own fields.
    With Left it goes to where each starts, and with Shift each word is selected.
21. On macOS press Cmd+Left and Cmd+Right: the caret is at the line's start and its end. Elsewhere
    do the same with Ctrl+Home and Ctrl+End.
22. Press Ctrl+A, and on macOS Cmd+A. All of the text is selected, the blue reaching both edges of
    the field and not past them, and no `a` is typed. Type `one two three`: it takes its place.
23. Press Ctrl+Backspace, and on macOS Option+Backspace. `three` is gone. Press Home and then
    Ctrl+Delete, and on macOS Option+Delete: the first word is gone. On macOS press Cmd+Right and
    then Cmd+Backspace: all of it is gone.
24. Press Ctrl+C, and on macOS Cmd+C: nothing is typed.
25. Click the name and press Ctrl+A, and on macOS Cmd+A. Its letters lie on a faint grey.
26. Click at the left of the text of the field whose text is at its right. The caret is at the text's
    left end, its end. Press Right: the caret goes to the right, back through the text. Press Left, and Home: it is at the
    text's right end. Hold Shift and press Left: the selection goes on to the left.
27. Press Escape: nothing is edited.
28. Press the left button on the `t` of `text` in the field whose text is cut off, at its left half,
    and hold it: the green caret is before that `t`, and the line says `selected is ""`. Drag to the
    right: the letters passed lie on blue, each from its middle on. Drag back over the press and to the
    left: what is selected is now before the `t`.
29. Drag on, past the field's right edge, and hold still there. The text moves on under the caret by
    itself, the faster the further past the edge the pointer is, until its end. Move past the left
    edge: it comes back to its start. Release it: the blue stays, and stays as the pointer is moved.
30. Click somewhere in the text: nothing is selected, and the caret is at the click. Hold Shift and
    click further right, then further left than the first click: the blue reaches from the first click
    to each.
31. Double-click a word, at its first letter, its last, and on the space behind it: the word is
    selected each time, without the space. Press and hold on the second click of another, and drag: the
    blue goes on by whole words, the one clicked staying in it.
32. Click three times fast: all of the text is selected. Wait a second and click: it is not.
33. Drag in the field that reads right to left: the blue is under the letters passed.
34. Click a field of the grey list and drag up and down on it, far out of the list: its text is selected
    and the list stays. Press on the grey beside a field and drag up: the list scrolls.
35. Press in a field of the list, and holding the button drag over its text and, the button still
    held, switch to another application with Alt+Tab or Cmd+Tab. Release the button and return: what
    was selected is, the field is edited, and moving the pointer selects nothing more.
36. Close the window. The command ends by itself within a second, having logged no error.

## Multi-line text fields

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen multiline`. At the left are a dark
   field of notes, wrapped onto three lines, and under some room a field one line high that reads
   `write a message` dimly, a field of two lines, each in its middle across, at the top of some
   room, a blue button and three lines of words. No scrollbar shows.
2. Click the notes and press Ctrl+End, and on macOS Cmd+Down. A caret is at the end of the last line.
   Press Enter a few times: the field grows by a line at a time, and what is under it moves down.
3. Go on pressing Enter. The field stops growing at about eight lines, a scrollbar is at its right,
   clear of the text, and the caret stays at the field's bottom. The last line of words says how many
   lines the notes are.
4. Hold Up. The caret goes up a line at a time, the text standing still until the caret is at the
   field's top, and then moving under it, with the scrollbar's thumb, up to the first line. Press Up
   there: the caret stays, and on macOS goes to the text's start.
5. Press End, then Down a few times through the empty lines and the last of the words: the caret goes
   as far to the right as each line does, and back on a long line is where it started.
6. Press Home, and End: the caret goes to the sides of the line it is on as that is wrapped, not of
   the whole paragraph. Press Page Up, and then Page Down, a few times: the caret goes by as many
   lines as the field shows, up to the first line and down to the last, where it stays. Hold Page Up:
   it goes on up by itself. With Shift it selects what it goes over, until you press
   Left.
7. Turn the wheel over the notes. They move, and the caret goes out of sight with its line. Type `x`:
   the line the caret is on comes back into sight, with the `x`.
8. Drag the scrollbar's thumb down and up. The pointer is an arrow over it and an I-beam over the
   text, the notes are still edited, and the caret moves with its line.
9. Hold Shift and press Up three times. Each line selected lies on a faint grey of its own width, cut
   at the field's edges. Press Delete: they are gone.
10. Press the left button in the middle of the notes and drag a little below the field. The selection
    goes on from line to line as the notes scroll, the faster the further below the pointer is, down to
    the last. Above the field it goes back up, and beside it it stays on the pointer's line.
11. Click three times on a word: the line it is on as that wraps is selected. Click elsewhere in the
    notes, and type a word longer than the field is wide. It wraps inside itself, and the caret goes on
    at the next line's start.
12. Click the message, type `one`, press Shift+Enter and type `two`. The field is two lines high. Press
    Enter: both lines are over the field, which reads `write a message` again, and nothing is edited.
13. With the message focused press Enter, type a line, hold Shift and Enter until there are several
    lines, let go of Shift, and then of Enter. The message is not submitted until you press Enter again.
    Over three lines high it scrolls.
14. Click the poem behind its end and type. Its lines stay in their middle across, and start at the
    field's top. Press Escape.
15. Press Tab until the notes have focus, and then Down a few times: they are scrolled to their end,
    and then focus moves to the message.
16. Close the window. The command ends by itself within a second, having logged no error.

## Passwords

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen passwords`. At the left are a dark
   field of eleven dots beside a button that reads `show`, an empty field, a keypad of the digits 0 to
   9 in two rows, three buttons, `edit`, `select all` and `delete`, a line that reads `answered an
   update late:` over another empty field, and a line that reads `edited is nothing`.
2. Click the field of dots behind the last. A caret is there. Press Left: it goes back a dot. Press
   Ctrl+Left, and on macOS Option+Left: it goes before the first. Hold Shift and press Right twice: two
   dots lie on grey.
3. Press End and type `123456789`. Five more dots appear, sixteen in all, and nothing more.
4. Click `show`. The text reads `open sésame12345`, and the button `hide`. Click it again: the dots
   are back.
5. Click 1, 2 and 3 on the keypad. The second field shows three asterisks, spaced apart, and no caret.
   Click `delete`: one goes.
6. Click `edit`. The second field has its caret behind the asterisks, and the line says `edited is the
   PIN`. Type `a`: nothing happens. Type `5` and `6`: there are four, and the caret goes as the last
   appears, the line saying that nothing is edited.
7. Click `select all`. All four lie on grey. Type `7`: one asterisk is left. Press Escape.
8. Click the second field, press Home, and click 9 on the keypad. Nothing is edited, and the list at
   the right ends with the PIN's `edit`, in quotes `"97"`: the 9 is where the caret was.
9. Click `show`, and `hide` once the text shows, and double-click a dot: all of them lie on grey. Drag
   from the third dot to the sixth: those between lie on grey.
10. Click the last field and type `hello there` at your own pace. The letters are in their order, the
   caret behind them.
11. Close the window. The command ends by itself within a second, having logged no error.

## Drags

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen drags`. At the left a
   lighter box holds six blue slots in two rows, the last grey, with a red, a green and a
   yellow item in the first three; a dark bar that says `slider: 0%`; a blue button that says
   `fuse: hold for a second`; another that says `touch: off`; and two dark panels, `text`, with a red part that says `cross`,
   and `none`. At the right a box lists what happens.
2. Move the pointer over the items, the slider, the grey slot, `text`, `cross` and `none`,
   pressing nothing. The cursor is four arrows over an item, two arrows sideways over the
   slider, a forbidding sign over the grey slot, an I-beam over `text`, a cross over `cross`,
   and the arrow over `none`, the fuse, `touch: off`, the blue slots and the dark middle.
3. Press the left button on the red item and move a little, about the width of a letter. The
   item stays, and a line says `red: down`.
4. Move on, over the slots. The item follows the pointer, under which it was pressed, the
   cursor stays four arrows, and lines say `red: drag start` and `red: drag`, the latter
   naming the slot the pointer is over.
5. Release it over the fifth slot. It lies there, and lines say `red: drag end` and
   `red: up`, with no `click`.
6. Drag it onto the green item. The line says `over green`, and released it goes back to the
   fifth slot. Drag it onto the grey slot. The line says `over slot 6`, and it goes back too.
7. Drag it out of the window and release it outside. It goes back.
8. Double-click it. Lines end in `red: click` and `red: double click`, and it is in the first
   slot. Click it three times fast elsewhere: one `double click` comes. Click it twice a
   second apart: none does.
9. Drag it with the right button. Lines say `button 1`, and it stays in its slot.
10. Drag it and, holding the button, switch to another application with Alt+Tab or Cmd+Tab.
    The item goes back, a line says `red: cancel`, and the cursor is the arrow. Release the
    button and return. No line has come after `cancel`.
11. Press on the slider and drag along it and past its ends, above and below it too. It
    follows from the press, stops at `0%` and `100%`, and the cursor stays two arrows.
12. Press the fuse and hold it. It darkens, after a second it is grey, and a line says
    `fuse: cancel`. Release it. No line comes. After another second it is blue again.
13. Click the fuse faster than that. Lines say `down`, `up` and `click`.
14. Click `touch: off`. It says `touch: on, hold still for a long press`.
15. Press the left button on the red item and hold it still. Within half a second a line says
    `red: long press`. Release it. A line says `red: up`, with no `click`.
16. Press the red item, move about twice as far as in step 3 and hold there. The item stays,
    and `red: long press` comes. Move on over the slots. The item follows, and lines say
    `red: drag start` and `red: drag`. Release it over a blue slot. It lies there, and lines say
    `red: drag end` and `red: up`.
17. Click the item twice fast, keeping each click short. Lines end in `click` and
    `double click`, with no `long press`.
18. Click `touch: on`. It says `touch: off`. Hold the red item still for a second and release
    it. No `long press` comes, and a line says `red: click`.

## Hovers

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen hovers`. At the left a
   lighter box holds blue cards one under another: `badged`, with a yellow badge on its top
   right corner, `outer`, with a green card `inner` in it, `shy: hover for a second`, and
   `sliding`, which moves slowly to the right and back. At the right a box lists what
   happens.
2. Move the pointer onto `badged`, pressing nothing. The card is turquoise, and lines say
   `badged: in, button -1` and `badged: hover`, the latter's place following the pointer.
3. Move onto the badge. The card stays turquoise, the badge yellow, and no line is added.
4. Move onto the dark middle. The card is blue again, and a line says `badged: out`.
5. Move onto `outer` beside `inner`. It is turquoise, and `inner`, inside it, yellow. Move
   onto `inner`. It stays yellow, `outer` is blue again, and lines say `outer: out` and then
   `inner: in`.
6. Move onto `sliding` where it has just come from the left, and leave the pointer there. The
   card is turquoise until it has slid from under the pointer, when a line says
   `sliding: out`, and again as it slides back.
7. Move onto `shy` and leave the pointer there. After a second it is grey, and a line says
   `shy: hover for a second: out`. After another it is turquoise, and lines say `in` and
   `hover`.
8. Press on `inner`, hold the button and move onto `badged`. `badged` is turquoise, and lines
   say `inner: out` and `badged: in`. Release.
9. Move the pointer out of the window straight from a card. The card is blue again, and a
   line says `out`.
10. Close the window. The command ends by itself within a second.

## Tooltips

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen tooltips`. At the top left
   is a row of blue tools, `pick`, `shovel` and `lamp` touching and, after a gap, `rope` and a
   grey `anvil`. Under it a lighter box, the scene, fills the window, with a red square and a
   yellow one that touch, and a green rectangle to their right.
2. Move the pointer onto `lamp` and leave it there. After just over half a second a violet
   tooltip of two lines or more is centred under it, over the scene. No tool moves.
3. Move straight onto `shovel`. Its tooltip, as wide as its one line, shows at once, and the
   other is gone. Move on to `pick`. Its tooltip starts at the window's left edge, wholly in
   the window.
4. Move down from `pick` onto its tooltip. The tooltip goes, the pointer being off `pick`.
5. Move into the gap between `lamp` and `rope`, and then onto `rope`. Its tooltip shows only
   after just over half a second.
6. Move back into the gap, and sweep from there over `lamp`, `shovel` and `pick` and off the
   window without stopping. No tooltip shows.
7. Move in again straight onto `anvil`, and leave the pointer there. No tooltip shows.
8. Move onto the red square and leave the pointer there. After just over half a second
   `A red house.` shows below and right of the pointer. Move within the square. The tooltip
   follows.
9. Move straight onto the yellow square. Its tooltip shows at once. Move onto the bare scene.
   It goes.
10. Move over the green rectangle slowly without stopping. No tooltip shows until the pointer
    has stopped for just over half a second.
11. Leave the pointer on the green near the window's right edge, having dragged that edge to
    just right of it. The tooltip is wholly in the window.
12. Close the window. The command ends by itself within a second, having logged no error.

## Scrolling

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen scrolling`. A dark window
   opens. At its left is a column of ten blue buttons. Right of it are a list of grey rows
   between `a header` and `at 0.0 of` a number, a strip of blue and yellow squares over a text
   in a lighter box over a part of a large arrow, and a lighter box showing a red panel.
2. Look at the list. It starts with `row 1` and its last row is cut off at the box's bottom
   edge. The header and the line below it are whole.
3. Press `list: end`. At once the list ends with a whole `row 20`, as far from the box's edge as
   `row 1` was at the other end, and the line below says twice the same number.
4. Press `list: start` and then `list: show row 15`. The list glides only so far that `row 15` is
   whole, at its end, in a tenth of a second. Press it again: nothing moves.
5. Press `list: add a row` three times. Each time the list glides until it ends with a row of the
   next number.
6. Press `list: hide`, and again. The list goes, the header and the line below closing up, and
   comes back where it was.
7. Press `list: disable` and then `list: start`. The rows are darker, and the list starts with
   `row 1`: the game moves what is disabled. Press `list: disable` again: the rows are light.
8. Press `strip: end`. The strip ends with a whole yellow square, as far from its box's edge as
   the first one was.
9. Press `text: end`. The text's last line is whole and above the box's bottom edge, what is above
   is cut at the box's top edge and not at its padding, and the box has not moved.
10. Press `picture: middle`. The middle of the arrow shows, cut to the same rectangle as before.
11. Press `page: show nested row 8`. The box at the right glides down past the red panel to a
    dark list inside it, which ends with a whole `row 8`, and the whole of that list's rows is
    inside the box.
12. Put the pointer on the list at the left and turn the wheel a notch towards you. The list
    glides down by 60, without a jump, as the line below it tells. Turn it three notches fast:
    it glides on without stopping between them, 180 further.
13. Put the pointer on the dark list in the box at the right and turn the wheel towards you,
    slowly. The dark list moves until its `row 12` is whole, and from then on the box around it
    moves, until its green panel's end shows.
14. Put the pointer on the strip of squares above the green panel and turn the wheel towards
    you: nothing moves. Hold Shift and turn it: the strip moves sideways. Let go of Shift and
    turn it away from you: the box moves, and the strip stays as it was in it. Click another
    program's window that leaves the strip in sight, hold Shift and turn the wheel over the strip:
    it moves sideways, but under Wayland, where the box may move.
15. Put the pointer on the strip at the top, which is in no box, and turn the wheel: it moves
    sideways.
16. Put the pointer on the picture of the arrow. Turn the wheel: the arrow moves up. Hold Shift
    and turn it: it moves sideways.
17. On a Mac, or with a touchpad on Linux, move two fingers over the picture: it follows them
    both ways at once, with no glide of its own. Elsewhere it glides a little.
18. Press `list: disable`, put the pointer on the list and turn the wheel: nothing moves. Press
    `list: end` and `list: start`: it goes there. Press `list: disable` again.
19. Drag the window's bottom edge up until the list is half as tall, and back. The line below it
    stays whole, its second number growing and falling again, and nothing in the list flickers.
20. Close the window. The command ends by itself within a second, having logged no error.

## Dragging content

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen coasting`. At the left is a
   list of blue buttons with a red `draggable` panel after `button 2` and a strip of squares after
   `button 5`, and under it `at 0.0`. In the middle is a part of a large arrow, and at the right a
   box that says what the game is told.
2. Press `button 4` and, holding the button, move the pointer up slowly. `button 4` is lighter
   at first. After a few points the list follows the pointer, `button 4` staying under it and no
   longer light, and the box says `button 4: cancel`.
3. Move it out of the list's top, and to the side. The list follows on. Hold it still for a
   second and let go. The list stays, and the box tells of nothing more.
4. Press a button and move the pointer up fast, letting go as it moves. The list goes on, slows
   down and stops within half a second.
5. Flick it again and press a button while the list moves. It stops at once, and the box tells of
   nothing. Press the button again: it is clicked.
6. Flick it down hard until it moves past its start: it stops dead with `button 1` whole, and the
   line below says `at 0.0`. Click a button straight away: it is clicked.
7. Press a button and let go without moving: it is clicked, and the list stays.
8. Drag the red panel. The list stays, and the box says `draggable: drag start` and `drag`.
9. Drag the strip sideways: it moves, and the list stays. Drag it up or down: the list moves.
10. Drag the arrow about. It follows the pointer both ways, and flicked it coasts both ways.
11. Press the right button on a button and move: the list stays.
12. Flick the list, and turn the wheel over it as it moves: it stops and glides by the notch.
13. Run it again with `-screen scrolling`, put the pointer on the list at the left and drag it:
    nothing moves, as it does not ask for that.
14. Close the window. The command ends by itself within a second, having logged no error.

## Scrollbars

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen scrollbars`. At the left is a
   list of blue buttons with a dark bar in a gutter at its right, a grey thumb at the bar's top.
   Beside it is a column of coloured rows with a bar over its right edge, its thumb a small
   square. Then come a part of a large arrow with a thin bar at its right and one at its bottom,
   which do not cross, and a list with a dim bar. At the right a box says what the game is told.
2. Move the pointer onto the list's thumb: it turns lighter blue. Off it, onto a button: grey.
   Onto the bar below the thumb: the thumb is lighter blue again.
3. Press the thumb and move down a little: the list follows at once, and the thumb is dark blue
   and stays under the pointer. The box says `list's y thumb: down`. Move far off to the side, and
   on down: it still follows.
4. Move below the window's bottom edge and back up, still holding: the list stays at its end until
   the pointer is back on the thumb. Let go: the thumb is grey, and the box says
   `list's y thumb: up`.
5. Press the bar in its middle: the thumb's middle comes there at once, and the list with it. Move
   up, still holding: it follows. Let go.
6. Drag a button up and let go as the list moves: it coasts. Press the thumb meanwhile: the list
   stops, and moving the pointer moves it.
7. Drag the small square in the second column slowly to the bottom: the last rows come to the
   column's end just as the square does, and it is never shorter than it is wide.
8. Drag the arrow's two thumbs, and press beside them: the arrow moves each way by its own bar.
9. Move over the last list's bar and press it: nothing changes, and the box says nothing.
10. Turn the wheel over the list's bar: the list glides, and its thumb with it.
11. Drag the window's bottom edge down until every button shows: the list's bar goes. Drag it back
    up: it is there again, its thumb longer or shorter as the list is.
12. Close the window. The command ends by itself within a second, having logged no error.

## Inspection

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen inspection`. A window
   opens, 960 by 640 points. At its left is a box as wide as about a third of it, holding a
   sentence on several lines and under it a red panel at the left and a green one at the
   right.
2. Look at the right. Small text fills the rest of the window and does not flicker. It starts
   with `laid out in update`, whose number changes many times a second, and names a window, a
   screen of 960×640 and 1 px/unit, or as many as your display's scale.
3. Find the line that starts with `vertical id 1`. Below it, `in its window at` gives the box's
   left and top, 12 and 12, and its width and height in points.
4. Count the lines that name a visual. Each has a line `drew canvas entry` below it: one for the
   background, one for the box, one for the label, and one for each of the two panels.
5. Drag the window's right edge to the left and back. The numbers of the box's line follow its
   width as it changes, and `screen` follows the window's.
6. Close the window. The command ends by itself within a second, having logged no error.

## On Android: the safe area and the keyboard

This part needs an Android phone with a notch, such as the moto g06, its keyboard Gboard. Build
`cmd/uidemo` for it as [the gogpu plugin's guide](../../gogpu/docs/README.md#building-for-android)
says, its activity the fork's `org.gogpu.GoGPUActivity`, `sensorLandscape`, and install it. A phone
passes it no flag, so it shows the panels screen; for the last two steps, build it again with the
`-screen` flag's default `textfields`.

1. Start it, holding the phone with the notch at the left. The dark blue-grey background reaches
   every edge of the screen, the notch's strip included, while the panels start 12 points clear of
   that strip and end 12 points from the right edge.
2. Look at the top: the bar is 12 points from the screen's top edge, as the hidden status bar takes
   no room. Swipe down from the top edge: the status bar shows over the game for a moment, and the
   panels stay where they are.
3. Look at the bottom: the column, the grid and the box end 12 points above the navigation bar's
   strip, and the bar's handle lies over the background alone.
4. Turn the phone over, the notch at the right. Within a second the panels start 12 points from the
   left edge and end 12 points clear of the notch. Turn it back: they follow the notch again.
5. Start the `textfields` build and tap the field that reads `right to left`. The keyboard opens,
   and a few frames later the screen moves up until the field lies just above the keyboard's top,
   its caret showing. Type `hi`: it shows in the field as you type.
6. Tap the box at the right that lists what the game was told. The keyboard closes, and the screen
   comes back down to where it was, the field reading `right to lefthi`.
