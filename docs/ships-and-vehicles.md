# Ships and ground vehicles

Warships, tankers, tanks and trucks sail and drive next to your aircraft. Each has a crew that does what you ask, keeps clear of the others, and copes when something breaks.

![A frigate near Gibraltar without electricity, with its gauges on the right](images/ships.jpg "A frigate that has just lost its electricity. The crew is starting the generators again.")

## Add one

- **Right-click the map** where it shall be and choose it under **Ships, vehicles**.
- Or open **More > World > Ships and vehicles**, which puts it in the middle of the view.

![The dialog](images/ships-dialog.jpg "The dialog under More > World. Civilian ships are folded away in it.")

Ships need water and vehicles need land. If a place does not suit, the page says why.

| Ships | Top speed | | Vehicles | Top speed |
|---|---|---|---|---|
| F-100 frigate | 28 kt | | M1A2 tank | 67 km/h |
| Serviola patrol ship | 19 kt | | BTR-80 carrier, which also swims | 80 km/h |
| Container ship | 24 kt | | HMMWV | 113 km/h |
| General cargo ship | 15 kt | | HEMTT cargo truck | 96 km/h |
| Crude oil tanker | 15 kt | | Car | 160 km/h |
| Ferry | 23 kt | | | |
| Fishing boat | 11 kt | | | |
| Harbour tug | 13 kt | | | |
| Sailing yacht | 9 kt | | | |

## Give orders

Right-click one, on the map or in the list, or choose it and press **Orders**.

| Under | What it can do |
|---|---|
| **Go** | Heading and speed, speed alone, a route, go to a place and stay, follow somebody, stop, and for ships anchor |
| **On board** | Turn the turret, lights, blackout lights, hatch, and AIS |
| **Failures** | Let something break, or repair everything |
| **Aircraft** | Only with aircraft chosen: what they can do about it, such as circling over it or flying past |

- A tanker takes kilometres to stop and turns slowly. A tank turns on the spot. Give them time.
- Vehicles that follow somebody drive in the same tracks, one behind the other. Behind a ship, others keep their station.
- Ships give way to each other as the rules of the sea want, and keep off the land. Vehicles go round each other, and stop before deep water and cliffs.
- The turret is only there to be seen. It stays on its bearing however the hull turns, and does not fire.

The [commander](commander.md) knows them too: "send the frigate to 36 north 6 west", "let the trucks follow the tank", "thirty ships around the strait".

## What is going on inside

Choose one, and the panel on the right shows its systems. Open one to see its gauges. What is wrong turns red.

![A column of vehicles, with the engine of the first one](images/vehicles.jpg "The first tank of a column. Its turret stays on its bearing.")

| Break this | And this happens |
|---|---|
| Engine | It stops for good. A frigate sails on with its other shaft, a truck does not |
| Fire | The crew shuts the engine down and puts it out |
| Fuel leak | The tanks run dry |
| Steering | It goes round in circles, and the crew slows down |
| Electricity | Lights, radar and turret are off. A ship starts its generators again |
| Hole in the hull | Water comes in, the ship lists and sits deeper. The pumps and the crew cope with one hole. Several can sink it |
| Track or tyre, brakes, coolant | A tank with one track stands. The engine gets hot, and then fails |

## Civilian ships

**More > World > Ships and vehicles > Civilian ships** fills the sea.

![Civilian ships in the Strait of Gibraltar](images/traffic.jpg "Forty-five simulated ships in the Strait of Gibraltar.")

**Simulated.** Say how many, up to 150, and how far around the view. Cargo ships and tankers pass through, ferries cross, fishing boats work slowly, yachts wander. They keep off the coast and
out of each other's way, and all have a name, a port to go to and a radio identity (MMSI) that is not real.

**Real ones.** Ships tell each other who and where they are by radio, with AIS. TALOS can listen to a receiver and shows those ships live. It begins with the
[open receiver network of the Norwegian Coastal Administration](https://www.kystverket.no/en/sea-transport-and-ports/ais/access-to-ais-data/): free, without an account, and only for Norwegian waters. Look at the
coast of Norway first, then press **Show them around here**. It is off until you do, because it needs the internet.

For other waters, use a receiver of your own, or a service that sends the same lines (NMEA 0183, `!AIVDM`). Name it under `aisFeed` of `surfaceManager` in
[config/talos.yaml](../config/talos.yaml):

```yaml
aisFeed: {kind: tcp, host: 192.168.1.20, port: 10110} # connects to a receiver
aisFeed: {kind: udp, host: "", port: 10110}           # waits for what a receiver sends to this computer
```

Civilian ships are in no list, as there can be many. The line at the top says how many there are, and a click on one tells who it is.

!!! warning "Not for navigation"
    Real ships are shown some seconds late, and only those that a receiver hears. The Norwegian network leaves out small fishing boats and pleasure craft.

## In Iris

They go to [Iris](iris.md) as `rpr.SurfaceVessel` and `rpr.GroundVehicle`, with everything that moves: turret, gun, rudder and radar.

![A frigate, a tank, a tanker and a carrier in Iris](images/ships-iris.jpg "In Iris, with the simple models from TALOS. The turrets point where they were told.")

Iris has no 3D models of its own and shows cubes instead. Simple ones come from here:

```sh
node tools/iris-models.js <the modelsPath of Iris>
```

Then add the lines that it prints to `entity_mappings.yaml` of Iris. With [Iris connected](iris.md#connect-them), vehicles also follow the ground that Iris knows. Without it the ground is flat.

## At every start

`surfaceManager` in [config/talos.yaml](../config/talos.yaml) has what TALOS begins with:

```yaml
startTraffic: {latitudeDeg: 36.0, longitudeDeg: -5.5, radiusKm: 30, ships: 40}
startAisArea: {on: false, latitudeDeg: 59.0, longitudeDeg: 10.5, radiusKm: 50}
scenario:
  - {name: navarra, model: frigate, latitudeDeg: 36.0, longitudeDeg: -5.6, headingDeg: 90, speedKt: 15, team: blue}
```

!!! note "What it does not do"
    - Nobody fires, and nothing harms a ship or a vehicle but what you break.
    - Vehicles know no roads. They drive straight to where you send them, and round what is in the way.
    - Coasts are right to within a few hundred metres. A quay or a narrow river mouth can count as land.
    - Ships do not run into harbours or berth.

For your own programs, the objects are in [ships and vehicles on the bus](bus.md#ships-and-vehicles).
