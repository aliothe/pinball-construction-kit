# Pinball Construction Kit — Browser Player

Zero-build vanilla ES module runtime harness driving the C++23 WASM pinball simulation.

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

- **Left flipper:** `Z`, `Left Shift`, `ArrowLeft`, or touch/click left half of table
- **Right flipper:** `/`, `Right Shift`, `ArrowRight`, or touch/click right half of table
- **Plunger:** Hold `Space` or `ArrowDown` (or `LAUNCH` button), release to shoot
- **Nudge:** `X` (left), `.` (right), `ArrowUp` (up)
- **Start / Reset:** `Enter` / `R`
