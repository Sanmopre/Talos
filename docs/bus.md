# On the sen bus

This page is for you if you write programs. [sen](https://github.com/airbus/sen) is the network on which everything here meets: each aircraft is an object that others can find, read and command. The
page and the commander have no other way in, so whatever they can do, your program can do too.

Below is what the fleet publishes, and how to command it. The full interface, with every field, is in
[talos.stl](../talos/stl/talos/talos.stl) and [types.stl](../talos/stl/talos/types.stl). The names of the buses are the
ones of [config/talos.yaml](../config/talos.yaml), where [each can be changed](#choosing-the-buses).

| Bus | Object | Class | What |
|---|---|---|---|
| `ig.result` | one for each aircraft, with its name | `rpr.Aircraft` | The aircraft for image generators and other simulations |
| `ig.result` | `flare_<n>` | `rpr.Expendables` | A burning flare, for as long as it burns |
| `ig.result` | `missile_<n>`, `bullet_<n>` | `rpr.Munition` | A missile or a bullet, for as long as it flies |
| `ig.result` | `detonationManager` | `base.MunitionEventSource` | Explosions, as events |
| `ig.result` | `<aircraft>_iff` | `rpr.NatoIFFTransponder` | [The transponder](#transponders) of an aircraft |
| `ig.result` | `<aircraft>_radio`, `talos_<six letters>_radio` | `rpr.RadioTransmitter` | [The radio](#the-radio-net) of an aircraft, and the one of the room |
| `talos.aircraft` | one for each aircraft, with its name | `talos.SmartAircraft` | Instruments, task and commands |
| `local.contacts` | one for each platform of another program, with its name | `talos.Contact` | What it is, who publishes it, and where it is. Only within this program |
| `talos.control` | `fleetManager` | `talos.FleetManager` | Adding and removing aircraft, weather, time of day, explosions |
| `talos.control` | `commandManager` | `talos.CommandPost` | Orders in plain language |
| `talos.control` | `cameraManager` | `talos.CameraManager` | Making, changing and removing cameras for Iris |
| `talos.control` | `videoManager` | `talos.VideoManager` | [The live video of Iris](#live-video-from-iris) |
| `ig.env` | one for each camera, with its name | `iris.FreeView`, `iris.AttachView`, `iris.GimbalView` | The cameras that Iris shows |
| `ig.env` | one for each sensor, with its name | `iris.ElectroOpticSensor`, `iris.InfraredSensor` | What the cameras see through |
| `ig.env` | `talos_weather`, `talos_sea`, `talos_fog`, `talos_clouds_1` to `_3`, `talos_metoc` | `netn.Weather`, `netn.WaterSurface`, `netn.TroposphereLayer`, `netn.Service` | [The weather](#the-weather-and-the-time) |
| `ig.env` | `talos_time` | `ig_interface.CelestialSphere` | [The time of day](#the-weather-and-the-time) |
| `talos.control` | `radioManager` | `talos.RadioManager` | [The radio net](#the-radio-net): speaking and hearing |
| `talos.control` | `recordingManager` | `talos.RecordingManager` | [Recording and playing](#recordings) |
| `talos.control` | `heightManager` | `talos.HeightManager` | [Heights of the ground from files](map.md#heights-without-internet), for the page |

## Choosing the buses

Every bus is a setting of an object in [config/talos.yaml](../config/talos.yaml), which sen reads. A bus is written
`<session>.<bus>`. All of them have to be there: sen does not start without one, and says which is missing.

| Object | Setting | Direction | What | As it comes |
|---|---|---|---|---|
| `fleetManager` | `bus` | out | `fleetManager` itself | `talos.control` |
| | `aircraftBus` | out | `talos.SmartAircraft` | `talos.aircraft` |
| | `entityBus` | out | `rpr.Aircraft` | `ig.result` |
| | `effectBus` | out | Flares, missiles and bullets | `ig.result` |
| | `detonationBus` | out | `detonationManager` | `ig.result` |
| | `contactBus` | out | `talos.Contact` | `local.contacts` |
| | `platformBus` | in | The platforms of other programs | `ig.result` |
| | `terrainBus` | in | The `RequestManager` and the `AirportManager` of Iris, which know the ground and the runways: the `publishBus` of its configuration | `iris.control` |
| | `signalBus` | both | Transponders and radios, ours and those of other programs | `ig.result` |
| | `radioBus` | out | `radioManager` | `talos.control` |
| | `environmentBus` | out | The weather and the time of day | `ig.env` |
| | `recordingBus` | out | `recordingManager` | `talos.control` |
| | `recordedBuses` | in | What a recording holds: everything on these buses | `[ig.result, talos.aircraft]` |
| | `controlBus` | in | sen's web server, the `controlBusName` of `jsonrpc`, which has to see the fleet leave before a recording plays | `local.jsonrpc_control` |
| `commandManager` | `bus` | out | `commandManager` itself | `talos.control` |
| `cameraManager` | `bus` | out | `cameraManager` itself | `talos.control` |
| | `viewBus` | out | The cameras and sensors for Iris | `ig.env` |
| | `irisBus` | in | What Iris answers: the `publishBus` of its configuration | `iris.control` |
| `videoManager` | `bus` | out | `videoManager` itself. The page looks for it on the `cameraBus` of `pageManager` | `talos.control` |
| | `irisBus` | in | The video streams of Iris: the `publishBus` of its configuration | `iris.control` |
| `pageManager` | `bus` | out | `pageManager` itself | `local.talos_page` |
| | `controlBus` | in | sen's web server, the `controlBusName` of `jsonrpc` | `local.jsonrpc_control` |
| | `fleetBus` | in | `fleetManager`, for the page: the same as its `bus` | `talos.control` |
| | `commandBus` | in | `commandManager`, for the page: the same as its `bus` | `talos.control` |
| | `cameraBus` | in | `cameraManager`, for the page: the same as its `bus` | `talos.control` |
| | `heightBus` | in | `heightManager`, for the page: the same as its `bus` | `talos.control` |
| `heightManager` | `bus` | out | `heightManager` itself, which gives the page [heights from files](map.md#heights-without-internet) | `talos.control` |

- The web page, the commander and `tools/play.js` need no settings of their own. They read `fleetBus`, `commandBus`,
  `cameraBus` and `heightBus` from `buses.json`, which is served with the page, and the other buses from `fleetManager`.
- `aircraftBus` and `entityBus` have to differ, and so do `contactBus` and `platformBus`: both have objects of the same names.
- Iris has the buses that it listens to in its own configuration. Change them there too.

## The weather and the time

The weather goes out in the objects of [NETN-METOC](https://github.com/AMSP-04/NETN-FOM), the weather module of the NATO Education and Training Network, so any program that knows them can
follow it. None has a `geoReference`: they hold for the whole world.

| Object | Property | What |
|---|---|---|
| `talos_metoc` | `serviceType` | `simulated`. The others name it in `serviceId` |
| `talos_weather` | `wind` | `direction` in degrees, where it comes from, and `horizontalSpeed` in m/s |
| | `precipitation` | `noPrecipitation`, `rain`, `snow` or `hail`, and mm/h |
| | `visibilityRange` | Metres. Empty in clear air |
| `talos_sea` | `seaState` | 0 to 9 on the scale of Douglas |
| `talos_fog` | `layer`, `haze`, `visibilityRange` | From 0 up to the top of the fog, the kind `fog` or `none`, and metres |
| `talos_clouds_1` to `_3` | `layer`, `cloud` | Base and thickness in metres, the kind, and the cover in percent. `noCloud` in one that is not used |
| `talos_time` | `currentTime`, `frozen` | UTC, once a second while it runs, and at once when it is set |

- All of them are there all the time, also in clear weather. That is how a receiver knows that the sky is meant to be clear.
- NETN gives heights above mean sea level. TALOS and Iris count from the ellipsoid, as `rpr.Aircraft` does, and take the two as the same. In Europe
  they differ by about 50 m, which nobody sees on a cloud.
- The turbulence is only in `fleetManager`, because NETN has nothing for it.

## The aircraft: `rpr.Aircraft`

| Attribute | What it holds |
|---|---|
| `entityType`, `alternateEntityType` | The DIS type from the model file, such as 1.2.225.1.3.0.0 for the F-16C |
| `entityIdentifier` | Site 1, application 1, and a number that counts up |
| `marking` | The name, up to 11 characters |
| `forceIdentifier` | `friendly` for blue, `opposing` for red, `neutral` for the others |
| `spatial` | Position, attitude, velocity, acceleration and rotation, always as `SpatialRVW`. A new one for every aircraft in every cycle, 60 times a second: see [Smooth in the picture](#smooth-in-the-picture) |
| `articulatedParametersArray` | Every moving part: rudder, ailerons, flaps, gear, propellers... Smoothed: see [Moving parts](#moving-parts) |
| `propulsionSystemsData`, `powerPlantOn`, `afterburnerOn` | The engines |
| `flamesPresent`, `smokePlumePresent` | While an engine burns |
| `damageState` | `moderateDamage` while something burns, `slightDamage` with a failed engine or a damaged wing, else `noDamage` |
| `trailingEffectsCode` | `smallTrail` while fuel leaks out |
| `navigationLightsOn`, `antiCollisionLightsOn`, `formationLightsOn`, `landingLightsOn` | The lights. The landing lights go on with the gear |

### Smooth in the picture

An image generator such as Iris extrapolates each position from the moment that it notices it, as it cannot know when it was sent. That is up to a frame
later, or 4 m at 250 m/s. With a position now and then, each aircraft has such an error of its own, which stays until its next one, and wingmen drift about by
metres. So all aircraft send in every cycle, together: what is left is the same for all of them, and the smoothing of the receiver takes the rest away.

A second program that dead reckons like Iris, at 50 frames a second, sees a wingman 25 m from its leader about 1 mm out of place in straight flight and 3 cm at
most in a turn. Before, it was 1 m, and up to 5 m.

- One thing no sender can prevent: sen sends each aircraft in a message of its own, about 0.06 ms from the first to the last with two and 0.13 ms with
  twenty. A frame that begins in between sees some aircraft a cycle behind. That is rare, but if the frames keep in step with the cycles, it can happen again
  and again for a while. Then the wingman stands off by half a metre at 50 frames a second, and by up to a whole cycle, 3.5 m at 210 m/s, at 60.
- With `freqHz: 120` for `simulation` in `config/talos.yaml` the aircraft send twice as often. That halves such an offset, and helps an image generator whose frames drift against the
  60 Hz, for half as much processor time again and larger recordings.
- Flares and missiles do the same. A bullet flies straight on, so it sends its position once.

### Moving parts

In rough air the pilots and flight control systems correct up to 30 times a second, and a stuck surface or the flaps of an F-16 move at once. An image
generator shows that as trembling and jumps. So what is sent follows the real position as if on a soft spring that does not swing: about 0.2 s behind,
with quick corrections evened out, and exact as soon as the part rests. Rolling in, pulling and slower corrections still show.

- Only what is seen is smoothed. The aircraft fly with the real positions.
- The rudder of the F-16 still swings to and fro in strong turbulence, two to three times a second. JSBSim's model of its flight control system flies it so.

## Recordings

`recordingManager` has the methods `record()`, `play(path)` and `stop()`, and says in `state`, `path`, `seconds` and `length` what
it is doing. The setting `recordingFolder` of `fleetManager` is where recordings go.

- They are ordinary sen archives, made by sen's own recorder. `sen archive info <folder>` tells what is in one, and
  `sen replay <folder>` plays it without the fleet.
- Playing puts the objects of a recording on the buses that they were recorded from, so Iris sees them like live ones. Their times
  are moved to now, so that receivers extrapolate correctly.
- While a recording plays, the aircraft, flares, shots and `detonationManager` of the live fleet are off the buses, because the
  recording may have the same names. What other programs publish stays.
- Objects that run a program, such as `fleetManager` or those of sen itself, are left out when playing.
- Aircraft of a fleet with another version of `talos.SmartAircraft` are shown as platforms of another program.

## Flares: `rpr.Expendables`

Type 8.2.225.2.1.0.0. A flare leaves the aircraft to the left or right, is slowed down by the air, falls, and disappears
after five seconds. Nothing in the simulation reacts to it.

## Missiles and bullets: `rpr.Munition`

Visual effects as in a video game. The numbers are made up, nothing about them is worked out, and nobody is harmed.

| | Missile | Bullet |
|---|---|---|
| Type | 2.1.225.1.1.3.0, which Iris has a model for | 2.1.0.2.0.0.0, of no particular type |
| Moves | Straight at where its target is now, at 500 m/s | Straight ahead, at 900 m/s |
| Ends | At the target, at the ground, or after 30 seconds, always in an explosion | In an explosion when it comes within 8 m of somebody or reaches the ground; otherwise it disappears after 2 seconds |

Their `munitionDetonation` has `heHitMedium` for a missile and `heHitSmall` for a bullet, the shot in `munitionObjectIdentifier`,
who fired in `firingObjectIdentifier`, and who was reached, if anyone, in `targetObjectIdentifier`.

## Shots: `weaponFire`

An event of the `rpr.Aircraft` that fires, on the `entityBus`: one for each missile, and one for each whole burst of bullets.

| Field | Missile | Burst of bullets |
|---|---|---|
| `eventIdentifier` | The aircraft, and a number that counts its salvos. The `munitionDetonation` has the same | The same number for all its bullets |
| `firingLocation`, `initialVelocityVector` | of the missile | of the first bullet |
| `firingObjectIdentifier` | the aircraft | the aircraft |
| `munitionObjectIdentifier` | `missile_<n>` | empty, since there are many |
| `quantityFired`, `rateOfFire` | 1, 0 | the number of bullets, 600 a minute |
| `targetObjectIdentifier` | the target | empty |

## Explosions: `munitionDetonation`

An event of `detonationManager`, with the fields of the RPR FOM. The class comes from Iris.

| Field | Two aircraft collide | An aircraft hits the ground | `detonate` was called |
|---|---|---|---|
| `detonationLocation` | halfway between them | where it hit | the place asked for |
| `detonationResultCode` | `entityImpact` | `groundImpact` | `heHitSmall`, `heHitMedium` or `heHitLarge` |
| `firingObjectIdentifier` | the first aircraft | the aircraft | empty |
| `targetObjectIdentifier` | the second aircraft | empty | empty |
| `finalVelocityVector` | of the first aircraft | of the aircraft | zero |
| `munitionType` | empty, no munition is involved | empty | 2.0.0.0.0.0.0, a munition of no particular type |

Aircraft that crash are removed from both buses. An explosion that was asked for harms nobody. Two aircraft count as
colliding when their centres are nearer than a quarter of their wingspans added together. In its first two seconds an
aircraft cannot be hit.

## Showing it in Iris

The fleet and Iris find each other through sen's `ether` transport, which Iris loads already. Take the comment signs from the
lines about it in [config/talos.yaml](../config/talos.yaml), and start both programs. The queries that Iris needs are in its
own configuration already:

```sql
SELECT rpr.BaseEntity FROM ig.result
SELECT base.MunitionEventSource FROM ig.result
```

### Cameras

`cameraManager` publishes the cameras that Iris shows. The [web page](iris.md#cameras) makes them, and so can any program,
with the methods below. The interface is in [cameras.stl](../talos/stl/talos/cameras.stl), and the settings are the ones of Iris' own
classes, copied unmodified into [iris/stl](../iris/stl/iris) from Iris with interface version 1.1.

| On `cameraManager` | What |
|---|---|
| `setCamera`, `removeCamera` | Adds a camera or changes the one with that name, and takes it away. The kind is a `FreeCamera`, an `AttachedCamera` or a `GimbalCamera` |
| `setSensor`, `removeSensor` | The same for a sensor: `ElectroOptic` or `Infrared`. A camera sees through the sensor that its `sensorObject` names |
| `steer` | Holds the joystick of a gimbal. To be repeated: after a second without it the stick centres itself |

- `cameras` and `sensors` are lists of what is there. `startCameras` and `startSensors` in the configuration are what is there from the
  beginning; the web page writes these lines for you. What is not set, such as `fov`, is left out there.
- Iris answers on its own bus, `iris.control`, with an `iris.ViewFeedback` for each camera: why it is not shown yet, and what its sensor
  and its gimbal do.
- Names are unique among cameras and sensors, and on the bus.
- With the tests built, `./run.sh tests/guests/iris.yaml` starts a stand-in for Iris that answers without drawing anything.

### Live video from Iris

`videoManager` receives the video of Iris and hands it to whoever asks over HTTP. The [page](iris.md#live-video) does, and so can your program:

```
GET http://127.0.0.1:8090/camera_1?codec=h264
```

`port` of `videoManager` tells the port, and `sources` the names: every camera, `free` for the own camera of Iris, and `window` for its window. The answer never
ends. It is a row of messages, each one with

| Bytes | What |
|---|---|
| 4 | The length of the rest, the highest byte first |
| 1 | What it is: 0 a note, 1 a picture in H.264, 2 one in H.264 that needs no other one before it, 3 a picture in JPEG, 4 the [camera's data](#where-the-camera-looks) of the picture that comes next |
| the rest | The note, in UTF-8: why there is nothing to see, or nothing if all is well. Or one whole picture, H.264 with start codes (Annex B) |

- **Watching is what switches it on.** With the first one who asks, `videoManager` writes `url`, `codec` and `quality` of the `iris.VideoStream` of that picture and then
  `enabled`. Three seconds after the last one has gone it switches the stream off and writes back what was there. Size, rate and bitrate stay as they are in the configuration of Iris.
- **Iris sends over TCP**, as MPEG-TS, to a port of its own for each picture. Nothing gets lost on the way, and nothing is decoded in TALOS: it passes each picture on as soon
  as it is complete, which takes less than a millisecond.
- **Who comes later** gets everything since the last whole picture first, so there is something to see at once. Who is too slow misses pictures, and nobody else waits for them.
- **`codec=mjpeg`** is for those who cannot show H.264, and needs several times as much of the network. While one of them watches, Iris sends JPEG to all.
- **A stream that Iris already sends elsewhere is left alone.** The note says where it goes.
- Other web sites in the same browser are refused. Like the page itself, there is no password: `listenAddress` says who gets in.

The settings are in [config/talos.yaml](../config/talos.yaml): `listenAddress` and `pagePort` for those who watch, `irisAddress` and `firstIrisPort` for Iris. A `pagePort` of 0
switches all of it off. The interface is in [videos.stl](../talos/stl/talos/videos.stl).

#### Where the camera looks

A newer Iris than 0.0.8 sends KLV next to the video: for each picture where the camera was, where it pointed, how wide it saw, and what ground is in the picture. It is
the UAS Datalink Local Set of MISB ST 0601, the standard for the video of drones. `videoManager` passes it on unchanged, as a message of kind 4 right before its picture.
A picture without one has no data, and an older Iris never sends any.

[web/js/klv.js](../web/js/klv.js) reads it, without anything else of TALOS: `readKlv(bytes)` gives `time` (when the picture was drawn, in ms since 1970), `latitude`,
`longitude`, `height`, `heading` and `pitch` of the line of sight, `horizontalFov`, `slantRange`, `centerLatitude` and more. Heights are above the WGS 84 ellipsoid, not
above the sea. The ground is only there where Iris has terrain loaded.

### The ground, from Iris

The fleet asks Iris how high the ground is, with `requestHatHot` of the `ig_interface.RequestManager` that Iris publishes on
`iris.control`. The question is a `GeodeticHatHotRequest` of the type `hot`. Nothing has to be switched on but `ether`.

Questions cost Iris time, so there are as few as possible:

- **Each place is asked for once** and then known to all aircraft. The places are the corners of squares of 4 km, 1 km, 250 m and
  62 m. Iris shows more detail once a camera comes nearer, so a place that is still needed is asked for again after 10 minutes,
  or after 2 minutes and 30 seconds for the two smallest squares.
- **Only where an aircraft is about to fly**, 40 to 90 seconds ahead, and in 4 km squares some minutes ahead.
- **Only when the ground can matter.** The large squares are enough high up. Smaller ones are asked for when the ground is
  nearer than 4000 m, 1000 m and 150 m. Above all mountains of the earth nothing is asked.
- **The most urgent first, and never more than `terrainQuestionsPerSecond`** of `fleetManager`, 20 as it comes, for all aircraft
  together. An aircraft low over hills needs 1 to 4 a second, one that circles hardly any after the first round. 0 switches it off.
- **Where Iris has nothing loaded** the fleet tries again after 5 seconds, then more and more rarely, up to 40 seconds.

`terrain` of `fleetManager` tells whether Iris is there, how many places are known, and how many questions there were in the last second.

What the pilots do with it, with [pictures](iris.md#mountains):

- They climb in time for what is ahead and stay about 300 m above it, then go back to the altitude that they were given. When the way
  is too short for that, they circle up in front of the mountains first.
- Altitudes, routes and drawn lines below the ground are refused, as far as the ground is known.
- Who touches the ground explodes there, and missiles and bullets end there. Who turns out to be inside a mountain when its height
  becomes known flies out of it.

Iris only knows the ground that it has loaded for its cameras. Where it knows nothing the ground is the sea level. Its heights are
above the WGS84 ellipsoid, like the positions of the aircraft, so over Spain its sea is at about 50 m.

### The runways, from Iris

Who starts on a runway or lands on one has to know exactly where it is and how high. Iris publishes the airports of the world as
`airport_manager` (`ig_interface.AirportManager`) on the same `terrainBus`, with the heights of the runways measured on the terrain
that it shows. An older Iris (interface 1.1) does not have it; [its documentation](https://sanmopre.github.io/Iris/features/airports/) says what else
it can answer, and any other program can ask it too.

- **An aircraft that starts at an airport** comes as soon as Iris has answered `getAirport`, which takes a moment. If Iris is not there,
  or silent for 2 seconds, the runway is taken from `runwayFile` of `fleetManager`: the published runways of 6600 airports, with
  heights above the sea.
- **One that lands** sets off at once, by that file.
- **While somebody uses a runway**, within 40 km, Iris is asked about it again every 3 seconds, once for all aircraft there. Its terrain
  gets finer when a camera comes closer, and the wheels follow what it shows, gently.
- `runway` and `onGround` of the `mission` tell which runway an aircraft uses, and whether it is on its wheels.

## Flying with other programs

Whatever is an `rpr.Platform` on the `platformBus` and comes from another program is a **contact**: `Aircraft`, `GroundVehicle`,
`AmphibiousVehicle`, `SurfaceVessel`, `SubmersibleVessel`, `Spacecraft` and `MultiDomainPlatform`. Take the comment signs from
the lines about `ether` in [config/talos.yaml](../config/talos.yaml), publish on that bus (`ig.result`) in the other program, and it shows
up by itself. The name of a contact goes wherever a command takes the name of another aircraft:

| Command | A contact that flies fast enough | One that is too slow, or drives, sails or dives |
|---|---|---|
| `joinFormation` | Keeps its place next to it | Circles over it, about 1000 m higher, and moves along with it |
| `chase` | Gets behind it and stays there | The same circle |
| `mockFight` | Tries to get behind it | Low passes over it, one after the other |
| `evade` | Shakes it off | Aircraft only: nobody runs from a vehicle or a ship |

- **Too slow** means slower than the aircraft that gets the order can fly. A Cessna can fly next to a helicopter that an F-16
  has to circle over.
- Several aircraft over the same contact stay 300 m above each other. `setAltitude` and `setSpeed` still work.
- Between two updates the position is extrapolated with the dead reckoning that the contact asks for in `spatial`, all nine
  kinds. If the clocks of the two computers differ by more than a second, the time of arrival is used.
- The team follows from `forceIdentifier`: friendly is blue, opposing is red, all else neutral.
- When a contact leaves the bus, or its program ends, the pilots say so and fly on straight and level.
- Pilots keep clear of aircraft of other programs, but nothing explodes if they touch: that would take both programs.
- **Names have to be unique on the bus**, and a name cannot end in `_iff` or `_radio`. If two programs publish the same name, sen hides the later one from the other
  program and writes a warning. Two fleets on one network therefore need different names for their aircraft. They then see each
  other's aircraft as contacts, and each web page can command the aircraft of both.
- Persons, munitions, flares and other things that are no `rpr.Platform` are not contacts.

[tests/guests](../tests/guests) is a small program that publishes such platforms, to try it out. With a build that has the tests:

```sh
./run.sh tests/guests/guests.yaml   # in a second terminal, next to ./run.sh with ether switched on
```

### When Windows refuses the port

Programs of sen find each other on UDP port 60543 and talk on 50985. If one of them says `could bind a multicast socket to port
60543 : An attempt was made to access a socket in a way forbidden by its access permissions`, or if programs on the same computer do
not see each other, another program may have got that port from Windows, or Windows has reserved it, which it does in blocks for
Hyper-V, WSL and Docker. `netsh int ipv4 show excludedportrange protocol=udp` lists the blocks. If one of them has 50985 or 60543 in
it, or it happens again, tell Windows to take all of them from higher up, in a terminal that runs as administrator, and restart the
computer:

```bat
netsh int ipv4 set dynamicport udp start=61000 num=4535
```

### When one program does not see another on Windows

On Windows, a program now and then never sees the objects of another one that is running, although other programs do and nothing
complains. It happened in about one of 25 starts of three programs, with sen 0.7.2 on the machines of GitHub, and not in 29 starts on
Linux, where a test has needed a second start once since, perhaps for the same reason. The cause seems to be in sen, not in the network: it also happens without multicast, and when the programs start one after the
other. Close the programs and start them again. If it persists, look at the port, as above.

Once on Windows, sen also stood still while it started with `ether` on: no page, and nothing in the window after `listening on`. Starting
it again is the remedy there too.

## Transponders

Each aircraft has an `rpr.NatoIFFTransponder`, called `<aircraft>_iff`, with the aircraft in `hostObjectIdentifier`.

| Attribute | What it holds |
|---|---|
| `systemType` | `markTransponder` (Mark XII, modes 1, 2, 3/A, 4 and C) for blue and red, `modeSTransponder` (modes 3/A, C and S) for neutral |
| `mode3ACode`, `mode5CAltitude` | The code, in base 8 as pilots read it (4521 is 2385), and the altitude in hundreds of feet |
| `mode4PseudoCrypto` | The secret of the team: `blueCode` or `redCode` of `fleetManager`. A made-up number, there is no real cryptography in it |
| `systemIsOn`, `systemMode` | `standby` and off do not answer. `emergency` with the code 7700 |
| `identSquawkFlashOn` | For 18 seconds after `ident` |

- **Every aircraft begins with a code of its own.** The pilot sets 7700 when the aircraft burns or no engine runs any more, and goes back to the ordered code
  when all is well.
- **Contacts:** the `rpr.IFF` of another program on `signalBus` belongs to the platform that its `hostObjectIdentifier` names. The property `transponder` of the
  `talos.Contact` says what it answers. Its `identity` is `friendly` when mode 4 has our `blueCode`, or a valid alternate mode 4. Everything else is
  `unknown`: no answer does not make anybody an enemy.
- **Teams** come from `forceIdentifier`, as [above](#flying-with-other-programs). After `setTeamsByTransponder(true)` a contact is blue only when it has proved it, and
  neutral otherwise.
- Range, mountains and the direction of antennas make no difference: whoever is on the bus is heard.

Set the same `blueCode` in all programs that are meant to know each other.

## The radio net

Each aircraft has an `rpr.RadioTransmitter`, called `<aircraft>_radio`, and so has the room, for the person at the page. All are on one frequency, `radioFrequencyMHz` of
`fleetManager` to begin with. Whoever speaks is `onAndTransmitting` in `transmitterOperationalStatus`, and the sound goes out as the event
`encodedAudioRadioSignal` of that object: 8-bit mu-law, 8000 samples a second, 20 ms in each, in real time.

| On `radioManager` | What |
|---|---|
| `tune` | Another frequency for all of them, from 2 to 400 MHz |
| `transmit` | Says something by the radio of an aircraft, or of the room. Sound as base64, or only how long it takes. A long call comes in pieces |
| `stations` | The radios of other programs: whose they are, their frequency, whether they speak, and whether they can be heard here |
| `heard` | An event with what another program says on our frequency, about a quarter of a second at a time |

- **Heard is** what is within 12.5 kHz of our frequency and not encrypted (`cryptoSystem` is `other`), as mu-law, 16-bit or 8-bit PCM at any rate.
- **Two pages** may want to say the same answer of a pilot. The name of the call is the same then, and only the first one is on the air.
- **An older TALOS** or another program whose `rpr.RadioTransmitter` has no such events sees the radios and who speaks, but hears nothing.
- Signals are sent like the real ones: now and then 20 ms get lost.

While a recording plays, our transponders and radios are off the bus, like the aircraft.

[tests/guests](../tests/guests) can answer and speak too: `answer` and `speak` of its `host`.

## Commanding it

Every command answers with a `Reply`: whether it was `accepted`, and a `message` that says what the pilot does now or why not.
A refused command changes nothing.

| On an aircraft | What |
|---|---|
| `flyHeading`, `setAltitude`, `setSpeed` | Degrees true, feet, knots of calibrated airspeed |
| `flyRoute`, `orbit` | Waypoints, or circles over a point |
| `holdOver`, `searchArea` | A holding pattern with the entry that the rules ask for; a ladder, an expanding square or sectors over an area |
| `arriveAt`, `climbBest` | Over a point after so many seconds; up at full power and the best speed for it |
| `flyLine` | A smooth line through points in space, with their altitudes |
| `takeStick` | Flying by hand: roll, pull, rudder, throttle and speed brakes, at least once a second. Else the pilot takes over again |
| `hardTurn`, `flyFigure`, `flyFigures` | A tight turn, one aerobatic figure, or up to twelve in a row |
| `flyExercise` | What test pilots do: zoom climb, emergency descent, slow flight, supersonic dash, weightless parabolas, low pass, glide, high angle of attack |
| `useTactic` | One particular way to fly against a rival, or to meet it: see [The tactics](#the-tactics) |
| `flyTogether` | A tactic or a display of a team. Every member gets the same order, with the same list of members; the first one leads |
| `setSmoke` | Smoke in a colour, for displays. It is `engineSmokeOn` on the `rpr.Aircraft` too, which has no colour |
| `towGlider`, `releaseRope` | A light aircraft tows a glider, called `<tug>_glider`. Either end can let go |
| `joinFormation` | Metres to the right, behind and above a leader, which can be a contact |
| `chase`, `evade`, `mockFight` | Contests of flying, also with contacts |
| `dropFlares` | 1 to 20 flares, four a second |
| `fireMissile` | A missile after another aircraft or a contact, only for the picture |
| `fireBullets` | 1 to 50 bullets straight ahead, ten a second, only for the picture |
| `fail` | Breaks something: `engineFailure`, `flameOut`, `engineFire`, `fuelLeak`, `flapsStuck`, `gearStuck`, `rudderStuck`, `aileronsStuck`, `hydraulics` or `wingDamage`. The second argument is the engine, from 1; 0 is the first that runs. `failures` of the model says what it can have |
| `repair` | Makes everything work again. What is broken now is in the property `troubles` |
| `squawk`, `setTransponder`, `ident` | The code of the [transponder](#transponders), whether it is on, on standby or off, and the ident button |
| `takeOff` | From the runway that it stands on. What it is told until it is up it does afterwards |
| `land` | At an airport by its code or name, or at the nearest; on a runway, or on the best one in this wind; with a stop or as a touch-and-go |
| `levelOff` | Drops the task |

| On `fleetManager` | What |
|---|---|
| `spawn`, `remove` | Adds an aircraft in the air, or takes one away |
| `spawnAtAirport` | Adds an aircraft that stands on a runway, or that is about to land on it |
| `findAirports` | The airports around a place, with their runways |
| `setWeather` | All of the weather at once: read the property `weather` first to change a part. The answer says what is wrong with it, if something is |
| `setTime` | The time of day, and whether it stands still. The property `dayTime` has it, once a second |
| `setTeamsByTransponder` | Whether contacts are blue only if [their transponder](#transponders) proves it |
| `detonate` | Shows an explosion |
| `news` | An event: something worth telling that is not about one aircraft, such as why one could not come |

| On `commandManager` | What |
|---|---|
| `giveOrder` | An order in plain language, for the commander. Everything about it is in `conversation` |
| `noteOrder`, `radio` | For who carries out an order without the commander, as the web page does with short ones: puts the order in the conversation, and what a pilot answers |
| `askPage`, `pageAnswered` | For a commander of your own: asks the page on which an order was given to do something, in the [words of Talos](assistant.md#what-it-understands), and what it says about it |
| `pageAsked`, `answerPage` | The other side of that, for a page |
| `ordered`, `answer`, `report` | For a commander of your own: the event with a new order, its answers, and that it is there, every few seconds |

### The tactics

All of them are flying only: nobody fires, and who "wins" is who sits behind the other.

| `useTactic` | What the pilot does |
|---|---|
| `purePursuit`, `leadPursuit`, `lagPursuit` | Points at the rival, ahead of it to close in, or behind it to keep the distance |
| `highYoYo`, `lowYoYo` | Trades speed for height so as not to overshoot, or height for speed to catch up |
| `lagRoll`, `displacementRoll` | Rolls around the outside of the rival's turn and ends behind it |
| `flatScissors`, `rollingScissors` | Turns back and forth, or rolls around the rival, so that it gets ahead |
| `breakTurn`, `defensiveSpiral`, `extend` | Breaks towards the attacker and turns back; spirals down; runs, and comes back with speed |
| `energyFight`, `anglesFight` | Keeps its speed and uses height, or turns as tightly as it can |
| `intercept`, `identify` | Flies to where the rival will be and ends up behind it, or flies up beside it to have a look, keeps it company and leaves |

| `flyTogether` | What the team does |
|---|---|
| `shareRivals`, `wingman` | Each takes the rival that it can reach first, or one attacks while the other covers |
| `bracket`, `pincer`, `highLow` | From both sides, from both sides far apart, or from above and below |
| `decoy`, `dragAndBag`, `sandwich` | One draws the rival away or past the others, who get behind it |
| `split`, `weave`, `lufbery` | Defence: apart in two directions, across each other, or in a circle |
| `patrol`, `sweep`, `escort`, `regroup` | A racetrack in pairs that take turns, a line that clears the way, guarding a slow one, and all together again |
| `pitchOut`, `tacticalTurn`, `crossoverBreak` | Breaking away one by one, turning a wide line, and crossing before the break |
| `bombBurst`, `oppositionPass`, `heart`, `missingMan`, `skyWriting` | Displays, best with smoke |

From JavaScript, in a browser or in Node 22, [web/js/fleet.js](../web/js/fleet.js) does the talking. From the root of this
repository, with TALOS running:

```js
import { Fleet } from './web/js/fleet.js';

const fleet = await new Fleet('ws://localhost:8080').connect();
await fleet.until(() => fleet.aircraft.has('viper1'));
console.log(await fleet.order('viper1', 'flyHeading', 270, 'left'));
console.log(await fleet.order('viper1', 'dropFlares', 6));
console.log(await fleet.detonate(47.1, 11.4, 5000, 'large'));
fleet.close();
```
