# A tape.sh route: adds parts to the starting creature, moves and scales them, undoes and
# redoes, and turns the camera, for at least 10,300 ticks. Positions are for 1280x720. The
# starting creature differs from one recording to the next, so parts are dropped near the
# middle of the stand, where every starting creature has some body.
R0=$(tick)
drag 76 151 830 345; ticks 200                 # a mouth
click 132 42; ticks 150                        # the eyes tab
drag 188 151 840 315; ticks 200                # eyes
drag 840 315 860 300; ticks 200                # move what is there
hover 830 345; xdotool click --repeat 3 --delay 250 4; ticks 200   # wheel over the body
click 196 42; ticks 150                        # the legs tab
drag 76 151 830 380; ticks 250                 # a limb
click 455 42; ticks 150                        # the last tab
drag 76 151 850 340; ticks 250                 # a detail part
shot parts
until [ "$(tick)" -ge $((R0 + 10300)) ]; do
  drag 1100 250 1000 280; ticks 250            # turn the camera
  click 783 703; ticks 250                     # undo
  drag 1000 280 1100 250; ticks 250
  click 813 703; ticks 250                     # redo
done
