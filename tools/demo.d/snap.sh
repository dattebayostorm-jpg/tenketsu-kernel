# Snap (src/w11_snap.c): Win+arrows + snap assist, drag to a corner, the snap layouts flyout (Win+Z), the snap bar.
# Screen is 1024x768, work area 1024x720 (taskbar 48 px).
launch files; sleep 0.4
launch browser; sleep 0.6
combo meta_l left; sleep 0.8; shot w11-snap-assist                 # browser -> left half; snap assist fills the right half
click 663 130; sleep 0.6; shot w11-snap-1                          # first card (Files) -> right half
home; go 700 18; btn true; go 0 0; mv -20 -20; sleep 1.2; shot w11-snap-2a   # drag Files to the top-left corner: preview
btn false; sleep 1.5; shot w11-snap-2                              # dropped: top-left quarter
combo meta_l z; sleep 0.4; home; go 465 131; sleep 0.6; shot w11-snap-3     # Win+Z flyout, hovering a quarter zone
click 465 131; sleep 0.6; shot w11-snap-3b                         # picked: Files top-right, assist offers the top-left
click 700 600; sleep 0.4                                           # a click outside dismisses snap assist
launch browser; sleep 0.6
home; go 200 18; btn true; go 512 16; sleep 0.6; mv 0 1; sleep 0.4; go 496 51; sleep 1.2; shot w11-snap-4  # drag to the top centre: snap bar, 2/3 zone
btn false; sleep 1.5; shot w11-snap-5                              # browser in 2/3, assist in the right third
click 300 400; sleep 0.4
launch files; sleep 0.4; combo alt f4; sleep 0.4                   # tidy up: close Files, restore the browser
combo meta_l down; sleep 0.4
