# Camera

A camera app for Cutefish Desktop: one window with a live viewfinder, a
shutter and a small tool dock for taking photos and recording videos.

Camera is at version 1.0. It is an early release that covers the everyday
path: open a webcam, look at the preview, take JPEG stills and record Motion
JPEG AVI clips. It does not try to be a photo editor, and there is no gallery
tab; the recent-capture button in the dock opens the latest capture or, when
there is none yet, the captures folder.

## Features

- Clean rounded viewfinder that follows the desktop's light or dark theme.
  Nothing is drawn over it while idle; the countdown number or the REC clock
  appears only while active, and a soft flash confirms a saved photo.
- Photo and Video modes, chosen with the pill switch in the header.
- Countdown timer: off, 3 seconds or 10 seconds. The viewfinder shows the
  remaining seconds, and the shutter can be pressed again to cancel.
- Mirror: flips the preview and saved photos left to right. Recorded videos
  stay as the camera saw them.
- Grid lines over the viewfinder.
- Switch camera between the detected V4L2 capture devices with the header
  button (shown when there is more than one camera).
- Recent-capture thumbnail in the dock. Clicking it opens the newest capture
  with the desktop's handler (Cutefish Preview or Video Player); with no
  captures yet it opens the captures folder. A toast after a capture offers
  an Open button as well.
- Empty state: when no webcam is available or one cannot be opened, the
  viewfinder explains what to check and offers a Try Again button. The camera
  is also rescanned when the window regains focus.
- Small Camera Settings dialog, opened from the gear button: choose the
  camera, the capture folder and photo quality (60 to 100, default 92).
- Remembers the selected camera, mirror, grid, timer, capture folder and photo
  quality between runs.

## Screenshots

| Dark | Light |
| --- | --- |
| ![Camera in dark mode](docs/screenshot.png) | ![Camera in light mode](docs/screenshot-light.png) |

The screenshots show the empty state on a machine without a webcam.

## Dependencies

- Cutefish Toolkit (`cutefish-toolkit`, looked up with
  `find_package(CutefishToolkit REQUIRED)`)
- A C++20 compiler (g++ or clang++)
- CMake 3.16 or newer
- Ninja (or any generator CMake supports)
- Linux kernel headers for the V4L2 userspace API (usually already present
  with `linux-libc-dev`)

There is no Qt, GStreamer, OpenCV or FFmpeg dependency. Photo encoding uses
the vendored `stb_image_write.h`, and the toolkit handles decoding MJPEG
frames and the windowing and drawing.

## Build and install

```sh
cmake -S . -B build -G Ninja
cmake --build build
sudo cmake --install build
```

Pass `-DCMAKE_INSTALL_PREFIX=/usr` (or `$HOME/.local`) to install somewhere
other than the default prefix. The binary is installed as `cutefish-camera`.

## Tests

Tests are built when CMake's `BUILD_TESTING` option is on (it is on by
default with `include(CTest)`):

```sh
cmake -S . -B build -G Ninja -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## Runtime paths

| What | Path |
| --- | --- |
| Captured photos and videos | `~/Pictures/Camera` by default, or the folder set in Camera Settings |
| Settings | `~/.config/cutefish/camera.conf` |
| Video first-frame thumbnails | `~/.cache/cutefish/camera/thumbs` |

Photo files are named `IMG_YYYYMMDD_HHMMSS.jpg`; videos are
`VID_YYYYMMDD_HHMMSS.avi`, with a numeric suffix when a name is already
taken. Video thumbnails are stored as `<video file name>.jpg` in the cache
folder and are used only for the recent-capture button.

Settings keys used in `camera.conf`: `Storage/Folder`, `Storage/PhotoQuality`,
`Camera/Device`, `Camera/Mirror`, `Camera/Grid` and `Camera/Timer`.

## Command line

| Flag | Effect |
| --- | --- |
| `--version` | Print the version (1.0.0) and exit |
| `--help` | Print usage and exit |

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `Space` | Shutter: take a photo, start or stop a recording, or cancel a running countdown |
| `Esc` | Cancel the countdown, or stop a recording |
| `M` | Toggle mirror preview and photos |
| `G` | Toggle grid lines |
| `T` | Cycle the timer: off, 3 seconds, 10 seconds |
| `C` | Switch camera |
| `Ctrl+,` | Open Camera Settings |
| `Ctrl+W` | Close the window |
| `Ctrl+Q` | Quit |

`Space` and `Return` also activate a focused tool button, the shutter or the
recent-capture button.

## Architecture

- **Capture session** (`src/capture.*`): `CaptureSession` opens a V4L2 device
  with `mmap` buffers (four buffers) and runs a capture thread around a `poll`
  loop. It negotiates MJPEG/JPEG first, then YUYV, UYVY or YVYU, and
  enumerates only nodes that can capture and stream a supported format.
- **Preview path**: MJPEG frames are decoded once by the toolkit and drawn
  scaled by the `ImageView`; packed YUV frames are converted directly.
  A light temporal denoiser blends each preview pixel with the previous
  denoised preview when the scene is still, and follows the new frame when a
  pixel changes enough that it is movement rather than noise. Preview frames
  are published at most 15 times a second (every camera frame is still used
  while a photo or recording is being captured) and copied into a
  `PreviewFrame` for the UI thread. Only the newest frame is kept: publishing
  replaces any undelivered frame and posts one notification to the event
  loop, so the UI never queues up stale previews. Three frame buffers are
  reused rather than allocated per frame.
- **Stills**: a photo request is queued to the capture thread. A short burst
  of consecutive full-resolution frames (up to six frames, around 200 ms) is
  averaged to cancel sensor noise, then encoded as JPEG at the configured
  photo quality with `stb_image_write` and written atomically (creating
  parent directories).
- **Video**: `AviWriter` writes a Motion JPEG AVI 1.0 file with one video
  stream, `00dc` chunks and an `idx1` index. Raw camera JPEG frames are
  reused when available; YUV frames are encoded at quality 85. The
  first frame of a recording becomes its thumbnail. Stopping joins the
  writer, patches the sizes and emits the saved path.
- **Threading**: photo paths, record start/stop requests, mirror state and
  the latest frame are shared under mutexes or atomics. Callbacks are posted
  back to the loop that opened the session. Closing stops the thread, joins
  it, then unmaps and releases the device.
- **Lifecycle**: the camera opens when the window is focused and is released
  when the window loses focus, is minimized or is closed, so idle CPU stays
  at zero and other apps can use the webcam. A disconnect or unplug reports
  an error, closes the session and shows the empty state with a retry option.
- **Library** (`src/library.*`): scans the captures folder for photos and
  videos, names new files, reads AVI durations and formats sizes and times
  for the recent-capture button and settings.
- **UI** (`src/camera_page.*`, `src/widgets.*`, `src/style.*`): a single
  page with a frosted header, a rounded viewfinder card (optional grid
  overlay, countdown and flash while active) and a control dock (recent
  capture, shutter, mirror, grid, timer). The header and design patterns are
  adapted from Cutefish Clock.

## Third-party notices

`third_party/stb_image_write.h` is Sean Barrett's stb_image_write, dual
licensed under the MIT License or released into the public domain
(Unlicense). See the header file for the full license text.

## License

BSD-3-Clause; see [LICENSE](LICENSE). Copyright (c) 2027 SereneHub123.

The headerbar and design patterns are adapted from Cutefish Clock,
BSD-3-Clause, Copyright 2026 Reion Wong.
