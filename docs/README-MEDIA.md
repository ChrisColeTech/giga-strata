# README media: the banner and the hero GIF

How `docs/images/readme/` was made and how to make it again. The format follows the nxrs README
(centred banner, one line, badges, nav row, a looping hero GIF in which every click is magnified,
ringed and pulsed).

## Banner and social preview

```powershell
python scripts/readme/banner.py
```

Draws `banner.png` (1280x400) and `social-preview.png` (1280x640): the app icon
(`assets/app-icon.svg`, drawn from its rectangles) and the name in Segoe UI Semibold (the app's
face), on the app's background. The name and the colours (`appName`, `bg`, `text1`) are read from
`src/ui/qml/Theme.qml`, so the images follow the app. Needs Pillow. The social preview is uploaded
by hand in the repository's Settings > Social preview.

## Hero GIF

`hero.gif`: 960x640, 12 fps, about 29 s, looping, about 2 MB. Everything in it is real: the release
build of the app, Qwen4-35B-A3B-Heretic Q4_K_M served on both RTX 5090s at a 1,048,576-token
context, and the speed of a real request (about 180 tok/s).

| Beat | Shows |
|---|---|
| 1 | The Models screen; the Qwen4 row's Model config is magnified and clicked |
| 2 | The model config window: header, memory plan, parameters |
| 3 | Context: Custom, then 1048576 typed and committed |
| 4 | The plan updates: both GPUs fill with the 1M-token KV cache (ringed) |
| 5 | Save closes the window |
| 6 | Serve |
| 7 | The rail's Serving |
| 8 | The server loads (sped up), the planner's lines at the top of the log |
| 9 | The first request: Speed (tok/s and prompt speed) ringed |

### Recording

1. Back up the model's config: `%APPDATA%\giga-strata\models\Qwen4-35B-A3B-Heretic-Q4_K_M.json`.
   The story saves a 1M context into it; restore the copy afterwards.
2. Start the release build with `QT_SCALE_FACTOR=2` and size it:
   `python scripts/readme/wincap.py size <pid> 1926 1314`. That is the window's minimum size
   (960x640) at 2x; on a small or disconnected-session desktop (1024x600) the window cannot be
   larger than its minimum, so the capture is 3:2, not 16:9, and the GIF is 960x640.
3. Record: `python scripts/readme/wincap.py cap <pid> <dir>\raw\app.mkv <dir>\raw\ctl.txt` in the
   background (PrintWindow at 12 fps; write `stop` into `ctl.txt` to end it).
4. Drive: `python scripts/readme/drive.py <pid> <dir>`. It clicks through UI Automation
   (`uia.ps1`) and posts the typed digits and Enter as window messages, waits for `/health`, sends
   one chat request, and logs every event with its control's rectangle to `raw\events.txt`.
5. Stop the server (the Serving screen's Stop), close the app by its PID, restore the config.
6. `ffmpeg -i <dir>\raw\app.mkv <dir>\raw\f\%05d.png`.

### Composing

```powershell
python scripts/readme/hero_gif.py <dir> --out docs/images/readme/hero.gif --sheet <dir>\hero-sheet.png
```

The timeline is the `BEATS` table at the top of the script: per beat a map from beat seconds to
capture seconds, the magnifier, ring and click times, and the control rectangles (taken from
`events.txt`). After a new recording, re-time the maps against the new events and read the contact
sheet. The native title bar (31 px at 2x) is cropped off. One palette for the clip
(`palettegen stats_mode=full`, `paletteuse dither=bayer:bayer_scale=4`). Keep the result under
10 MB: frames that change the whole picture (a cut, a dialog opening, the log scrolling) cost the
most. Needs Pillow and ffmpeg.
