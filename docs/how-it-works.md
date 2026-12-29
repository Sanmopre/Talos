# From your words to the wings

Think of TALOS as a room with people in it. You are the one who decides. The pilots know how to fly. And nature, played by the flight model, decides what is possible. This page follows an order through that room.

## The one rule

**Nobody ever sets the position of an aircraft.** Once it is in the air, it only moves because its pilot moved the stick, the rudder or the throttle, and JSBSim worked out what that does to several tonnes of metal in moving air.

This is why the aircraft look right. They roll before they turn. They lose speed when they pull. A heavy one takes its time. It is also why a pilot sometimes tells you no: if the aircraft cannot do it, it does not happen.

## The life of an order

You hold ++t++ and say: "Viper one, turn left heading two seven zero."

<ol class="chain" markdown>
<li markdown>**Your voice becomes text.** *on your computer* In the window of a release this happens without the internet. Names like Viper are hard for speech recognition, so TALOS also looks for the radio words that sound most like what it heard.</li>
<li markdown>**The text becomes a command.** *at once* Short orders are taken apart with fixed rules, and only if every word makes sense. A pilot who is told to break should not have to wait for a language model. Whatever the rules do not understand goes to the [commander](commander.md).</li>
<li markdown>**The command goes to the aircraft.** *over sen* It is the same command whether it came from your voice, the menu, a language model or another program. There is no secret way in.</li>
<li markdown>**The pilot thinks about it.** *accepted or refused* Is there enough height? Can this model do that? Is something broken? You hear the answer: "heading 270", or why not.</li>
<li markdown>**The pilot flies it.** *120 times a second* It decides how steeply to bank and how hard to pull at this very moment, while it looks out for others and for the ground.</li>
<li markdown>**The autopilot moves the controls.** *120 times a second* It turns "bank this much" into stick, rudder and throttle, and never asks for more than the aircraft can bear.</li>
<li markdown>**The flight model answers.** *120 times a second* JSBSim works out lift, drag, thrust, fuel, wind and turbulence, and moves the aircraft.</li>
<li markdown>**Everybody sees it.** *60 times a second* Position, moving parts, engines and lights go out on sen as an `rpr.Aircraft`. The page draws it, and so can Iris.</li>
</ol>

If the language model is slow, or gone altogether, only the second step suffers. The aircraft carry on with their last order.

## What a pilot does all day

A pilot is not a script that plays back a loop. A figure is a list of steps such as "pull until the nose is up", each with a goal, and the pilot works at it until the goal is reached. That is why the same loop looks different in a Mustang and in an F-16.

It also does things that you never ask for:

- **It gets ready.** Before a figure it goes to the right speed. Before a dive it flies the way out ahead in its mind, and refuses if there is not enough height.
- **It looks out.** Pilots keep clear of each other. Collisions are possible, and rare.
- **It minds the mountains**, [as far as it knows them](iris.md#mountains).
- **It copes.** When something breaks, it is not told by magic. It finds out when a real pilot would notice, and then flies within what is left.
- **It has a character.** In a mock fight some pull harder than others, always the same way for the same name. Two equal aircraft with equal pilots would circle for ever.

## How a team works without a boss

When you order four aircraft to attack from two sides, no program in the background tells each of them where to go. All four get the same order with the same list of names, and each works out its own part from what it sees.

It sounds like a detail, but it is why nothing falls apart when one of them has to leave with a broken engine.

In a close formation the wingmen also hear what the leader's pilot is about to do. So they roll into a turn together with it instead of chasing it.

## Who sits where

```
 the page (3D, 2D, voice) ──┐             ┌── the commander, with a language model
                            └───► sen ◄───┘
                                   │
              fleetManager    aircraft 1 to n    commandManager
                                   │
                    pilot, autopilot and flight model
                                   │
                              rpr.Aircraft ───► Iris and other programs
```

| Part | What it does | Where |
|---|---|---|
| Flight library | Flight model, autopilot, pilots, failures. It knows nothing about sen | [flight/](../flight) |
| sen package | Puts the library on the network, and offers the commands | [talos/](../talos) |
| The page | Everything you see and click, in plain JavaScript | [web/](../web) |
| The commander | Turns free language into commands, with the model of your choice | [commander/](../commander) |
| The window | Opens the page, hears, speaks, and closes everything at the end | [app/](../app) |
| The models | One file for each type of aircraft: limits, handling, moving parts | [models/](../models) |

Because the flight library stands alone, it can run hundreds of times faster than real time. Every model flies every manoeuvre in less than a minute, which makes it possible to test all of this again with each change.

## How we know that it holds

About 350 test flights run whenever something changes. In every step of every flight they check that nothing jumps, and that load, speed and roll rate stay within what the model allows. Others throw random orders, bad weather and broken engines at the pilots, and nobody may be lost. One
presses 900 random buttons on the page.

For the reasons behind each decision there is a longer, more technical text: [plan and design](../planning.md).

## What is simple on purpose

The realism is in the aircraft. The rest is kept simple, and will stay that way:

- **Missiles and bullets** are effects as in a video game. A missile is a point that goes straight to its target at a made-up speed. Nobody is harmed.
- **Flares and explosions** are there to be seen, and fool nobody.
- **Airports are runways.** Aircraft take off and land on their wheels, with brakes and rudder, but there is no taxiing, no parking and no control tower. A glider, or an aircraft without any engine left, comes down gently wherever it is, and is gone then.
