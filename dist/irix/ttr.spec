product ttr
    id "To The Roots: window manager, desktop, terminal, commander, code editor, image viewer, pixel painter, compare tool, notepad and game"
    image sw
        id "ttr Software"
        version VERSION
        order 9999
        subsys wm default
            id "ttr Window Manager and Desktop"
            replaces ttr.sw.wm 0 VERSION
            exp ttr.sw.wm
        endsubsys
        subsys term default
            id "ttrt Terminal Emulator"
            replaces ttr.sw.term 0 VERSION
            exp ttr.sw.term
        endsubsys
        subsys commander default
            id "ttrc To The Roots Commander (tc)"
            replaces ttr.sw.commander 0 VERSION
            exp ttr.sw.commander
        endsubsys
        subsys code default
            id "ttrcode Code Editor"
            replaces ttr.sw.code 0 VERSION
            exp ttr.sw.code
        endsubsys
        subsys viewer default
            id "ttrv Image Viewer"
            replaces ttr.sw.viewer 0 VERSION
            exp ttr.sw.viewer
        endsubsys
        subsys paint default
            id "ttrp Pixel Painter"
            replaces ttr.sw.paint 0 VERSION
            exp ttr.sw.paint
        endsubsys
        subsys compare default
            id "ttrm Compare and Merge Tool"
            replaces ttr.sw.compare 0 VERSION
            exp ttr.sw.compare
        endsubsys
        subsys notepad default
            id "ttrn Notepad"
            replaces ttr.sw.notepad 0 VERSION
            exp ttr.sw.notepad
        endsubsys
        subsys game default
            id "ttrf Falling Block Game"
            replaces ttr.sw.game 0 VERSION
            exp ttr.sw.game
        endsubsys
    endimage
endproduct
