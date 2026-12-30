# Line of sight, radar and jamming

Nobody sees through a mountain. That goes for the pilots, their radars and the cameras. Radars and jammers are off until you use them, and other simulators can see their beams, as TALOS sees theirs.

## What pilots see

A pilot in a chase or a mock fight has to keep the rival in sight. Behind a mountain, a building or a line of trees, the rival is gone:

1. The pilot says **lost sight of red1**, and for ten seconds flies on as if red1 had kept its course.
2. After that it goes to where red1 was last, circles there a little higher, and looks for it.
3. As soon as nothing is in between any more it says **red1 in sight again**, and the chase goes on.

Within 1500 m a pilot always knows where the rival is. If one stays hidden for a minute, somebody reports by radio where it is now, so that a fight never stands still for ever. Formations are not affected: a wingman does not lose its leader behind a tree.

[Iris](iris.md) knows where mountains, buildings and trees are, and TALOS asks it a few times a second. Without Iris, only the curve of the earth hides anybody.

## Radar

Right-click an aircraft, and take **Sensors > Radar**.

![An F-16 searching with its radar while a rival locks on it](images/sensors.jpg "viper1 searches the sky ahead and has found three rivals. bandit has locked its radar on viper1, who has noticed.")

- **Search** sweeps the sky ahead from side to side. Whoever it finds gets green corners on the map, and new contacts of the other team are called out with bearing and distance.
- **Lock** stays on one of those that it sees. The other one notices, and says so. The lock breaks when the target leaves the sector, gets behind something or vanishes in noise for three seconds. Then the radar searches again.
- **Switch off** makes it quiet. A radar that is on can be heard from twice as far as it sees.

The F-16 and the F-15 have a good radar and the A-4 a small one. They hear the radars of others too, as does the C-130. On the map, dashed lines show from where: yellow for one that searches, red for one that is locked on. How far away it is, nobody can tell from that.

Large ones are seen from further away than small ones: an airliner at almost twice the distance of a fighter, a glider at two thirds of it.

You only see all this for the aircraft that you have selected, and only while there is something to see. **More > Ground** has a switch for it, **Radar**, with the other layers.

## Jamming

**Sensors > Jammer** makes noise against every radar of the other team that looks at the aircraft. They lose it, and only see the direction that the noise comes from. Close up, the echo is stronger than the noise, and they see it again: at about 15 km for an F-16 against another one.

Several can stand in one line: an F-16 behind a C-130 that jams, seen from the radar, is hidden as well.

## Say it

| To | Say |
|---|---|
| Search | "viper1, radar on" |
| Lock | "viper1, lock red1", "viper1, break lock" |
| Jam | "viper1, jammer on", "viper1, stop jamming" |
| Be quiet | "viper1, radar off" |

The [commander](commander.md) knows it too, as in "have the vipers find the red team with their radars".

## Cameras

In **More > Cameras**, **What Iris says** has two more lines: whom the camera **Sees**, and who is in the picture but **Hidden**, with the distance. It looks once a second, at the one that the camera follows and at the six nearest others.

!!! note "What it is not"
    - The numbers are round and made up, from the equations that stand in every textbook. They make a good exercise, and say nothing about real radars.
    - A lock only follows somebody. No missile is guided by it: [missiles](orders.md) are as simple as ever.
    - Radars do not mind the weather, the ground behind a target, or how fast it flies.
    - Trees and buildings only count where Iris has loaded them, which is around its cameras.

For your own programs, the objects are in [radars and jammers](bus.md#radars-and-jammers).
