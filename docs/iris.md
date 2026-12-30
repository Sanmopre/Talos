# Iris, the image generator

TALOS shows you a chart. [Iris](https://github.com/Sanmopre/Iris) shows you the world: landscape, sky, sea, and your aircraft in it. The two are separate programs that find each other over [sen](https://github.com/airbus/sen), on one computer or on two.

They give each other something. TALOS tells Iris where everything is, [what the weather is and what time it is](weather.md). Iris tells TALOS how high the ground is.

## Connect them

1. In [config/talos.yaml](../config/talos.yaml), remove the `#` in front of the two lines about `ether`. This lets programs outside of TALOS see it, which is off by default.
2. Start both programs, in any order.

That is all. Iris already asks for what TALOS publishes. The line at the top of the page says **ground from Iris** as soon as Iris answers.

!!! note "What you see depends on Iris"
    Iris draws a type of aircraft with a 3D model if it has one for it, and with a plain cube if not. We tried this with Iris 0.0.8, which only had an F-16 for the fleet of TALOS, and the model files are not part of its release. Lights are sent, but Iris did not draw them yet.

## Cameras

**More > Cameras** opens the panel with the cameras that Iris shows. Every change is sent at once. Without Iris you can prepare them all the same.

![Two cameras attached to an F-16 and one on a gimbal below it](images/cameras.jpg "Two cameras fixed to an F-16, and one on a gimbal below it.")

| New camera | Where it is |
|---|---|
| **Free** | Stands still on the earth. **Put it on the ground** and click, or **Take this view** to have it where you are looking from now |
| **Attached** | Moves and turns with an aircraft, a contact, or anything else that Iris shows. **Cockpit**, **Behind** and the others are places to start from |
| **Gimbal** | Is carried by an entity, and turns by itself. It holds an angle, tracks somebody, looks at a point, locks the ground or scans a sector. **Steer** turns it by hand |

New ones go on the first of the chosen aircraft. Every camera has its **Image** too: the sensor, the field of view, mirroring, and the nearest and furthest distance that is drawn. For a gimbal, **Mechanics** has the limits, speeds, stabilisation and tracker.

A **sensor** is what a camera sees through, and several cameras can share one. **Daylight** has zoom, focus, exposure, haze and turbulence. **Infrared** has colours, gain and temperatures. In both you can switch each stage of the image on and off.

- **Look through** shows roughly what the camera sees, here on the page and without its sensor. Drag the view to leave it. Without Iris it does not know where a gimbal looks, unless it holds angles.
- **What Iris says** tells you whether the camera is shown, or what it is waiting for.
- **Copy for the configuration** gives you the lines for [config/talos.yaml](../config/talos.yaml) that bring the cameras back at every start. Without them they are gone when TALOS stops.

![Looking through a camera behind the F-16](images/camera-through.jpg "Looking through a camera behind the F-16.")

Where each camera goes in the window of Iris is a setting of Iris itself.

## Live video

You do not have to look at the window of Iris to see what the cameras see. Switch on **Live video from Iris** at the top of the panel **More > Cameras**, and each camera gets a window here, live.

![TALOS with three live windows from Iris: a large one behind an F-16, and two small ones below it](images/video.jpg "Three cameras of the real Iris, live in TALOS: behind viper1, on a gimbal below its wingman, and in front of its nose. This computer had no graphics card, so Iris drew less than one picture a second.")

- **The switch is off at first**, and TALOS remembers what you chose. While it is on, new cameras show up by themselves.
- **The buttons below the switch** choose which pictures you see. Besides your cameras there are the **own camera of Iris**, which somebody flies there by hand, and the **window of Iris** with everything on it.
- **Live video** next to the name of a camera does the same for that one.
- **⤢**, or a click on the picture, makes it large. **✕** closes it.
- Each window tells the size of the picture and how many come per second. If nothing comes, it says why.
- **At the bottom of the picture** stands where the camera looks: its direction, how wide it sees, its position, and the point on the ground in the middle of the picture. This is what Iris sends with each picture, so it fits what you see. A small window has room for the first line only. It needs an Iris newer than 0.0.8; [other programs can read it too](bus.md#where-the-camera-looks).

Iris only makes a video while somebody watches it. Close the window, and Iris stops a few seconds later and has its old settings back. Up to six pictures are shown at once.

The size of a picture is the one that the camera has in the window of Iris. A camera without a place there comes as a square of 512 pixels.

!!! note "Iris on another computer"
    Iris sends the video to TALOS, so it has to know where that is. In [config/talos.yaml](../config/talos.yaml), under `videoManager`, set `irisAddress` to the address of the computer with TALOS, such as `192.168.1.20`, and let the ports from 8100 up through its firewall. On one computer there is nothing to set.

How it works, and how your own program can watch too, is in [live video from Iris](bus.md#live-video-from-iris).

## Mountains

The pilots do not read the map on your page. They know the ground from Iris, and only from there. With Iris running next to TALOS, there is nothing to press.

They look ahead, climb in time for what is in their way, and stay about 1000 ft above it. Afterwards they go back to the altitude that you gave them. The news tell you when that begins.

![An F-16 that was told to fly at 6500 ft crosses the mountains north of Innsbruck at 9300 ft](images/mountains.jpg "It was told to fly at 6500 ft. The mountains north of Innsbruck had other plans, so it crosses them at 9300 ft.")

An aircraft that cannot climb fast enough circles up in front of the mountains first. A light one cannot get over the highest ones at all, and says so.

![A Cessna circles up in front of the mountains](images/circling-up.jpg "A Cessna takes the stairs.")

!!! warning "Without Iris, keep them high"
    Without Iris the pilots take the sea level for the ground, whatever relief your page shows. They will fly straight into a mountain on the screen, and out on the other side. The same goes for places where Iris has nothing loaded, because no camera of it looks there.

In these two pictures a stand-in for Iris answers, with the heights that the page draws. How often the pilots ask, and how to limit it, is in [the ground, from Iris](bus.md#the-ground-from-iris).

## Ships and vehicles

The [ships and ground vehicles](ships-and-vehicles.md#in-iris) of TALOS arrive with their turrets, rudders and radars. Vehicles drive over the ground that Iris knows. Iris shows cubes until it gets models for them, and TALOS can make simple ones.

## Runways

An aircraft on a runway should stand on it, not in it. Iris knows the airports of the world and how high its own terrain is there, so the pilots ask it, and touch down on what you see. An Iris that does not know them yet (interface 1.1), or none at all, does no harm: the pilots then use the published heights, which can be some metres off, and about 50 m over Spain, where Iris counts from another level.

What goes back and forth is in [the runways, from Iris](bus.md#the-runways-from-iris).

## Smooth pictures

Close formations are hard to show. At 250 m/s, a position that is one frame old is already four metres off, and a wingman that jumps by four metres looks drunk.

So TALOS sends every aircraft in every cycle, 60 times a second, all together. Whatever small error is left is the same for all of them, and the formation stands still in the picture. The moving parts are smoothed a little on their way out, so that a rudder in rough air does not tremble. The aircraft
themselves fly with the real values. The numbers are in [smooth in the picture](bus.md#smooth-in-the-picture).
