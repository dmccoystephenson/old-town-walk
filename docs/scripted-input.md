# Scripted input

`old-town-walk --script FILE --settings SETTINGS [--tiles DIR] [--width W --height H]` runs the interactive loop
with no window. Each line of the script becomes a Strata event (`strata_push_event`) that the same event handling as
the real window reads, so what a key or click does here is what it does for a player. Frames are fixed at 1/60 s,
so a run does not depend on how fast the machine is.

`--settings FILE` is required and is read but never written, so a script starts from known settings (a file with
only `spot_*` lines starts "where you left off", as `tests/cpp/left-off.txt` does). An empty or missing file starts
at the usual start. The program prints the final state as one line of JSON and exits 1 if an `expect` failed
(each failure is described on stderr), 2 for a script that does not parse.

## Lines

`[TIME] STEP`, `#` starts a comment. TIME is a frame (`30`), milliseconds (`1500ms`) or frames after the previous
step (`+30`). A line without TIME happens on the same frame as the line before. Steps on a frame run in order,
each after the events before it were handled; frame N's movement happens after its steps.

| step | does |
|---|---|
| `key NAME` | press and release; `shift+m` holds shift around it |
| `down NAME`, `up NAME` | hold a key (movement keys, shift) / let go |
| `click X Y [BUTTON]` | move the mouse and click, in pixels |
| `click place N` | click landmark N (from 1) on the large map |
| `click map FX FY` | click a spot on the large map, as fractions (0 to 1) of its area |
| `type TEXT` | typed text (what the street search takes after `key slash`) |
| `pad axis NAME V` | set a controller stick or trigger (`leftx lefty rightx righty lt rt`; sticks -1 to 1, up and left negative, triggers 0 to 1) until the next `pad axis` |
| `pad button NAME`, `pad down NAME`, `pad up NAME` | a controller button, tapped for a frame, or held and let go (`a b x y lb rb back start ls rs dpup dpdown dpleft dpright`) |
| `pad connect [NAME]`, `pad disconnect` | plug a controller in (the status line says so) or out |
| `move X Y`, `wheel Y` | mouse move (it reports how far it moved from the last spot, so a held mouse turns the view), scroll |
| `expect FIELD ...` | check the state (below) |
| `dump` | print the state as JSON now |
| `quit` | close the window |

Key names: `a`-`z`, `0`-`9`, `enter`, `esc`, `backspace`, `tab`, `space`, `minus`, `equals`, `lbracket`,
`rbracket`, `comma`, `period`, `slash`, `delete`, `pageup`, `pagedown`, arrows (`left`, `up`, ...), `ctrl`, `shift`.

`expect FIELD VALUE` (numbers within 0.001, otherwise exact), `FIELD != VALUE`, `FIELD ~ TEXT` (contains),
`FIELD < N`, `FIELD > N`, `FIELD near N TOLERANCE`.

Fields: `frame east north yaw pitch height from_start_m mode time panel help_page map_corner hud mouse_held
walk_active walk_next walk_count place_sel nearest_place nearest_place_m status status_visible settings_undo
start_undo walk_speed fly_speed bike_speed view_radius fov sensitivity invert_look reduce_motion query bookmark_count
bookmarks undo_row panel_row street_here pad`.
`east`/`north` are metres from the usual start, `mode` is walk, fly or bike, `panel` is none, help, bigmap, places, streets or bookmarks (`query` is what is typed in the search, `bookmarks` the saved names joined by `; `, `street_here` the street within 40 m),
`pad` is the name a `pad connect` gave, empty with none connected. A controller step feeds the same code the real controller does
(`app/gamepad.h`): the sticks are read each frame, and a button press becomes the key press it stands for, handled with the next
frame's events, so check its result a frame later. `walk_next` is the walk's next stop from 0 (-1 when no walk), `status` is the last message shown.

The scripts in `tests/script/` run under `ctest` against `build/tiles`.
