Old Town Walk: a 3D demo of Old Town Fort Collins

A walkable, flyable 3D model of 2 km by 2 km of Old Town Fort Collins, Colorado, built only from open data: the
map, elevation, airborne lidar for the heights of buildings and trees, and roof colours sampled from aerial photographs.
Nothing to install.

To run it, unzip this folder and double-click old-town-walk.exe. Keep the tiles folder beside it.

Windows may warn that the program is from an unknown publisher, because it is not code-signed. To run it anyway,
choose "More info" and then "Run anyway".

Controls
  W A S D          move
  Mouse or arrows  look
  Shift            go faster
  Mouse wheel      slower or faster (Page Up and Page Down too)
  - and =          shorter or longer view
  , and .          mouse sensitivity
  9 and 0          field of view
  I                invert the mouse
  Z                hold to zoom
  Space            jump
  F                fly, and F again to land
  B                get on or off the bike: W pedals, S brakes and backs up, A and D steer
  E or Space       climb while flying
  Q or Ctrl        descend while flying
  [ and ]          time of day
  1 2 3 4          dawn, noon, dusk, night
  M                show or hide the map; Shift+M opens it large, and a click on it goes there
  G                list the landmarks: a number key, a click or Enter goes to one and tells its history
  /                find a street by name
  K                bookmarks: save this spot, or go back to one
  T                guided walk through the landmarks; T again skips one, Shift+T stops
  R                back to the start; R again straight away goes back to where you were
  P                save a screenshot
  Tab              hide the status panel
  Backspace        put every setting back to its default; press it again straight away to undo
  H                show the controls; H again shows a second page, then hides them
  Esc              close the controls if they are open, then free the mouse (click to take it
                   back); Esc again quits

A game controller works too (anything Windows and SDL3 know as a gamepad): the left stick walks, the right stick looks,
a trigger runs, A jumps, B gets on or off the bike, Y flies and lands, the bumpers climb and descend, the d-pad's up and down
change the speed, left and right open the street search and the bookmarks, X lists the landmarks, Start shows the controls
and Back opens the large map. In a list, the d-pad and A choose and B backs out.

The text and panels follow the size of the window. To pick a size yourself, put the line ui_scale 1.5 in the settings file
(0.75 to 2; 0, the default, follows the window).

It needs a graphics card with OpenGL 4.5, which most PCs from the last decade have.

Your settings, and where you were, are kept between runs, so the game starts where you left off (R goes to the usual start), in %APPDATA%\old-town-walk\settings.txt (paste %APPDATA% into the File Explorer
address bar to find it). To keep the view level on the bike, close the game and change the line reduce_motion 0 in
that file to reduce_motion 1 (the file appears after the first run). Delete the file to go back to the defaults and the usual start.

See NOTICE.txt for the data licences. Map data is (c) OpenStreetMap contributors under the Open Database License.
Elevation data and lidar are courtesy of the U.S. Geological Survey, 3D Elevation Program. Roof colours are sampled
from USDA NAIP imagery.
