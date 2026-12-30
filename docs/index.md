---
title: TALOS
hide: [navigation, toc]
---
<div class="home" markdown>
<div class="hero" markdown>

<img src="assets/logo.svg" alt="" width="256" height="256">

# TALOS

A tactical environment where you give the orders and somebody else does the flying.

You speak, type or point at the map. Behind every aircraft sits a pilot who answers you, does what you asked, and tells you honestly when it cannot be done.

[Download and start](start.md){ .md-button .md-button--primary }
[See how it works](how-it-works.md){ .md-button }

</div>

<div class="film">
<video controls preload="metadata" playsinline poster="images/events.jpg" src="talos-demo.mp4">
Your browser cannot play this video. <a href="talos-demo.mp4">Download it</a> instead.
</video>
<div class="chapters">
<button type="button" data-at="3"><time>0:03</time> Down from space</button>
<button type="button" data-at="17"><time>0:17</time> Just ask</button>
<button type="button" data-at="26"><time>0:26</time> Orders</button>
<button type="button" data-at="35"><time>0:35</time> Something breaks</button>
<button type="button" data-at="45"><time>0:45</time> The radio</button>
<button type="button" data-at="54"><time>0:54</time> Fourteen against five</button>
<button type="button" data-at="66"><time>1:06</time> The 2D map</button>
<button type="button" data-at="84"><time>1:24</time> Flying yourself</button>
<button type="button" data-at="98"><time>1:38</time> Mountains</button>
<button type="button" data-at="107"><time>1:47</time> The display team</button>
</div>
</div>

Two minutes and twenty seconds, with sound, and led by voice. Pick a chapter to jump to it.

## What it is, in plain words

Most simulations with many aircraft move dots along lines. Here nothing is moved. Each aircraft has a full [JSBSim](https://github.com/JSBSim-Team/jsbsim) flight model, and its pilot has
only what a real one has: stick, rudder, throttle and gear. If you ask a C-130 for a loop, you get a polite "unable". If you ask an F-16, it first picks up speed, because it needs it.

Everything that happens is shared through [sen](https://github.com/airbus/sen), so other programs can join in. An image generator such as [Iris](https://github.com/Sanmopre/Iris) can draw the aircraft in a real
landscape, and other simulations can fly along. The name is that of the bronze giant who guarded Crete.

## What you can do with it

<div class="cards" markdown>
<div markdown>

![](images/menu.jpg)

### Give orders with a click

Right-click an aircraft and choose: a route, a formation, a barrel roll, a patrol. [Orders](orders.md)

</div>
<div markdown>

![](images/radio.jpg)

### Talk to the pilots

Hold `T`, say "Viper one, climb to 25,000 feet", and hear the answer. [The radio](radio.md)

</div>
<div markdown>

![](images/assistant.jpg)

### Ask Talos

A calm voice that knows who is low on fuel and warns you when an engine burns. [Talos](assistant.md)

</div>
<div markdown>

![](images/fly-tail.jpg)

### Take the stick

Fly any aircraft yourself, even in the middle of a mock fight. [Fly it yourself](flying-yourself.md)

</div>
<div markdown>

![](images/hologram.jpg)

### Break something

Set an engine on fire, watch the pilot cope, and look inside with the hologram. [Failures](failures.md)

</div>
<div markdown>

![](images/nato.jpg)

### See the whole picture

A dark chart in 3D, or flat with NATO symbols, with airports, beacons and real relief. [The map](map.md)

</div>
<div markdown>

![](images/display.jpg)

### Put on a show

Seven aircraft with coloured smoke, loops in formation, a heart and a bomb burst. [Scenarios](scenarios.md)

</div>
<div markdown>

![](images/video.jpg)

### Send it to Iris

Place cameras on the page, and watch live what an image generator makes of them. [Iris](iris.md)

</div>
<div markdown>

![](images/ships.jpg)

### Sail and drive

Frigates, tankers, tanks and trucks with their own engines and troubles, and civilian ships at sea, simulated or real. [Ships and ground vehicles](ships-and-vehicles.md)

</div>
<div markdown>

![](images/contacts.jpg)

### Bring in other programs

Ships, vehicles and aircraft of other simulations turn up as contacts. [On the sen bus](bus.md#flying-with-other-programs)

</div>
</div>

## Where to begin

- **You just want to try it.** [Install and start](start.md) takes a download and a double click. Then [your first ten minutes](first-flight.md) shows you around.
- **You want to know what is behind it.** [From your words to the wings](how-it-works.md) follows one order all the way down.
- **You want to connect your own program.** Everything that goes over the network is in [On the sen bus](bus.md).

!!! note "It is a simulation, and it stays one"
    The fights are contests of flying. Missiles and bullets are there to be seen, like in a video game: their numbers are made up, and whoever they reach flies on unharmed.

</div>
