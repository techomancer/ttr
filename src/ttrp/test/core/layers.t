# Layers (section 7) in an indexed picture: covering, the screen door,
# order, merging, and undo of all of it.
new 6 4 indexed
fg 2
frect 0 0 6 4
layer new top
fg 5
frect 1 1 4 2
expect composite
    222222
    255552
    255552
    222222
# Half opacity is a screen door: the palette's colours only.
layer opacity 1 128
expect composite
    222222
    252522
    225252
    222222
layer hide 1
expect composite
    222222
    222222
    222222
    222222
layer show 1
layer opacity 1 255
layer new third
fg 7
dab 0 0
dab 2 1
expect composite
    722222
    257552
    255552
    222222
layer move 2 0
expect composite
    222222
    255552
    255552
    222222
undo
layer merge 2
expect
    7.....
    .5755.
    .5555.
    ......
expect composite
    722222
    257552
    255552
    222222
undo
undo
undo
undo
expect composite
    222222
    255552
    255552
    222222
# Deleting and getting it back.
layer delete 1
expect composite
    222222
    222222
    222222
    222222
undo
expect composite
    222222
    255552
    255552
    222222
redo
undo
layer flatten
expect
    222222
    255552
    255552
    222222
undo
expect composite
    222222
    255552
    255552
    222222
