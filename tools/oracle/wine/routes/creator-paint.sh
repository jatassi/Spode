# A tape.sh route: adds a mouth and eyes, then paints the creature with one coat after
# another and turns the camera, for at least 10,300 ticks. Positions are for 1280x720.
R0=$(tick)
drag 76 151 775 390; ticks 200                 # a mouth onto the head
click 132 42; ticks 150                        # the eyes tab
drag 76 151 800 330; ticks 200                 # eyes
click 696 32; ticks 300                        # paint mode
shot paint
until [ "$(tick)" -ge $((R0 + 10300)) ]; do
  for y in 175 283 390 498; do
    for x in 884 1032 1180; do click $x $y; ticks 200; done
    drag 150 600 260 620; ticks 200            # turn the camera
  done
  click 1234 580; ticks 200                    # the next page of coats
done
