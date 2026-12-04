# The drawing modes (indexed; the default palette's entries 0 to 15 are
# a grey range, black to white).
new 10 6 indexed
# A 3x2 brush cut from a clear picture: 5 5 . / . 6 6.
fg 5
line 0 0 1 0
fg 6
line 1 1 2 1
brush cut 0 0 3 2
clear
fg 1
# Matte: the brush's pixels; its clear ones are left out.
dab 5 3
expect
    0000000000
    0000000000
    0000550000
    0000066000
    0000000000
    0000000000
undo
# Color: the brush's shape in FG.
mode color
dab 5 3
expect
    0000000000
    0000000000
    0000110000
    0000011000
    0000000000
    0000000000
undo
# Replace: the whole rectangle; clear pixels clear.
mode replace
dab 5 3
expect
    0000000000
    0000000000
    000055.000
    0000.66000
    0000000000
    0000000000
undo
undo
# The right button paints the shape in BG.
mode matte
dab 5 3 right
expect
    55........
    .66.......
    ....00....
    .....00...
    ..........
    ..........

# Shade: up FG's range (left), down (right).
new 8 4 indexed
fg 4
clear right
brush square 3
mode shade
dab 2 1
expect
    45554444
    45554444
    45554444
    44444444
dab 2 1
dab 6 1 right
expect
    46664333
    46664333
    46664333
    44444444
undo
undo
undo
# Cycle: each dab the next entry of FG's range, round its end.
brush round 1
fg 14
mode cycle
line 0 0 5 0
expect
    ef012344
    44444444
    44444444
    44444444
undo
# Matte skips a cut brush's BG pixels; Replace paints them.
mode matte
fg 9
dab 0 0
bg 4
brush cut 0 0 2 1
brush handle 0 0
fg 2
dab 4 2
expect
    94444444
    44444444
    44449444
    44444444
mode replace
dab 0 3
expect
    94444444
    44444444
    44449444
    94444444

# Smear drags the picture's pixels along the stroke.
new 6 3 indexed
fg 2
clear right
fg 8
line 1 0 1 2
brush round 1
mode smear
free 1 1 4 1
expect
    282222
    288882
    282222
undo
# Smooth: each pixel the average of itself and its shown neighbours,
# to the nearest entry of FG's range.
mode smooth
brush square 3
dab 1 1
expect
    544222
    544222
    544222
undo
# Blend: half of FG (12) and half of the picture (2): 7.
mode blend
fg 12
dab 4 1
expect
    282777
    282777
    282777
