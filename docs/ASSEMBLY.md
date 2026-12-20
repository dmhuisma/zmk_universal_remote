# Assembly

![Exploded view](images/assembly_exploded.png)

## Print

Export each part as an STL from [`case/universal_remote_case.sc`](../case/universal_remote_case.sc).

| Part | Material | Orientation |
|---|---|---|
| Cover | PETG, textured PEI | face-down |
| Back plate | PETG, textured PEI | landing-down |
| Spring plate, D-pad part | PETG | board side down |
| Centre cap | PETG | top-down |
| 4 pegs | PETG | head down |
| 6 caps | PETG, icons in a second colour (AMS) | top-down (icons are the first 0.4 mm) |
| IR window, TSOP plug | clear resin | |
| ALS plug (optional) | clear resin | |

Settings: 0.4 mm nozzle with 0.2 mm layers, or a 0.2 mm nozzle with 0.1 mm layers for a better result. The prototype was printed with the 0.2 mm nozzle. For the 6 caps, the 0.2 mm nozzle is recommended: it prints the icons more precisely.

PLA can be used instead of PETG, but it hasn't been tested. The spring plate and the D-pad hinge set how the buttons spring back and how hard they press, so the buttons may feel different, or the parts may not hold up.

## Parts

- 2 × M3 × 10–12 socket head screws
- 2 × M3 short heat-set inserts (hole Ø4.1 × 4.5 deep)
- 4 × M2 × 8 screws
- CA glue
- Flat LiPo, up to 30 × 57 × 5 mm, soldered to the board. The full theoretical battery size has not been tested, I only had smaller ones on hand.
- The display and the wire harness it comes with

## 1. Inserts

Heat-set the two M3 inserts into the bosses at the tail of the cover.

## 2. Glue the key parts

![Key parts](images/assembly_1_keys.png)

**CA:**
- each cap onto its spring-plate hub, with the plunger in the hole and the key in the slot;
- the centre cap onto the D-pad hub;
- the 4 pegs into the D-pad segment undersides.

## 3. Cover face-down

![Cover face-down](images/assembly_2_cover.png)

1. IR window: drop it in behind the nose and push it forward into the opening. No glue; the board holds it.
2. Dry-fit the D-pad part on its 4 posts and the spring plate on its 6 pins. Both should slide on freely.
3. **CA:** lift each part off, add small drops on the side that faces the cover, put it back and hold it until the glue sets.
   - D-pad part: on the 4 corner pieces only.
   - Spring plate: on the frame only.
   - Keep CA off the arms, the hinge bars and the segments.

ALS plug (optional, probably not needed): push it up the light-sensor tube from the inside.

## 4. Display and board

![Display and board](images/assembly_3_board.png)

1. Plug the harness into the display.
2. Lay the display glass-down in its pocket.
3. Pass the harness through the board's display notch and plug it onto J1, on the back of the board.
4. Lower the board onto the posts.

## 5. Back plate

![Back plate](images/assembly_4_back_plate.png)

1. **CA:** the TSOP plug into its opening, from the inside.
2. The battery sits in the bay between the two end ribs.

## 6. Close

![Close](images/assembly_5_close.png)

1. Set the back plate on 1.5 mm toward the tail, drop it in, then slide it toward the nose until the hooks engage.
2. Fit the 2 M3 screws at the tail. Nudge the plate into line while you start them.
3. Fit the 4 M2 screws. They go through the back plate and the board into the display standoffs.
