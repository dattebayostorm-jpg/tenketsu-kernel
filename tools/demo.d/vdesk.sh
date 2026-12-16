# Task View + virtual desktops (src/w11_vdesk.c). Sourced by tools/demo.sh; screen is 1024x768.
# Desktop 1 already holds every app the demo opened, so the clean shots are on new desktops.
key esc; key esc; sleep 0.3
combo meta_l ctrl d; shot w11-vdesk-new                  # Desktop 2: the windows slide away, "Desktop 2" shows
sleep 1.2
launch "world clock"; launch converter; sleep 0.6
combo meta_l tab; sleep 1.0; shot w11-taskview-1         # two cards, the desktops bar with Desktop 2 outlined
key right; sleep 0.3; key ret; sleep 0.6; shot w11-taskview-enter   # arrow + Enter: that window comes to the front
combo meta_l ctrl d; sleep 1.2                            # Desktop 3
launch contacts; sleep 0.6
combo meta_l tab; sleep 1.0; shot w11-taskview-2
home; go 266 620; sleep 1.5; shot w11-taskview-peek       # hover Desktop 1: peek at its windows
drag 511 300 430 620; sleep 1.0; shot w11-taskview-drag   # drag the Contacts card onto Desktop 2
key esc; sleep 0.4
combo meta_l ctrl left; shot w11-vdesk-3                  # back to Desktop 2 (now three windows)
sleep 1.2
# clean up: close Desktop 3, the three apps and Desktop 2, so later steps run on Desktop 1 as before
combo meta_l ctrl right; sleep 0.4; combo meta_l ctrl f4; sleep 0.6
combo alt f4; sleep 0.3; combo alt f4; sleep 0.3; combo alt f4; sleep 0.3
combo meta_l ctrl f4; sleep 1.4
