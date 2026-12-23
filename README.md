# Old Town Walk

Walk, bike or fly through 2 km by 2 km of Old Town Fort Collins, Colorado, in 3D. Every building's height and roof
is measured from the USGS's airborne lidar survey, and it is built only from open data: the map, elevation, lidar and
roof colours sampled from aerial photographs. Rendered with [Strata](https://github.com/Preponderous-Software/strata).

**[Play it in your browser](https://old-town-walk.play.danielstephenson.dev)**: nothing to install, with touch controls
for phones and tablets. Or **[download it for Windows](https://github.com/dmccoystephenson/old-town-walk/releases/latest/download/old-town-walk-windows.zip)**
(15 MB). For the whole city, see [Ponderosa](https://github.com/Preponderous-Software/ponderosa).

## What's new

These are in the [browser version](https://old-town-walk.play.danielstephenson.dev) and in `main`. The Windows download
(0.9.0) was released before them.

**Buses.** Transfort's buses run through the map on their timetable. **V** hides or shows them; see [Buses](#buses).

| | |
|---|---|
| ![A lime green route 14 bus seen side-on as it crosses Mountain Avenue](docs/images/buses-street.jpg) | ![The browser page with buses at the transit centre, the Bus button and the status panel naming bus 14 and its next stop](docs/images/buses-browser.jpg) |

**Weather and seasons.** By default both go by the date. **C** steps the weather (clear, overcast, rain, snow, fog) and
**Shift+C** the season; in the browser both are also in Settings.

| | |
|---|---|
| ![Old Town Square in autumn, with gold, orange and red trees](docs/images/season-autumn.jpg) | ![The same view in winter while it snows: bare branches and snow on the ground and roofs](docs/images/season-snow.jpg) |

**Christmas lights.** From 25 November to 6 January the eaves around Old Town Square are strung with lights, the street
trees are wrapped and a tree with a star stands in the square. They come on at dusk. **X** steps between auto, on and off.

| | |
|---|---|
| ![The decorated tree in Old Town Square at night, with lit eaves and wrapped street trees](docs/images/lights-square.jpg) | ![A snowy street at night with warm white lights along the eaves and around the tree trunks](docs/images/lights-street.jpg) |

![Old Town Fort Collins from 95 m: downtown at its measured heights, with light roofs, windows and street trees](docs/images/old-town.png)

![A street in Old Town at eye level: shop windows, rows of windows above, and trees along the pavement](docs/images/street.png)

| | |
|---|---|
| ![Flying at dusk over Old Town: the status panel, the guided walk's next landmark and the corner map](docs/images/guided-walk.png) | ![The large map (Shift+M) with the thirteen numbered landmarks, over the view from the air](docs/images/large-map.png) |

*Rendered by the real viewer. Map data © OpenStreetMap contributors (ODbL); elevation and lidar courtesy of the USGS;
roof colours sampled from USDA NAIP imagery.*

## Playing it

**In a browser**, at [old-town-walk.play.danielstephenson.dev](https://old-town-walk.play.danielstephenson.dev). It
needs WebGL 2 and works with a keyboard and mouse or a touch screen: a stick to walk, drag to look, and buttons to
fly, climb and descend. Tiles are downloaded as they are needed, so the map costs about 4 MB to start and 13 MB if you
walk all of it. Your settings, and a note that you have seen the controls, are kept in that browser only, and nothing
about them is reported. On the arcade, the page also says when a milestone is reached (50 m walked, landmarks come to,
taking off), which is added to a daily total that says nothing about who. A link to a spot is made only when you ask for one, and nothing about it is stored or reported. The same
holds for the last spot you left off at (offered as "Continue where you left off" on your next visit) and for bookmarks
you name: they stay in that browser. The controls panel also has Find a street, a guided walk through the landmarks (T starts it
and skips to the next, Shift+T stops it) and dawn, noon, dusk and night buttons (keys 1 to 4).

**On Windows**, download `old-town-walk-windows.zip` from the
[latest release](https://github.com/dmccoystephenson/old-town-walk/releases/latest), unzip it, and double-click
`old-town-walk.exe`. There is nothing to install. It needs OpenGL 4.5, which most PCs from the last decade have. The
program is not code-signed, so Windows SmartScreen may warn about an unknown publisher. Choose **More info**, then
**Run anyway**.

Street signs stand at the crossings, and the status panel names the street you are on. A handful of public historic
places, listed with their sources in `data/landmarks.csv`, show their name as you come near and a sentence of history
when you reach them; in the browser, the Places list in the help panel takes you straight to one.

The bike rides like one: it builds up speed, coasts, turns in arcs, and cannot move sideways.

## Buses

Transfort's buses run through the map on their real timetable: the game's clock (the sun, and the clock in the status
panel; `[` and `]` and 1 to 4 move it) picks the time, and today's date in Colorado picks the day, so at noon on a
Wednesday the buses are where Transfort's Wednesday schedule says. They keep to their routes, wait at stops, and take the
colour of their route. V hides or shows them, and the status panel names a bus that is near. The timetable is data, not
live positions, and the feed is Transfort's, so it is not in this repository:

```
uv run python tools/build_transit.py     # downloads the feed, writes build/tiles/old-town.transit
```

Without that file there are no buses. The file is good until its feed ends; after that the game says the timetable has run
out. `--buses --date YYYYMMDD` draws them in a `--headless` render (which is otherwise without, so it comes out the same on
any day), and `--transit FILE` names another timetable.

## Measured buildings

Every building's height and roof come from the USGS's airborne lidar survey of Fort Collins, and its roof colour from
aerial photographs. Before, all but 4% of buildings were one of two default boxes.

| Before | Now |
|---|---|
| ![Downtown from the air before: flat grey boxes of two heights](docs/images/buildings-air-before.jpg) | ![Downtown from the air now: buildings at their measured heights, with parapets, cornices, windows and light roofs](docs/images/buildings-air-now.jpg) |
| ![A street in Old Town before: blank walls](docs/images/buildings-street-before.jpg) | ![The same street now: shop windows on the ground floor, rows of windows above, and the street's trees](docs/images/buildings-street-now.jpg) |
| ![A street of houses before: a gable on every house, no trees](docs/images/buildings-houses-before.jpg) | ![The same houses now: gabled and hipped roofs as surveyed, and the trees the survey found](docs/images/buildings-houses-now.jpg) |

- **Heights.** The lidar is gridded to one metre (`data/raw/lidar-ndsm.tif`): the height of whatever stands above the
  ground in each cell. A footprint's cells give its eave and its roof. Cells under a tree's leaves are left out, since a
  pulse that splits on leaves gives itself away.
- **Roofs.** The footprint is turned square to its walls and covered with rectangles, which may overlap like the wings
  of a house. Flat, gabled and hipped roofs over those rectangles are each fitted to the lidar, with the pitch and eave
  free, and the one that fits clearly best is kept. A flat roof with a higher block on it gets that block, and a church
  gets its steeple. A building OSM splits into parts is drawn part by part.
- **Walls.** Rows of windows a storey apart, a glass front at street level on shops in the commercial district, a
  parapet and cornice on larger flat-roofed buildings, and no windows on a wall shared with the neighbour.
- **Colours.** Roof colours are sampled from aerial photographs (`data/raw/roof-colours.csv`, one colour a roof; the
  photographs themselves are not kept). Walls follow OSM's tags where mappers gave them, a few sourced facts in
  `data/building-overrides.csv`, and otherwise palettes by the kind of building.
- **Trees.** The survey also finds the trees: 23,000 of them, each at its measured height and crown width, where OSM
  maps about 900. Trees are drawn in full near you and thinned further out.

`uv run old-town-walk accuracy` compares every surveyed building as drawn with the lidar, cell by cell:

| | Median error | Within 1 m |
|---|---|---|
| Before: a default by kind | 1.98 m | 15% |
| Now: fitted to the lidar | 0.30 m | 98.7% |

The model is fitted to the same lidar it is measured against, so the second row says how well the shapes can follow
the survey, not how well they would predict a building it did not see. The survey dates from 2013: about 600 buildings
put up since then, or under trees it saw instead, fall back on their OSM tags and kind.

## Then and now

Old Town in old photographs, beside roughly the same view in the viewer today. The map shows the streets and buildings
of now, so the rail yards and streetcars are gone, and the views are matched by hand rather than exactly. The foothills
are missing because the map stops 2 km out.

| Then | Now |
|---|---|
| ![1929 aerial photograph looking west over the Cache la Poudre River, with Linden Street leading into town and the foothills beyond](docs/images/then-1929-looking-west.jpg) | ![The viewer looking west toward downtown along Linden Street](docs/images/now-looking-west.jpg) |
| **1929.** Looking west over the river, with Linden Street leading into town. | **Today, in the viewer.** |
| ![1929 aerial photograph looking east over downtown, with rail yards in the foreground and Mountain Avenue along the right](docs/images/then-1929-looking-east.jpg) | ![The viewer looking east over the same part of downtown](docs/images/now-looking-east.jpg) |
| **1929.** Looking east over downtown, with Mountain Avenue along the right. | **Today, in the viewer.** |
| ![1940 postcard of a streetcar at the intersection of Mountain and College Avenues and Linden Street](docs/images/then-1940-intersection.jpg) | ![The viewer at the intersection of Mountain and College Avenues and Linden Street](docs/images/now-intersection.jpg) |
| **1940 postcard.** Mountain and College Avenues at Linden Street. | **Today, in the viewer.** Same intersection, camera angle approximate. |

*The 1929 photographs are from the Colorado State University archives and the postcard is from the Curt Teich collection at
the Newberry Library. All three are in the public domain in the United States; `NOTICE.md` has sources.*

## Controls

Press **H** to see the controls at any time. On the desktop it shows two pages (H again for the second, a third press
hides them); this table is both pages, word for word (a test keeps the two the same). They work in the desktop viewer and, mostly, in a browser with a keyboard.

<!-- controls:begin -->
| Key | What it does |
|---|---|
| WASD | move |
| mouse | look (arrows too) |
| Shift | go faster |
| wheel PgUp PgDn | slower / faster |
| - = | shorter / longer view |
| , . | mouse sensitivity |
| 9 0 | field of view |
| I | invert mouse |
| Z | hold to zoom |
| Space | jump |
| F | fly / land |
| B | get on / off the bike |
| E Q | fly up / down |
| [ ] | time of day |
| R | to start (again: undo) |
| P | screenshot |
| Tab | status panel on / off |
| Backspace | reset (again to undo) |
| H | more keys, then hide |
| Esc | hide help, free mouse |
| M | map on / off |
| Shift+M | big map: click to go |
| G | list the landmarks |
| / | find a street |
| K | bookmarks |
| C | next weather |
| Shift+C | next season |
| X | Christmas lights |
| 1 2 3 4 | dawn noon dusk night |
| V | buses on / off |
| T | guided walk, then skip |
| Shift+T | stop the guided walk |
| Pad sticks | move / look |
| Pad A B Y X | jump bike fly places |
| Pad d-pad | speed / street / marks |
| Pad Start Back | help / large map |
<!-- controls:end -->

On a touch screen, use the on-screen stick and buttons, plus the Settings section of the controls panel, which the **?**
button opens. Zoom, field of view and screenshots need a keyboard.

What the keys do in more detail:

| Key | What it does |
|---|---|
| WASD | Move. On foot you stop at walls; in the air you follow your view. |
| Mouse or arrow keys | Look |
| Shift | Go faster: run, fly four times as fast, or sprint on the bike. The panel shows the speed you are going. |
| Space | Jump. In the air, Space climbs. |
| F | Fly, or land on the ground outside any building. On the bike, either F or R gets you off. |
| E or Space, Q | Climb and descend while flying. Ctrl descends too, on the desktop. |
| Mouse wheel, or Page Up and Page Down | Set your speed: 5 to 800 m/s flying, 3 to 40 m/s on the bike, 0.7 to 14 m/s on foot |
| `-` and `=` | Shorten or lengthen the view, 200 to 1,500 m |
| `,` and `.` | Mouse sensitivity |
| 9 and 0 | Field of view, 40 to 110 degrees |
| I | Invert the mouse's up and down |
| Z | Hold to zoom in on something far away |
| B | Get on or off the bike: W pedals, S brakes and backs up, A and D steer, Shift goes faster |
| M | Show or hide the map in the corner (the desktop viewer remembers it), also with the Map button in a browser. Shift+M, or a click on the map, opens it large, where a click on a spot or a numbered landmark takes you there. Esc or M closes it. |
| G | Desktop: list the landmarks. A number key (1 to 9, 0 for the tenth), a click or Enter takes you to one and tells a little of its history; the arrow keys choose, T starts the guided walk, Esc or G closes. The large map numbers the landmarks the same way. In a browser, G opens the controls panel at its Places section, which does the same. |
| `/` | Desktop: find a street by name. Type part of it (each word has to begin a word of the name, so `mountain` finds both Mountain Avenues and `college ave` the one street), choose with the arrow keys or the mouse, and Enter or a click puts you on the street, facing along it. Backspace edits, Esc closes. In a browser, the Find a street section of the controls panel does the same. |
| K | Desktop: bookmarks. The first row, or S, saves where you are (named `Bookmark 1 near <street>`, with your view and whether you were on foot, on the bike or flying); Enter or a click on a row goes back there; X, Delete or the `x` at the end of a row deletes it, and U or the Undo row that appears puts it back until the panel closes. Esc or K closes the panel. Up to 20, kept in the settings file with the rest. In a browser, the Bookmarks section of the controls panel does the same. |
| R | Back to where you started. R again straight away goes back to where you were. |
| 1, 2, 3, 4 | Jump to dawn, noon, dusk or night, also with the buttons in a browser's controls panel. The clock times differ: the browser has the real midsummer sun (dusk at 20:15), the desktop a sun that rises at 06:00 and sets at 18:00 (dusk at 17:46), so dawn comes just after sunrise and dusk just before sunset in both. |
| T | Start a guided walk through the landmarks in order. The panel says how far the next one is and which way, and its sentence shows on arriving. T again skips one, Shift+T stops. In a browser the Places section of the controls panel has a button for it too. |
| `[` and `]` | Time of day. Street lamps and lit windows come on as the sun goes down, and the posts stand all day. |
| C, Shift+C | Weather and season. C steps through auto, clear, overcast, rain, snow and fog; Shift+C through auto, spring, summer, autumn and winter. Auto goes by the date: each day has its own weather, drawn from the odds of that month in Fort Collins (no weather service is asked), and the season is the calendar's. Snow whitens the ground and the roofs, rain and snow fall around you, fog and rain close the view in, and the trees turn gold and red in autumn and stand bare in winter. Both are kept, and are in the browser's Settings too. |
| X | Christmas lights: auto (25 November to 6 January), on or off. In season the eaves around Old Town Square are strung with warm white, the street trees are wrapped, and a decorated tree with a star stands in the square. They come on at dusk. `--holiday-lights auto\|on\|off` does the same from the command line. |
| P | Save a screenshot, as a download in a browser |
| L | Browser only: share a link to where you are, with your view, mode and the time of day. The controls panel has a button for it. |
| Tab | Hide or show the status panel. In a browser, Settings has a row for it too, for phones. |
| Backspace | Put every setting back to its default. Press it again straight away to undo. |
| Esc | Close the controls if they are open, otherwise free the mouse. A click takes it back. On the desktop, Esc again quits. |

### Game controller

On the desktop a game controller works as well as the keyboard and mouse (any one SDL3 knows as a gamepad: Xbox, PlayStation,
Switch Pro and the like). Plugging one in or out is noticed at once, and the status line says "Controller connected: NAME" for
a moment. A button does what its key does, so each rule is the same as above.

| Controller | What it does |
|---|---|
| Left stick | Walk, strafe, pedal and steer: a half push is slower, and a small wobble inside the dead zone does nothing |
| Right stick | Look (the mouse sensitivity and invert settings apply) |
| Left trigger, right trigger or left stick click | Go faster (Shift) |
| A | Jump. In the air, A climbs |
| B | Get on or off the bike (B). B closes the help, Places, the street search and bookmarks. |
| Y | Fly, or land (F) |
| Right and left bumper | Climb and descend while flying |
| D-pad up and down | Faster and slower (Page Up, Page Down) |
| D-pad left and right | Find a street (/) and bookmarks (K) |
| X | List the landmarks (G) |
| Right stick click | Start the guided walk, then skip a stop (T) |
| Start | Show the controls, the second page, then hide them (H) |
| Back (View) | Open the large map (Shift+M); Back or B closes it. Picking a spot there needs the mouse. |
| D-pad or left stick, A, B | In a list (Places, street search results, bookmarks): move, choose, and back out. In Places Y starts the guided walk; in bookmarks X deletes the row and Y puts it back. Typing a street name needs a keyboard. |

The desktop viewer remembers your settings between runs, and where you were: the next run starts there, on foot, in the
air or on the bike, and R still takes you to the usual start. A start given on the command line (`--east`, `--north`,
`--yaw`, `--pitch`, `--fly` or `--bike`) is used instead. Both are kept in `old-town-walk/settings.txt` under your user configuration
folder (delete the `spot_` lines to start from the usual start again). To keep the view level on the bike, change its line `reduce_motion 0` to `reduce_motion 1` while the game is
closed (the file appears after the first run). The browser follows your system's reduced-motion setting instead.

The size of the text and panels follows the window: 16 pixel text at 720 lines, smaller in a small window (so the help, the
lists and the map fit a 640x360 window) and larger on a big or high-resolution screen (twice as large at 4K), between
0.75 and 2 times. To choose a size, set `ui_scale 1.5` in the settings file (any value from 0.75 to 2; `ui_scale 0`, the
default, follows the window), or pass `--ui-scale 1.5` for one run. Panels that cannot share a small window give way: the
status panel hides while the help is open.
`old-town-walk --help` lists the command-line options.

## Building it

The map pipeline and the C++ that loads, streams and walks the tiles are
[streetkit](https://github.com/Preponderous-Software/streetkit), pinned to a commit in `streetkit.ref` and
`pyproject.toml`; this repository holds Old Town's data, the game, and the browser page. `old-town-walk` is
streetkit's command, run from this folder.

Needs Python 3.12 via [uv](https://docs.astral.sh/uv/), CMake ≥ 3.24, a C++17 compiler and OpenGL 4.5. The build is
offline apart from fetching Strata.

```sh
uv run old-town-walk verify     # the data matches data/raw/SOURCES.json
uv run old-town-walk build      # -> build/tiles/
cmake -S . -B build/app && cmake --build build/app -j4
./build/app/old-town-walk       # finds build/tiles by itself; --tiles DIR picks another folder
```

To refresh the data, `uv run old-town-walk fetch` downloads it into `build/fetched`, which is never committed, because a
full OpenStreetMap download carries contributor names and business contact details. `uv run old-town-walk sanitize` then
reduces it to the geometry and the few tags the build reads. `uv run old-town-walk names` refreshes `data/raw/street-names.csv`,
the street names on the signs. `uv run --group lidar old-town-walk lidar` downloads the
survey's point tiles (about 260 MB, into `build/fetched/lidar`) and grids them, and `uv run old-town-walk roofs`
samples the roof colours from aerial photographs it downloads into `build/fetched`.

Headless, with `LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe` where there is no GPU:

```sh
./build/app/old-town-walk --headless --yaw 90 --walk-ahead 30 --screenshot out.png
./build/app/old-town-walk --headless --radius 300 --pass-east -900 --bench 20
./build/app/old-town-walk --headless --bench 120 --bench-walk    # frame stats while a walk streams tiles
./build/app/old-town-walk --headless --hud --map --screenshot out.png    # the status panel and corner map drawn on the frame
```

`--big-map`, `--places`, `--streets TEXT` (the street search with TEXT typed), `--bookmarks` (from `--settings`) and
`--guided` draw the large map and each panel the same way, and `--help-panel` (`--help-more` for its second page) the help;
`--width W --height H` and `--ui-scale S` choose the window and the text size. `old-town-walk --help` lists every option.

A tile is uploaded in steps, `--upload-budget MS` (default 2) milliseconds a frame, so walking into a new tile does not stall
a frame; `--upload-budget 0` uploads a whole tile at once, as before. Renders and screenshots always have whole tiles.

Scripted input: `--script FILE --settings FILE` plays key presses and clicks into the real event loop with no window,
checks `expect` lines and prints the final state as JSON; `ctest` runs `tests/script/*.script` this way
([docs/scripted-input.md](docs/scripted-input.md)).

### The browser build

The page in `web/` runs the same tiles and walker on Strata's WebGL 2 backend and web kit.

```sh
source /path/to/emsdk/emsdk_env.sh     # emsdk 6.0.11, Strata's pin
uv run old-town-walk build
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web -j8
uv run python tools/build_site.py build-web build/tiles web-site
python3 -m http.server 8000 --directory web-site
```

`web/smoke/smoke.cjs` plays it in headless Chromium, on a desktop and a phone profile, with real input.

## How the tiles work

- **The grid is global.** A tile is a 500 m square of UTM zone 13N, named by `floor(east / 500)` and
  `floor(north / 500)`. Its name never depends on which area was built, so areas can grow without renaming.
- **Tiles are self-contained.** Positions are relative to the tile's north-west corner, and the viewer adds the offset
  on load. Precision stays the same wherever the tile is, which suits 32-bit floats.
- **No seams.** Neighbours share their edge samples, and each height grid has one extra row all round so normals match
  across the edge. A feature belongs to the tile holding its centre, and may overhang into the next tile.
- **Streaming is a pure function.** streetkit's `streaming.h` takes the position and what is loaded, and returns what to load
  and unload. A tile loads within the load radius, stays until 200 m beyond it, and the budget keeps Strata under its
  limit of 256 meshes at four meshes a tile.
- **Terrain is a static mesh per tile**, not `strata_set_terrain`, because Strata holds one terrain tile at a time.

The layout is documented at the top of `streetkit/tiles.py` in [streetkit](https://github.com/Preponderous-Software/streetkit). `manifest.txt` lists every tile with its size and hash.

## Limits

- Tiles are read on a worker thread, but each is uploaded to the graphics card on the main thread, one a frame, and there is no level of detail for buildings and ground (only trees thin out with distance).
- The lidar is from 2013. Buildings put up since then get their height from OSM tags or a default by kind.
- Roofs are flat, gabled or hipped over rectangles; mansards, domes and curved roofs are not modelled, and footprints
  that are not square to their walls get a simple hip.
- Wall colours are mostly palettes by kind of building: neither the map nor the survey can see a wall.
- Water is only a colour, you can walk on it, and bridges are not modelled.

## License

The code is MIT (see `LICENSE`). The data is not: see `NOTICE.md`. Map data © OpenStreetMap contributors, under the
Open Database License. Elevation and lidar courtesy of the U.S. Geological Survey; roof colours sampled from USDA NAIP
imagery.
