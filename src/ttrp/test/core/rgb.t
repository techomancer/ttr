# RGB pictures: the palette is the swatches; ranges, shade and dithered
# gradients work from it the same. Pixels show as the entry they equal.
new 8 4 rgb
fg 3
frect 0 0 8 4
mode shade
fg 3
brush square 2
dab 1 1
dab 5 1 right
expect
    33333333
    34433223
    34433223
    33333333
mode matte
brush round 1
# A gradient through the grey range, dithered: entries only.
filltype gradient h ordered
fg 0
frect 0 2 8 2
expect
    33333333
    34433223
    02569adf
    02478bdf
undo
# Not dithered: smooth colours between the entries.
filltype gradient h none
frect 0 2 8 2
expect
    33333333
    34433223
    0??????f
    0??????f
undo
# A colour that is no swatch.
filltype solid
fg x102030
dab 0 3
expect
    33333333
    34433223
    34433223
    ?3333333
undo
# Replace with a clear colour erases.
fg x00000000
mode replace
dab 7 0
expect
    3333333.
    34433223
    34433223
    33333333
# The wand with a tolerance, from a 4 (68, 68, 68): 3 is 17 away, 2
# is 34.
select wand 1 1 10
expectsel
    ........
    .##.....
    .##.....
    ........
select wand 1 1 20
expectsel
    #######.
    #####..#
    #####..#
    ########
