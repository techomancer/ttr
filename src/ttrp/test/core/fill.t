# Fills, filled shapes and gradients (section 4.3), the selection and
# lock alpha (indexed).
new 10 6 indexed
rect 1 1 6 4
fg 3
fill 3 2
fill 0 0
expect
    3333333333
    3111111333
    3133331333
    3133331333
    3111111333
    3333333333
undo
undo
undo
# A pattern: the brush tiled from the picture's corner.
fg 5
dab 0 0
fg 6
dab 1 1
brush cut 0 0 2 2
undo
undo
filltype pattern
frect 2 1 6 4
expect
    ..........
    ...6.6.6..
    ..5.5.5...
    ...6.6.6..
    ..5.5.5...
    ..........
undo
# Painting stays inside the selection.
filltype solid
brush round 1
fg 2
select rect 2 1 4 3
frect 0 0 10 6
expect
    ..........
    ..2222....
    ..2222....
    ..2222....
    ..........
    ..........
select ellipse 4 3 3 2 sub
expectsel
    ..........
    ..#.......
    ..........
    ..........
    ..........
    ..........
select none
undo
# Lock alpha: only where the layer is not clear.
fg 1
line 0 2 9 2
layer lockalpha 0 on
fg 7
frect 0 0 10 6
expect
    ..........
    ..........
    7777777777
    ..........
    ..........
    ..........
layer lockalpha 0 off
undo
undo
undo
undo
# A locked layer takes no paint.
layer lock 0 on
frect 0 0 10 6
expect
    ..........
    ..........
    ..........
    ..........
    ..........
    ..........
layer lock 0 off

# Filled shapes cover their outlines exactly.
new 10 6 indexed
fg 16
fellipse 4 3 4 2
fg 1
ellipse 4 3 4 2
expect
    ..........
    ..11111...
    .1ggggg1..
    1ggggggg1.
    .1ggggg1..
    ..11111...
undo
undo
fg 16
fpoly 0 0 9 0 0 5
expect
    gggggggggg
    ggggggggg.
    ggggggg...
    ggggg.....
    ggg.......
    g.........
undo
# Contour: from the edge (FG's range's first entry) inwards.
filltype gradient contour none
fellipse 4 3 4 2
expect
    ..........
    ..ggggg...
    .gjooojg..
    gjqtvtqjg.
    .gjooojg..
    ..ggggg...

# Gradients through a range (2 to 4), ordered or not; FG to BG when
# FG is in no range.
new 10 8 indexed
ranges
range 2 4
fg 2
filltype gradient v ordered
frect 0 0 10 8
expect
    2222222222
    2322222223
    3233323232
    2333233323
    4333433343
    3433343434
    4344444443
    4444444444
undo
filltype gradient v none
frect 0 0 10 8
expect
    2222222222
    2222222222
    3333333333
    3333333333
    3333333333
    3333333333
    4444444444
    4444444444
undo
filltype gradient line ordered 0 0 9 0
frect 0 0 10 8
expect
    2233334344
    2223333444
    2233334344
    2223233434
    2232334344
    2223333434
    2233334344
    2223233434
undo
filltype gradient radial none 0 0 9 0
frect 0 0 10 8
expect
    2223333444
    2223333444
    2233333444
    3333333444
    3333334444
    3333344444
    3333444444
    4444444444
undo
fg 7
bg 9
filltype gradient h ordered
frect 0 0 10 2
expect
    7797999999
    7777797999
    ..........
    ..........
    ..........
    ..........
    ..........
    ..........
