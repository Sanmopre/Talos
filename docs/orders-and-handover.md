# Orders and handover between programs

Two things that simulations do with each other in a big exercise, and that TALOS does too:

- **Another program gives your aircraft orders**, and hears what becomes of them.
- **An aircraft changes hands in mid-flight.** Another program flies it on from where it is, or TALOS goes on with one of theirs.

Both speak the language of the [NETN FOM](https://github.com/AMSP-04/NETN-FOM), the NATO standard for this: the module ETR for orders and reports, and TMR for handovers.

## Hand over an aircraft

Another program that can do it has to be on the network, with [`ether` switched on](iris.md). Then the right-click menu of an aircraft has one more line, **Handover**:

1. Right-click an aircraft in the air and choose **Handover > Hand over**.
2. Choose the program, and press **Hand over**.

The other one is asked first. If it says yes, it flies the aircraft on, and yours moves down to the platforms of other programs. If it says no, does not answer within 10 seconds, or says yes and does
nothing for 5 seconds, the aircraft simply flies on here. The news tell how it went.

**To take one over**, right-click an aircraft of another program and choose **Handover > Take over**. It then flies here, straight and level at first, and takes your orders.

- A wingman stays with its leader, whoever flies either of them.
- The aircraft keeps its name, its team, its number and its UUID, so for everybody else it is the same one.
- TALOS can only take over what it has a [model](aircraft.md) for. The first five numbers of the DIS type have to be the same.
- Aircraft on the ground, or on the rope of a glider, stay where they are.
- What is broken, how much fuel is left and what the pilot was doing do not go along: the standard has no words for them here. With you it arrives whole and with the usual fuel.
- Nothing changes hands while a recording plays.

You see nothing of this if no other program can do it.

## For programmers: how they find each other

The FOM sends orders and handovers as HLA interactions. sen has none, only events of objects. So each program that takes part publishes one object, a `federation.Participant`, on the bus `ig.netn`. Whatever it
wants to say is an event of its own object, and it listens to those of the others. The events have the names and the fields of the interactions, with a small first letter: `MoveToLocation` is `moveToLocation`.

The name of the object is the name of the federate, the one that `RequestFederate` and `ResponseFederate` mean. The class is in [Federation.xml](../fom/federation/Federation.xml), and [mapping.xml](../fom/mapping.xml)
hangs the interactions on it. Take both, with the unmodified modules in [fom/netn](../fom/netn), and your program speaks the same language.

| Setting of `fleetManager` | What | As it comes |
|---|---|---|
| `federationBus` | Where the participants are | `ig.netn` |
| `federateName` | The name of this one. Each program needs its own | `talos` |
| `positionReportSeconds` | How often each aircraft reports its position. 0 for never | 10 |

Each aircraft of TALOS is a `netn.NETNAircraft`, which is an `rpr.Aircraft` with a `uniqueId`. That UUID is how orders and handovers name it.

## Orders: NETN-ETR

| Order | What the pilot makes of it |
|---|---|
| `MoveToLocation` | Flies there, along the path if there is one |
| `MoveToEntity` | Goes there and stays behind it. Done within 1 km |
| `FollowEntity` | Keeps the place that the order asks for, for so many seconds |
| `Move` | Flies in that direction for so many seconds |
| `TurnToHeading` | Turns the shortest way. Done within 2 degrees |
| `SetOrderedAltitude` | Climbs or descends, above the sea or above the ground |
| `SetOrderedSpeed` | The speed through the air, not what the instrument shows |
| `Patrol`, `PatrolRepeating` | Flies the points, there and back or round, once or again and again |
| `Observe` | Flies lines over the area, to and fro |
| `Wait` | Circles where it is |
| `FireAtEntity` | Fires the [missile that is only for show](bus.md#missiles-and-bullets-rprmunition), and harms nobody |

The others are for tanks and engineers. They get `Refused`, with the reason.

- A place less than 150 m above the ground only says where to go, not how high.
- `StartWhen` goes by the [time of the simulation](weather.md). All zeros mean at once.
- **`NonConcurrentMode`:** one order after the other. **`ConcurrentMode`:** at once, next to what it is doing. A new height goes with everything, but only one order at a time can say where to fly.
- An aircraft that stands on a runway takes off first.
- Whoever orders something else on the page takes over, and the order ends as `Cancelled`.
- `CancelAllTasks` and `CancelSpecifiedTasks` call off orders. The aircraft then flies on straight and level.

What comes back:

| Report | When |
|---|---|
| `TaskStatusReport` | `Accepted`, `Executing`, and then `Completed`, `Cancelled` or `Error`. Or only `Refused`. `Comment` has the reason |
| `PositionStatusReport` | For each aircraft, every `positionReportSeconds` |
| `DamageStatusReport` | When the damage changes |
| `CapabilitiesSupported` | As the answer to `QuerySupportedCapabilities` |

Not there: `MagicMove` and `MagicResource`, because nothing here jumps; `ResourceStatusReport` and `SpotReport`; paths that are only named by the UUID of an object of NETN-SE; and the communication networks of an order, which are
ignored.

## Handover: NETN-TMR

1. Whoever wants something sends `RequestTransfer`, to acquire or to divest.
2. The other one answers with `OfferTransfer`: yes, or no and why.
3. The one that has the aircraft takes it off the bus. The other one sees it go and publishes it, with the same name, `uniqueId` and `entityIdentifier`.
4. Whoever asked ends it with `TransferResult`.

`CancelRequest` calls it off. A third program can have two others do it with `InitiateTransfer`.

!!! note "One difference from HLA"
    In HLA the object stays, and only its attributes get a new owner. In sen an object belongs to the program that made it. So here one object goes and another comes, and in between nobody publishes the aircraft: about a tenth
    of a second in our tests, within a few metres of where it was expected. An image generator may show that as a blink. `AcquireWithoutNegotiating` is refused, as nothing in sen is without an owner.

- `Attributes` can be empty, for all of them. An aircraft only moves as a whole, so a list without `Spatial` is refused.
- While it is off the bus it is still flown here, and comes back if the other one does not take it.
- An aircraft that is taken over takes the wind of the place that takes it. If the weather differs it may shake for a moment.

## Two of TALOS

They can hand aircraft to each other. The second one needs names and buses of its own for what both have: in its configuration, change `federateName`, and all buses that begin with `talos.`, the `effectBus`, the `detonationBus` and the
`environmentBus`. `entityBus`, `platformBus` and `federationBus` stay the same. Its aircraft need other names too.

If they shared the `aircraftBus`, the page of one could stop showing how an aircraft moves after it has changed hands: sen's web server mixes up the two objects with the same name.

[tests/guests/ally.cpp](../tests/guests/ally.cpp) is a small program that gives orders and hands over aircraft, to try it out or to start from.
