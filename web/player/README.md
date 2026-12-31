# Pinball Construction Kit — 2.5D Browser Player

Zero-build vanilla ES module runtime harness driving the C++23 2.5D/Z-elevation WASM pinball simulation.

## Local dev server

1. Build the WASM module first (if not already built):
   ```bash
   emcmake cmake --preset wasm && cmake --build --preset wasm
   ```
2. Serve the repository root over HTTP (required for ES module + `.wasm` MIME loading):
   ```bash
   python3 -m http.server 8088
   ```
3. Open `http://127.0.0.1:8088/web/player/`.

## Controls

- **Left flipper:** `Z`, `Left Shift`, `ArrowLeft`, or touch/click left half of table (Cabinet / Top-Down / Flat 2D)
- **Right flipper:** `/`, `Right Shift`, `ArrowRight`, or touch/click right half of table
- **Plunger:** Hold `Space` or `ArrowDown` (or `LAUNCH` button), release to shoot
- **Nudge:** `X` (left), `.` (right), `ArrowUp` (up)
- **Start / Reset:** `Enter` / `R`

## 2.5D Perspective Viewport & Z-Inspect

- **View presets:** **2.5D Cabinet** (default angled arcade cabinet), **Z-Inspect** (free orbit/pan/zoom), **Top-Down** (perspective overhead), and **Flat 2D** (classic orthographic Canvas2D).
- **Tilt & Angle sliders:** Adjust camera pitch (`0–60°`) and yaw (`-35°–+35°`); **Reset View** restores the preset defaults.
- **Z-Inspect mouse controls:** Left-drag to orbit pitch/yaw, Right-drag or `Shift + Left-drag` to pan, Mouse wheel to zoom.
- **Skyway Ramp (`classic_starter.json` v2):** Shooting up the left orbit climbs the elevated `skyway_ramp` (`z = 0 -> 44`) above the lower pop bumpers (`z = 0..26`) and returns toward the right inlane (`z = 12`).

## Automated Playtesting & Visual Verification

Run the zero-dependency headless Chromium/Brave CDP playtest suite (WASM gameplay + bot soak, pixel-exact dirty-rect vs full-redraw differential checks across 2.5D and Flat 2D, and 2.5D occlusion/cabinet checks):

```bash
node tests/playtest_browser_test.mjs
```

Optional flags and environment variables:
- `node tests/playtest_browser_test.mjs --screenshots=/tmp/pck-shots` — save PNG captures (`full_25d_cabinet.png`, `full_2d_flat.png`, `inlane_slope_25d.png`, `inlane_to_paddle_25d.png`, `on_paddle_25d.png`, `raised_paddle_25d.png`, `skyway_ramp_25d.png`, plus any `*_diff.png` on mismatch).
- `PCK_BROWSER=/path/to/chrome-or-brave` — override automatic browser detection (`/usr/bin/brave-browser`, Chrome, Chromium).
