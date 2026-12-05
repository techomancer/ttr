# Effects (section 10): each one undoable, kept to the selection, the
# sprite view's cell and the alpha lock.
new 6 6 indexed
fg 1
frect 2 2 2 2
fg 2
effect outline
expect
    ......
    ..22..
    .2112.
    .2112.
    ..22..
    ......
steps 2
undo
effect outline corners=1
expect
    ......
    .2222.
    .2112.
    .2112.
    .2222.
    ......
undo
effect outline where=inside
expect
    ......
    ......
    ..22..
    ..22..
    ......
    ......
undo
# Only in the selection.
select rect 0 0 3 6
effect outline corners=1
expect
    ......
    .22...
    .211..
    .211..
    .22...
    ......
undo
select none
# Only in the cell.
clip 0 0 3 3
effect outline corners=1
expect
    ......
    .22...
    .211..
    ..11..
    ......
    ......
undo
clip none
# Not where the alpha lock keeps clear pixels clear.
layer lockalpha 0 on
effect outline
expect
    ......
    ......
    ..11..
    ..11..
    ......
    ......
layer lockalpha 0 off
# Drop shadow.
fg 3
effect dropshadow
expect
    ......
    ......
    ..11..
    ..113.
    ...33.
    ......
undo
effect dropshadow x=-1 y=0 colour=bg
expect
    ......
    ......
    .011..
    .011..
    ......
    ......
undo

# Remove lone pixels: the neighbours' commonest takes the place.
new 5 5 indexed
fg 1
frect 0 0 5 5
fg 2
dab 2 2
dab 0 4
fg 3
dab 3 0
dab 4 0
effect removelonepixels
expect
    11133
    11111
    11111
    11111
    11111

# Replace colour and threshold, on the indices.
new 4 2 indexed
fg 15
frect 0 0 2 2
fg 2
frect 2 0 2 2
fg 2
bg 7
effect replacecolour
expect
    ff77
    ff77
undo
effect replacecolour to=clear
expect
    ff..
    ff..
undo
fg 3
bg 9
effect threshold
expect
    9933
    9933
undo
# Colour effects work on RGB and are mapped back to the palette.
effect invert
expect
    00dd
    00dd
undo
effect desaturate
expect
    ff22
    ff22

# Scale2x: a lone pixel becomes a block; the selected pixels lift.
new 6 4 indexed
fg 1
dab 1 1
select rect 0 0 2 2
effect scale2x
expect
    ......
    ......
    ..11..
    ..11..
undo
# A diagonal is kept a diagonal.
select none
new 6 6 indexed
fg 1
dab 0 0
dab 1 1
dab 2 2
effect scale2x
expect
    11....
    111...
    .111..
    ..111.
    ...111
    ....11

# RotSprite turns about the region's centre.
new 5 5 indexed
fg 1
frect 1 2 3 1
effect rotsprite angle=90
expect
    .....
    ..1..
    ..1..
    ..1..
    .....
undo
effect rotsprite angle=180
expect
    .....
    .....
    .111.
    .....
    .....
