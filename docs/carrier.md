# The aircraft carrier

A ship of the Nimitz class that sails where you tell it, with four catapults, four wires, and a Super Hornet that uses them. It is made
together with [Iris](iris.md): the ship rides on the waves of Iris, and the pilots feel the deck that Iris shows.

There are no buttons for it on the page yet. It is commanded through the bus: these are the calls of the `fleetManager`.

| Call | What it does |
|---|---|
| `sailCarrier(name, latitude, longitude, heading, speedKt)` | Puts a carrier to sea. Again with the same name: a new course and speed. It keeps its course while somebody is on its deck or about to land |
| `spawnAtAirport` with the ship's name as the airport | Runway `1` to `4`: on that catapult. `deck`: parked. `onFinal`: about to land |
| `takeOff` of the aircraft | Spreads the wings, checks the controls, runs up, goes off the catapult, climbs away |
| `land` of the aircraft, with the ship's name | Flies round to the approach, hook down, onto the wires. Then it lifts the hook, folds its wings and taxis out of the way. If it misses the wires it goes round again |
| `moveElevator(name, number, down)` | Moves one of the two forward elevators |
| `remove(name)` | Takes the ship away |

Only models with a `<carrier>` element can use it. For now that is the F/A-18E, `fa18e`.

## How the wheels find the deck

The deck moves: it rises, falls, rolls and pitches with waves that only Iris knows. So TALOS asks Iris how high it is, with
`requestHatHot` of its `RequestManager`, as it does for [the ground](bus.md#the-ground-from-iris):

- **Under each wheel** that is near the deck, in every step.
- **At twelve spots of bare steel**, 15 times a second, whether anybody is there or not.
- **Beside the ship**, for the height of the sea. What is not well above that is no deck.

An answer is a few hundredths of a second old when it arrives, so a filter (`DeckSense`) works out from all of them how high and how steep the deck
is now, and how fast that changes. The wheels of the flight model stand on that plane: tyres and struts give, the nose goes down in the wires, and
on the catapult the aircraft is pulled by its launch bar.

Without Iris the ship lies still, 18.6 m above the sea.

Measured against the deck in Iris, in moderate waves: a standing aircraft keeps its wheels within 2 mm of it, and one that touches
down at 640 feet a minute is up to 7 cm in it, for less than half a second.

!!! note
    Iris has to have the deck of an aircraft that a host places by these answers *not* moved a second time. That is so since the version
    that has the model `cvn-68`.

## What others see

The ship is an `rpr.SurfaceVessel` of type 1.3.225.1.1.1.0, CVN-68. Its moving parts are articulated parts:

| Part | Station | Value |
|---|---|---|
| Forward elevators | `DeckElevator1`, `DeckElevator2` | Position: 0 up, 1 down |
| Blast deflectors | `JetBlastDeflector1`, `JetBlastDeflector2` | Position for catapults 1 and 2, extension for 3 and 4 |
| Shuttles | `Catapult1`, `Catapult2` | The same: 0 at the start, 1 at the end |
| Wires | `ArrestorWires1` to `3`, and extension of `1` for the fourth | How far it is pulled out |

The Super Hornet has gear with struts that give, a nose wheel that steers, a hook, a launch bar, folding wings, flaps, slats, ailerons, tailplanes,
rudders, a speed brake and a canopy.

## Limits

- The numbers of the ship and of the landing are from published sources or worked out from them, not from a manual.
- No crew on the deck, no optical landing system for a pilot of your own, no landing at night by other rules.
- An aircraft taxis by a fixed way from the wires to catapult 1. Who stands there blocks it.
