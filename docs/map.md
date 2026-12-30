# The map and its ground

The earth here looks like a screen in a command centre: a black sky, dark land that gets a little lighter with its height, and thin lines for what matters. It is a chart, not a holiday picture, so that you see the aircraft first.

![The chart from above, with airports, beacons and range rings](images/chart.jpg "Around Innsbruck, with range rings every ten nautical miles.")

## What is on it

- **Height lines**, with every fifth one stronger. The strip at the bottom right says how many feet lie between them. They get closer as you zoom in.
- **Highest points**, small triangles with their height in feet. They come with the relief from open data only.
- **Airports** with their code. Closer up you also see name, height, longest runway, and the runways as they really lie there. Click one for its card, and an order to [land](orders.md#runway) takes that airport.
- **Radio beacons**: VOR and DME, TACAN and NDB, with code and frequency.
- **Towns, borders and a grid** of degrees and minutes.
- **Range rings** around the chosen aircraft, in nautical miles.

**Click on an airport or a beacon** for all there is to know about it. The strip at the bottom right tells you the height under your mouse, and how far away and in which direction it is.

![Seville airport and the beacons around it](images/airport.jpg "Seville, with its runway and frequencies.")

Is it too much? **More > World > Ground** switches each of these off and on, and the browser remembers it.

!!! warning "Not for real navigation"
    Airports and beacons are open data of [OurAirports](https://ourairports.com/data/), made by volunteers. That is good for a simulation, and only for that. Airspaces, airways and waypoints are not in it.

## The 2D map

Press **2D**, and the world goes flat. The aircraft become the symbols of NATO's APP-6, drawn by [milsymbol](https://github.com/spatialillusions/milsymbol).

![The fight over Huelva in 2D, with NATO symbols](images/nato.jpg "The same fight, as a staff officer would want it.")

- **The frame is the side.** Blue is friendly, red is hostile, and green is neutral.
- **The sign inside is what it is.** F for fighter, A for attack, C for cargo, T for trainer, and a sign of their own for civil aircraft.
- **The arrow is where it goes.** Name, type, altitude and speed stand beside it. When it gets crowded, only the name is left.

Everything works as in 3D. You can choose, right-click and mark a route here too, and for routes it is the best place.

## Choosing the ground

**More > World > Ground** also decides what the land is made of:

![Choosing the ground](images/ground.jpg "The source at the top, and what is drawn on it below.")

| Ground | What it needs |
|---|---|
| **Relief from open data** | The internet, or [a file with heights](#heights-without-internet). With neither, you get land, sea and borders without mountains |
| **Your own 3D Tiles** | The address of a `tileset.json`, such as the one that Iris shows. No internet |
| **Cesium, from the internet** | A token of [Cesium ion](https://ion.cesium.com/), free with an account: satellite pictures, shown dark, and heights of the whole earth |

With both your own tiles and a token, choose **Cesium, from the internet**. If the internet is gone, the page falls back to your tiles and says so in the news. Your token stays in your browser and is in no file. Keep it that way, and do not write it into the configuration.

### Showing your own tiles

A page may not open files by itself, so your tiles need a small web server on your computer. With Node, run this in the folder of the `tileset.json`:

```sh
npx http-server --cors -p 8003
```

The address is then `http://localhost:8003/tileset.json`. Where your tiles end, the plain map goes on, 500 m lower.

## Heights without internet

Download one of these files and put it into the folder `heights` of TALOS. That is all. The page shows it within seconds, even while it runs.

| File | One height every | Size | From |
|---|---|---|---|
| [`spain-portugal-15m.pmtiles`](https://github.com/Sanmopre/sen-jsbsim/releases/tag/heights-2) | 15 m | about 1.9 GB | The laser surveys of both countries, by way of [Mapterhorn](https://mapterhorn.com) |
| [`spain-portugal.pmtiles`](https://github.com/Sanmopre/sen-jsbsim/releases/tag/heights-1) | 30 m | about 1 GB | [Terrain Tiles on AWS](https://registry.opendata.aws/terrain-tiles/) |

Both have Spain and Portugal, with the Balearics, the Canaries, Ceuta, Melilla, Madeira and the Azores. For the Azores there is no finer open survey, so they have 30 m in both. If both files are there, the finer one counts.

The rest of the world is in there too, but coarsely, about 2.5 km from one height to the next. With internet, the page gets the details from there.

When you change to a new version of TALOS, move the file along. Or let `folder` of `heightManager` in [config/talos.yaml](../config/talos.yaml) point to one place for all versions.

### Pack another area

With Node, internet and a copy of the repository you can make a file for any place. The four numbers are west, south, east and north:

```sh
npm ci --prefix tools/heights
node tools/heights/pack.js alps --area=5.5,43.5,16.5,48.5
node tools/heights/pack.js alps-15m --area=5.5,43.5,16.5,48.5 --from mapterhorn --detail 13     # every 15 m, where a country has such data
```

The file appears in `heights`, and several files work together. Each is an archive of the open [PMTiles](https://github.com/protomaps/PMTiles) format, with directories that are not compressed. Land is rounded to 1/8 m and the sea to 10 m.

## Good to know

- **What you see is not what the pilots know.** They know the ground [from Iris](iris.md#mountains) only, whatever relief the page shows.
- **The sea may look some 50 m too high or too low** with your own tiles or Cesium's. They count heights from the ellipsoid of WGS84, as the aircraft and Iris do, and over Spain the sea lies about 50 m above it. The relief from open data counts from the sea.
- **Without a graphics card** the page draws more simply and less sharply, and the glass becomes plain and dark. If it only did so because the computer was busy for a while, it goes back to full quality afterwards.
- **What is small or out of sight is drawn with less work.** Close up, an aircraft is drawn exactly as its 3D model is. Farther away it gets lighter versions, in which no corner is off by more than half a pixel.
