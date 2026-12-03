# Slideshow and Daylight wallpapers

The Wallpaper tab offers Picture, Slideshow, and Daylight modes. Each mode uses
the profile's wallpaper layout. Existing profiles open in Picture mode.

## Slideshow

Select at least two built-in or imported images in the gallery. Playback follows
gallery order. The interval choices range from one minute to 24 hours, with a
30-minute default. The profile saves the mode, image choices, and interval.
Returning to Picture keeps the slideshow configuration for later. On startup,
playback begins with the first readable image and a fresh interval.

The desktop service schedules changes against monotonic time and decodes the
next image in its background worker. It leaves the current image visible during
decode and makes at most one swap after a long pause. A bad image is skipped.
Removing a custom image saves the new selection before freeing the gallery slot.
If fewer than two images remain, Picture mode shows the remaining image or the
saved gradient. Portable exports keep built-in slideshow entries and the interval.

## Daylight

Tideglass, Copper Dusk, and Juniper each have a pre-rendered 1920×1200 sequence.
The generator keeps each preset's seed and geometry while varying the palette and
light direction, elevation, warmth, and intensity. Eight authored phases cover
the full day. Each design moves from a cool night palette through dawn and its
familiar midday colors, then through golden hour and a cooler twilight. The
profile saves the selected design. Timing follows the desktop clock and its
fixed UTC offset.

The desktop service derives the current phase from local time, including after
startup, a pause, or an offset change. The image worker blends the two nearest
frames in linear light at five-minute intervals. It caches only the active pair
and gives the compositor a single finished image. Constant portions of the cycle
skip redundant renders. A matching static image provides a fallback if the clock
or an asset is unavailable. A manifest records the frame schedule separately
from the clock policy so future seasonal timing can reuse the same artwork.

The 24 PNGs live in `assets/wallpapers/daylight`. The generation recipe lives in
`tools/daylight_wallpapers.json`. To reproduce the frames, use
`geom_gen` revision `6bf17111d6f148618ea913bb080cc228f4c2a3da` and run
`python3 tools/generate_daylight_wallpapers.py ../geom_gen` from the SrvrOS root.
Use `python3 tools/generate_daylight_wallpapers.py --check` to verify that the
compiled schedule matches the recipe.

## Verification

Use host tests for migration, portable profile behavior, clock boundaries,
rotation deadlines, and worker output. Use a matched QEMU build to verify gallery
selection in normal and compact Settings windows, timed rotation, restart
persistence, and removal. Drive Daylight through dawn, dusk, and midnight, and
check adjacent frame changes, working memory, and desktop redraw frequency.
Run the native checks with `tools/host-env.sh python3
tools/desktop_wallpaper_modes_smoke.py slideshow` and repeat with `daylight` as
the mode.
