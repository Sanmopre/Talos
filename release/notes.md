**TALOS, a tactical environment based on [sen](https://github.com/airbus/sen).** You command aircraft by voice, by text or on a map, and pilots of
their own fly them. Everything is inside: sen 0.7.2, JSBSim, the window and all libraries. Nothing has to be installed.

- **Windows:** extract `talos-*-windows-x64.zip` and double-click `TALOS.exe`. The program is not signed, so Windows may warn
  about an unknown publisher: *More info > Run anyway*.
- **Linux** with a desktop (glibc 2.35 or later, such as Ubuntu 22.04): extract `talos-*-linux-x64.tar.gz` and double-click `talos`, or
  run `./talos`.

**Scenario > Play** starts the mock fight over Huelva. Closing the window stops it all.

[Watch the demo video](https://github.com/Sanmopre/sen-jsbsim/blob/0.1.1/docs/talos-demo.mp4) (2:20, with sound).

## New in the next version

- **Ships and ground vehicles:** nine kinds of ships and five of vehicles, each with its own engines, crew and troubles. Right-click the map, or **More > World > Ships and vehicles**.
  [How it works](https://github.com/Sanmopre/sen-jsbsim/blob/main/docs/ships-and-vehicles.md).
- **Ship traffic:** civilian ships at sea, simulated, or real ones from an AIS receiver.
- If you have a `config/talos.yaml` of your own: copy the new component `surface`, and `talos.surface` into `recordedBuses` of `fleetManager`.

## New in 0.1.1

- **Smoother in Iris:** every aircraft sends its position in every cycle, so wingmen no longer drift about in the picture.
  [How it works](https://github.com/Sanmopre/sen-jsbsim/blob/0.1.1/docs/bus.md#smooth-in-the-picture).
- **Close formations** are precise: wingmen keep their place to within a few metres in a turn. In wide formations they give way earlier.
- **Control surfaces** no longer tremble in rough air, or jump when something sticks. The rudder of the F-16 still swings in strong turbulence.
- Recordings are larger: about 40 MB a minute for the Huelva scenario, before 30 MB.

## New in 0.1.0

- **A name and a logo:** Fleet is now TALOS, after the bronze guardian of Crete.
- **[Talos, the voice of the room](https://github.com/Sanmopre/sen-jsbsim/blob/0.1.1/docs/assistant.md):** ask for a status report, who is lowest on fuel or
  to see somebody, or let it pass an order on: "Talos, tell viper one to climb to 25,000 feet". It answers in a calm British voice, without
  internet, and says by itself when an engine burns or a missile is on its way. It answers to Jarvis too. In English; other languages need a
  language model.
- **[The map of a film](https://github.com/Sanmopre/sen-jsbsim/blob/0.1.1/docs/web-page.md#effects):** the camera falls from space to the aircraft, a target
  lock closes round whoever you choose, two live cameras follow the action, and events pulse on the map with quiet sounds. **Hologram** takes an
  aircraft apart and shows what each part does, with what is broken in red. **More > Effects** has one switch for all of it, and one for each.
- **Finer heights without internet:** `spain-portugal-15m.pmtiles` (1.9 GB) from [heights-2](https://github.com/Sanmopre/sen-jsbsim/releases/tag/heights-2) has
  Spain and Portugal every 15 m. The Azores stay at 30 m. The smaller file of [heights-1](https://github.com/Sanmopre/sen-jsbsim/releases/tag/heights-1) (1 GB)
  still works. Put either into the folder `heights`.
- **Explosions** are fire and smoke instead of a flat ball.
- **Better understood:** spoken headings such as "two seven zero" are heard more reliably, and speech answers faster on slow computers.
- **Fixed:** a language model now also knows what broke in the last half second before an order.
- **Licenses:** **More > About and licenses** shows everything by others and its license. The texts are in the folder `licenses`.

## Coming from a version before 0.1.0

- The program, the downloads and the folder have the new name, and the configuration is `config/talos.yaml`. Copy your changes into the new file.
- The page is at `/talos/`, and its settings start afresh.
- Other sen programs need the new names: the package, the types and the buses are `talos` instead of `fleet`.
- Recordings from before still play. Their aircraft appear as those of another program.

Not tried yet: a real microphone and a person's voice, a real graphics card, Cesium ion with a real token, a real gamepad, LM Studio, Claude with a
real key, and Iris itself instead of a stand-in. Without a graphics card the page leaves out the effects that move by themselves. The program needs
about 0.8 GB of memory while it starts, and more for its window.

On Windows with `ether` switched on, sen now and then does not start properly, or one program does not see another. Start them again.

More in the [README](https://github.com/Sanmopre/sen-jsbsim#readme).
