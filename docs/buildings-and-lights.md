# Buildings and lights

Switch off a town. Close a runway for the night. Bring a building down, and put it back up. All of this happens in the picture of [Iris](iris.md), and you do it from the map.

## One place

Right-click the map where you want something to happen.

![The menu of a place, with the building that stands there and the lights around it](images/lights.jpg "A blackout of 5 km, and the house in the middle of it.")

If a building stands there, the menu shows its name, how high it is, how many floors it has and when it was built, as far as the land that Iris has loaded knows.

| Choose | What it does |
|---|---|
| **Building** | **Damaged**, **Collapsed** or **Intact**. It is only there if Iris has such a version of this building |
| **Lights > City around here** | Windows and street lamps within 200 m to 20 km: off, very dim, dim or on |
| **Lights > Back to normal here** | Ends the areas that you have made around this place |
| **Lights > Whole airport**, or one of its runways | The lights of the airport you clicked on, all of them or one part, such as the PAPI |

A dotted circle on the map shows where the lights of the city are off or dim. The lights of airports and the red warning lights on masts stay as they are, as those have their own switches.

## Everywhere

Open **More > World > Buildings and lights**.

![The dialog for all buildings and lights](images/lights-dialog.jpg "What is dark and what is damaged, in one place.")

- **City lights**, **Airport lights** and **Warning lights** change all lights of a kind at once.
- Below them are the places with lights of their own. **End** brings one back, and **All lights back to normal** brings back everything.
- **Explosion damage** decides whether explosions harm the buildings near them. It is on at first: a missile damages what it hits, and a second one brings it down.
- Every damaged building is in the list, each with **Repair**.

The news and Talos tell you when a building is hit.

## Say it

Talos understands "blackout in Sevilla", "blackout here", "lights off at Sevilla airport", "end the blackout" and "repair all buildings". "Here" is the middle of your view. The [commander](commander.md) can do it too.

## What it needs

Iris with interface version 1.4 or later, [connected](iris.md#connect-them). Without it these entries are not in the menu. The buildings and the lights come from the 3D land that Iris has loaded, so what you can click on depends on that.

!!! note "What it does not do"
    - The map on the page has no buildings and no lamps. Only the circles show there.
    - There is room for 16 areas.
    - Iris keeps all of this only while it runs. Once it starts again, everything is lit and intact.
    - Pilots do not mind. They land on a dark runway as they do on a lit one.
    - The lights of an airport are only there while Iris has that airport loaded.
