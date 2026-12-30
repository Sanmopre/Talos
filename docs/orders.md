# Orders

Right-click an aircraft, in the view or in the list. The menu has one line for each kind of order: choose, fill in what it asks for, and press the amber button. **Orders** at the top right opens the same menu.

![The menu of an F-16](images/menu.jpg "The menu of viper1. Speed and height are filled in with sensible values.")

A few things make it pleasant to use:

- If several aircraft are chosen, the menu is for all of them.
- What these aircraft cannot do is grey, with the reason.
- If a pilot refuses, the menu stays open and says why, so you can change the order and try again.
- When you have to mark places on the ground, the menu steps aside.
- ++escape++ or a click elsewhere closes it.

Everything here can also be [said](radio.md), and mostly in fewer seconds.

## Fly

Turn, climb, descend, go faster or slower. A new altitude or speed does not end what the aircraft is doing. A new heading does.

**Hard turn** is as tight as the aircraft can. **Best climb** goes up as fast as the model can.

**Flares** lets go of up to twenty burning flares, four a second. They fall and burn out after five seconds, and they are only there to look good. **Bullets** fires up to fifty straight ahead, with the same intention.

![Flares falling behind an F-16](images/flares.jpg "Six flares, one breath apart.")

## Go to

**A route.** Press **Mark points**, click along the way on the ground, and then **Fly the route**. The pilot begins each turn early enough to come out on the next line.

![Marking a route on the map](images/route.jpg "Three points, and the airliner has somewhere to go.")

**Circles and holding patterns** keep somebody over a place. **Search** covers an area in lanes, in growing squares or in sectors. **On time** has the aircraft over a point at the moment that you choose, no sooner and no later.

**A line in the sky** is the playful one. Draw the way on the ground, drag its points up and down, and the aircraft follows it as well as it can.

![Drawing a line in the sky](images/line.jpg "The little graph on the right is the height along the line.")

## Runway

**Take off** is for whoever stands on a runway. The pilot waits until nobody is in the way, opens the throttle, lifts the nose at the right speed and climbs straight ahead, 3000 ft unless you say otherwise. What you order in the meantime comes after that.

**Land** brings an aircraft down at the nearest airport with a runway that is long enough, or at the one that you choose: from the list, by its code, or by its name. Click an airport on the map first, and it is already filled in. Unless you name a runway, the pilot takes the one into the wind.

![An order to land](images/land.jpg "Any airport will do. The pilot finds the way.")

It joins the approach a good 15 km out and comes down at three degrees. If somebody is on the runway, or the wind pushes it off, it goes around and tries again, up to three times. After landing it stops on the runway, ready to take off once more. **Touch and go** does not stop.

There are no taxiways: aircraft stay on the runway, where they are in the way of others. A glider cannot do any of this, and a pilot refuses a runway that is too short, or too much wind from behind or from the side.

To put a new one on a runway, or in the air before it, press **More > Add aircraft** and choose **Where**.

![Two F-16s on the runway of Seville](images/runway.jpg "Two F-16s wait on runway 27 of Seville, with an airliner behind them on its way in. They had better go.")

## Formation

Pick a shape, the leader and the spacing, and press **Join up**. There are fourteen shapes: vic, echelon to either side, line abreast, trail, diamond, finger four, fluid four, box, wall, combat spread, arrow, a big V of nine, and a stack.

- With several aircraft chosen, the others go to their places around the leader.
- With only one chosen, it joins the leader that you pick.
- **In flights of four** makes groups of four that fly the shape together.

Order another shape, and they change places without crossing each other's way. When the leader flies a loop, a barrel roll, a wingover, a lazy eight or a chandelle, the whole formation flies it.

![Four F-16s on their way to Huelva, with the menu for formations](images/formation.jpg "Four F-16s, about to become a finger four.")

## Aerobatics

Twenty-seven figures, from the plain loop to the tailslide, for the [aircraft that are made for them](aircraft.md#not-everybody-can-do-everything). The pilot first gets to the right speed. If there is not enough height, you hear about it before anything dangerous begins.

**Several in a row** flies up to twelve without a break. At the end of the list are eight things that test pilots do, such as weightless parabolas, a supersonic dash or an emergency descent.

![A P-51 coming down from a loop](images/aerobatics.jpg "A Mustang on its way down from a loop.")

## Chase, fight and team

These have [a page of their own](tactics.md).

## Transponder

A transponder answers when a radar asks: a code of four digits, the height, and for blue and red a secret that only their own side knows. That is friend or foe, or IFF for short. **Sensors** has it:

- **Transponder code** is what pilots call the squawk. Every aircraft begins with one of its own. A pilot in an emergency sets 7700 without being told.
- **Ident** makes it stand out on a radar screen for 18 seconds.
- **Transponder on, standby, off:** whoever does not answer cannot prove to be a friend.

Aircraft of other programs show their code in the list, and **proven friend** if they know the secret of blue. With **More > Other programs > Blue only if the transponder proves it**, nobody else counts as blue. The secrets are `blueCode` and `redCode` in [config/talos.yaml](bus.md#transponders).

## Failures

So does [breaking things](failures.md).

## Display

For the show: a bomb burst, an opposition pass, a heart, the missing man, writing in the sky, and smoke in five colours. The writing, and for most models the heart too, are made to be seen from above, so switch to **Map**.

**Picture in the sky**, under **More**, adds up to sixty aircraft as the dots of a picture or a text.

## Towing a glider

Choose a Cessna 172, then **Fly > Tow a glider**. It slows down, and a glider appears behind it on fifty metres of rope.

The rope is real, at least for the flight model. It pulls on both, so together they climb more slowly, and it breaks when it is torn too hard. After **Let go of the rope** the glider sails down by itself, about twelve metres forward for each metre of height.

![A Cessna with a glider on the rope](images/tow.jpg "A Cessna 172 at work.")

## Take it over, or take it away

**Fly it yourself** gives you [the stick](flying-yourself.md). **Look at it** turns the camera to the aircraft. **Remove** takes it out of the sky without a bang.
