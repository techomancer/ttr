# Brush transforms (section 4.1), from a cut brush; the handle moves
# with the pixels, so each test puts it back at the top left:
#   12.
#   3..
# Undo is the picture's: the brush keeps its transforms.
new 8 8 indexed
fg 1
dab 0 0
fg 2
dab 1 0
fg 3
dab 0 1
brush cut 0 0 3 2
brush handle 0 0
clear
brushop flipx
brush handle 0 0
dab 1 1
expect
    00000000
    00210000
    00030000
    00000000
    00000000
    00000000
    00000000
    00000000
undo
brushop flipx
brushop flipy
brush handle 0 0
dab 1 1
expect
    00000000
    03000000
    01200000
    00000000
    00000000
    00000000
    00000000
    00000000
undo
brushop flipy
brushop rot90
brush handle 0 0
dab 1 1
expect
    00000000
    03100000
    00200000
    00000000
    00000000
    00000000
    00000000
    00000000
undo
brushop double
brush handle 0 0
dab 1 1
expect
    00000000
    03311000
    03311000
    00022000
    00022000
    00000000
    00000000
    00000000
undo
brushop half
brushop outline 9
brush handle 0 0
dab 1 1
expect
    00000000
    00990000
    09319000
    00929000
    00090000
    00000000
    00000000
    00000000
undo
brushop trim
brush handle 0 0
dab 1 1
expect
    00000000
    00000000
    00310000
    00020000
    00000000
    00000000
    00000000
    00000000
