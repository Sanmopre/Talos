# The aircraft

Twelve types, from a glider that is happy at the speed of a car to an F-15 at twice the speed of sound. Each has its own flight model, its own limits and its own manners.

![The 3D models](images/models.jpg "The shapes on the page. Blue is friendly, red is opposing, gold is everybody else.")

| Aircraft | Kind | Speed, knots | Load, g | Up to, feet | What it is good for |
|---|---|---|---|---|---|
| F-16C Fighting Falcon | Fighter | 170 to 750 | 9 | 50,000 | Everything that is quick and tight |
| F-15C Eagle | Fighter | 170 to 750 | 8 | 55,000 | Speed and height, up to Mach 2 |
| A-4F Skyhawk | Fighter | 150 to 560 | 7 | 40,000 | Spins, falling leaves and hammerheads |
| F/A-18E Super Hornet | Fighter | 150 to 700 | 7.5 | 50,000 | Catapults and wires: it also [uses a carrier](carrier.md) |
| T-38A Talon | Trainer | 190 to 600 | 7 | 45,000 | Elegant aerobatics |
| P-51D Mustang | Warbird | 110 to 430 | 6.5 | 38,000 | Classic figures, and slow company |
| C-130H Hercules | Transport | 120 to 280 | 2.5 | 30,000 | Being escorted |
| Boeing 737-300 | Transport | 170 to 330 | 2.5 | 37,000 | Routes and holding patterns |
| Airbus A320 | Transport | 170 to 340 | 2.5 | 39,000 | The same, a little higher |
| Cessna 172P Skyhawk | Light | 55 to 150 | 3.5 | 13,000 | Towing the glider |
| Cessna 310R | Light | 85 to 210 | 3.5 | 16,000 | Two propellers, so one may fail |
| Schweizer SGS 2-33 | Glider | 38 to 95 | 3.5 | 14,000 | Silence |

The speeds, loads and heights are the limits that the pilots keep to. They are in the files in [models/](../models), and you can change them.

How much runway they need, in metres, at the sea and without wind. Heights make it more, wind from ahead makes it less.

| | F-16 | F-15 | A-4 | T-38 | P-51 | C-130 | 737 | A320 | C172 | C310 |
|---|---|---|---|---|---|---|---|---|---|---|
| Take-off | 670 | 630 | 720 | 1480 | 480 | 720 | 1440 | 1870 | 370 | 560 |
| Landing | 1890 | 1880 | 1270 | 1820 | 1560 | 1010 | 1700 | 2190 | 500 | 720 |

## Not everybody can do everything

Only the fighters, the trainer and the Mustang fly aerobatics. Some figures beyond the stall need a certain type: of these twelve, the Skyhawk is the one for a spin *and* a hammerhead. The **cobra** is in the list, but every pilot refuses it, since none of these aircraft
can turn its thrust.

You do not have to remember any of this. What an aircraft cannot do is grey in its menu, with the reason next to it.

## About the shapes

The 3D models are from [Tacview](https://github.com/Vyrtuoz/Tacview), by Frantz "Vyrtuoz" Raia and contributors. They have no paint. The Super Hornet borrows the shape of the F-15 for now. Instead, the colour tells you the side. Their flaps and rudders move, as the flight model moves them.

Tacview has no Cessna 310 and no Schweizer 2-33, so a Diamond DA42 and an ASK 21 stand in for them. The vehicles, ships, submarines and helicopters of [other programs](bus.md#flying-with-other-programs) have one shape for each kind.

From far away, aircraft are drawn larger than they are. Otherwise you would be looking at an empty sky.

## Corrections to JSBSim

Three of the flight models needed a little help:

- **F-16:** its yaw damper overruled the pilot's rudder, so the aircraft slipped through every turn. Now it does not.
- **C-130:** its engines push directly instead of through a propeller. JSBSim mistook thrust for power there and left almost nothing.
- **F-15:** the afterburner only lit when the throttle went to twice its normal range, so now it does.

The F-16 and the F-15 also begin with more fuel, enough for a long mock fight.

## Add your own

JSBSim has many more aircraft, and you can teach TALOS another one without writing code:

1. Copy the file in [models/](../models) that is closest to yours.
2. Name the JSBSim aircraft in it, and set its limits, its cruise and its DIS code.
3. List the moving parts, each with the JSBSim property that drives it.
4. Let the computer find out how to handle it: `build/tune submodules/jsbsim models/<id>.xml`. It flies the model many times and picks the settings of the autopilot.
5. Run `build/tests/flight_tests`, which flies your model through everything that the others can do.

For the last two steps you need to [build TALOS yourself](build.md).
