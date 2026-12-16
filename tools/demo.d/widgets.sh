# Widgets board (Win+W), Run box (Win+R) and the Win+X menu - src/w11_widgets.c
launch weather; sleep 5                                          # live weather for the board + taskbar button
combo meta_l w; sleep 1.2; shot w11-widgets-1
click 112 647; sleep 9; shot w11-widgets-2                       # News card: "Load headlines" (68k.news)
key esc; sleep 0.4
combo meta_l r; sleep 0.6; for k in n o t e p a d; do key $k; done; sleep 0.4; shot w11-run-1
key ret; sleep 1; shot w11-run-2                                 # notepad -> Text Editor
combo meta_l r; sleep 0.5; typ xyzzy; sleep 0.3; shot w11-run-error; key esc; sleep 0.3
combo meta_l x; sleep 0.6; for i in 1 2 3 4 5 6; do key down; done; sleep 0.4; shot w11-winx-1
key ret; sleep 1; shot w11-winx-2                                # Task Manager opened from the menu
key esc; sleep 0.3
