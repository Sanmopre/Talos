# Weather and time of day

TALOS decides what the weather is and what time it is. Your aircraft feel the wind. [Iris](iris.md) shows the rest: clouds, rain, snow, fog, waves, wet and white ground, and where the sun stands. A place can have a [weather of its own](#a-storm-over-one-town).

## Set it on the page

Open **More > World > Weather and time**.

![The dialog for the weather and the time](images/weather.jpg "Rain, and the sun about to go down.")

1. Press a button such as **Rain** or **Fog**. It fills in everything else.
2. Change what you like. Open **Clouds, rain, fog and sea** for the exact values that Iris shows. The fields are described below.
3. Press **Set**. Only what you changed is sent.

| Field | What it does |
|---|---|
| **Wind**, **Turbulence** | What the aircraft feel. The wind also moves the rain, the clouds and the sea in Iris |
| **Clouds** | Up to three layers, each with a kind, how much of the sky it covers, its base and its top. Only one of them can be cirrus |
| **Rain or snow**, **How much** | Rain, snow or hail. 2 mm/h is light, and from 8 mm/h on Iris shows as much as it can |
| **Visibility** | How hazy the air is, everywhere. 0 is clear air |
| **Top of the fog**, **Visibility in the fog** | A layer of fog from the sea up to this height, so the top has to be higher than the ground. The **Fog** button takes the ground in the middle of your view and adds 800 ft |
| **Sea** | From calm to phenomenal, on the scale of Douglas, or as the wind makes it |
| **Snow on the ground** | How deep it lies, up to 50 cm, whatever falls. Left empty, the weather decides: snow stays when it falls and melts afterwards |
| **Ground** | Dry, wet, with large puddles or flooded. **As the weather leaves it**, rain wets it and it dries again |
| **Sunrise**, **Noon**, **Sunset**, **Night** | That time of the chosen day, by the sun in the middle of your view |
| **Date**, **Time** | In UTC |
| **Stands still** | Stops the sun. The aircraft fly on |

The clock in the corner of the map shows the time of the simulation, not the one on your wall.

## A storm over one town

A place can have a weather of its own: a storm to fly around, fog over one airport, snow in the mountains only.

**The quick way:** right-click the ground, and take one under **Weather here**. Say how far it reaches, and press **Set the weather here**. The same menu ends it again.

**With all the details:** open **More > World > Weather and time**, and choose **New, in this view** under **Where**. Everything below is then about a circle around the middle of your view.
Later the place is in that list by its name, to change it, to move it or to end it.

![A storm of its own over the Alps, set in the dialog](images/weather-place.jpg "The dialog, about one place.")

- It reaches from 1 to 300 km around its middle and begins softly, over the outer fifth of that (at most 4 km). There can be 8 places. Where two overlap, the later one counts.
- Aircraft feel its wind and its turbulence as soon as they fly into it. The runway for a take-off or a landing is chosen by the wind at the airport.
- The map shows it as a fine dotted circle with its name. **Local weather** in the layers of the map hides them.
- The time of day and the sea are the same everywhere.

![A storm in Iris from outside, from inside, and a place with snow on the ground](images/weather-place-iris.jpg "The same storm from outside and from inside, and a place where only the ground is white.")

## Say it

Talos understands "make it rain", "give me fog", "clear the sky", "make it sunset", "set the time to 18:30", "stop the clock" and "back to the present". Also "put a storm over Seville", "give me fog here", "make it snow over viper two", "end the storm", "cover the ground with snow" and "make the ground wet". The [commander](commander.md) can do it too, also in finer steps: "broken clouds at 6000 feet and light snow".

## In Iris

With [Iris connected](iris.md#connect-them) there is nothing to set up. It needs Iris with interface version 1.2 or later. An older one shows its own sky and is not disturbed. One without weather for single places shows only the weather of everywhere.

![Iris in fair weather, with fog in the valleys, at sunset and in rain](images/weather-iris.jpg "Fair, foggy, sunset, rain. The mountains are a rough stand-in for the terrain that Iris normally shows.")

While TALOS runs, it decides. What you set on the debug panel of Iris is replaced by the next change here. When TALOS stops, Iris goes back to its own weather, and its clock runs on from where it is.

## At every start

What TALOS begins with is under `fleetManager` in [config/talos.yaml](../config/talos.yaml): `startWeather` and `startTime`. An empty `startTime` is the present, and `2026-06-21T10:00:00` is a fine summer morning, in UTC.

!!! note "What it does not do"
    - Pilots do not mind clouds, rain or fog. They fly through all of it, and see each other as before.
    - The map on the page stays as it is, but for the circles. Only Iris shows the weather and the light.
    - In Iris rain and snow fall everywhere, also above the clouds.
    - A [recording](scenarios.md#recording-and-playing) holds the aircraft, not the weather, unless you add `ig.env` to `recordedBuses`.

For your own programs, the objects are in [the weather and the time](bus.md#the-weather-and-the-time).
