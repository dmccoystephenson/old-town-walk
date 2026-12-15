# Visual regression tests

Nine fixed views are rendered headless (640x360, and 1920x1080 for one) and compared with the screenshots in `tests/golden/`:
`street_noon`, `street_dusk_lamps`, `from_the_air`, `large_map`, `places_panel`, `guided_walk_panel`, `small_window_help` (the help page in a small window, where it takes the status panel's place) and `help_page_two` (the second help page at the default window size, with the street and place signs hidden so none runs under the text) and `full_hd_hud` (the same HUD at 1920x1080, where the text is larger).
Each is a ctest test named `golden_NAME` (`ctest --test-dir build/app -R golden`).

A pixel counts as different when any colour channel is off by more than 24 (of 255). A view passes while at most 2% of
its pixels differ, so another Mesa or llvmpipe (edge pixels, shadow filtering) still passes, and a broken scene (no
buildings, no sky, a missing panel) fails. The numbers are at the top of `tests/golden.py`.

When a view fails, `build/app/golden-failures/` holds `NAME-actual.png`, `NAME-golden.png` and `NAME-diff.png` (the
differing pixels in red). CI uploads that folder as the `golden-failures` artifact.

## Changing a view on purpose

```
cmake --build build/app --target update_goldens
git diff --stat tests/golden     # look at the new images before committing them
```

That renders every view again and overwrites the golden files. The goldens were made with Mesa llvmpipe
(`LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe`), as the tests do. They need Python with Pillow: CMake uses the
`python3` on the path if it has Pillow, or `-DOTW_GOLDEN_PYTHON=/path/to/python`. Without one the tests are not
registered. The Windows job does not run them (a different renderer); it runs the scripted-input tests.
