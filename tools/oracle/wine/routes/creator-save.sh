# A tape.sh route: adds parts, paints, types a name, saves, edits again and saves a second
# creation, then turns the camera, for at least 10,300 ticks. Positions are for 1280x720. The
# game does not save a creature without a mouth, and the starting creature differs from one
# recording to the next, so mouths are dropped at three places near the middle of the stand.
R0=$(tick)
for p in "830 345" "800 365" "860 325"; do drag 188 151 $p; ticks 200; done   # mouths
click 132 42; ticks 150                        # the eyes tab
drag 300 151 840 315; ticks 200                # eyes
click 696 32; ticks 300                        # paint mode
click 1032 390; ticks 300                      # a coat
click 640 695; ticks 60                        # the name field
text Tapeworm; ticks 60; key Return; ticks 120
click 1140 703; ticks 400                      # save
shot saved
ls "$USERDIR/$CREATIONS/Creatures/"*.png >/dev/null 2>&1 || { echo "the creature was not saved"; return 1; }
click 899 437; ticks 200                       # close the message
click 584 32; ticks 300                        # back to build mode
click 783 703; ticks 200                       # undo
click 1140 703; ticks 300                      # save again: the game asks whether to replace
shot save-question
click 848 417; ticks 400                       # save as a new creation
shot saved-again
click 899 437; ticks 200                       # close the message
until [ "$(tick)" -ge $((R0 + 10300)) ]; do
  drag 1100 250 1000 280; ticks 300            # turn the camera
  drag 1000 280 1100 250; ticks 300
done
