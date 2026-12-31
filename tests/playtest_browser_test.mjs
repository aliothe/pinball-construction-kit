import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import fs from 'node:fs/promises';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const REPO_ROOT = path.resolve(__dirname, '..');

const MIME_TYPES = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'application/javascript; charset=utf-8',
    '.mjs': 'application/javascript; charset=utf-8',
    '.json': 'application/json; charset=utf-8',
    '.css': 'text/css; charset=utf-8',
    '.wasm': 'application/wasm',
    '.png': 'image/png',
    '.svg': 'image/svg+xml',
};

function parseCliArgs(argv) {
    let screenshotsDir = null;
    for (let i = 0; i < argv.length; i += 1) {
        const arg = argv[i];
        if (arg.startsWith('--screenshots=')) {
            screenshotsDir = arg.slice('--screenshots='.length).trim() || null;
        } else if (arg === '--screenshots' && i + 1 < argv.length) {
            screenshotsDir = argv[i + 1].trim() || null;
            i += 1;
        }
    }
    return { screenshotsDir };
}

function detectBrowserBinary() {
    const candidates = [
        process.env.PCK_BROWSER,
        '/usr/bin/brave-browser',
        '/usr/bin/google-chrome',
        '/usr/bin/google-chrome-stable',
        '/usr/bin/chromium',
        '/usr/bin/chromium-browser',
    ].filter(Boolean);

    for (const candidate of candidates) {
        const probe = spawnSync(candidate, ['--version'], { encoding: 'utf8', timeout: 4000 });
        if (probe.status === 0) {
            return { bin: candidate, version: (probe.stdout || probe.stderr || '').trim() };
        }
    }
    throw new Error(
        `No usable headless Chromium-family browser found. Checked: ${candidates.join(', ')}. Set PCK_BROWSER to override.`,
    );
}

function buildHarnessHtml() {
    return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8" />
<title>PCK Playtest Harness</title>
<style>
  html, body { margin: 0; padding: 0; background: #080b14; }
  canvas { display: block; }
</style>
</head>
<body>
<script type="module">
import { createPinballRuntime } from '/web/engine-loader.js';
import { createPinballRenderer25D } from '/web/player/pinball-renderer-25d.js';
import { createPinballRenderer } from '/web/player/pinball-renderer.js';
import { buildPinballCameraMatrices, projectPointToScreen, vec3 } from '/web/player/math3d.js';

let starterJson = '';
let starterTable = null;

function assertFiniteNumber(val, label) {
    if (typeof val !== 'number' || !Number.isFinite(val)) {
        throw new Error(\`Non-finite \${label}: \${val}\`);
    }
}

function validateSnapshotNumbers(snap, label) {
    assertFiniteNumber(snap.tickIndex, label + '.tickIndex');
    assertFiniteNumber(snap.elapsedSeconds, label + '.elapsedSeconds');
    assertFiniteNumber(snap.hud.score, label + '.hud.score');
    assertFiniteNumber(snap.hud.ballNumber, label + '.hud.ballNumber');
    assertFiniteNumber(snap.hud.ballsRemaining, label + '.hud.ballsRemaining');
    for (let i = 0; i < snap.balls.length; i += 1) {
        const b = snap.balls[i];
        assertFiniteNumber(b.position.x, \`\${label}.balls[\${i}].position.x\`);
        assertFiniteNumber(b.position.y, \`\${label}.balls[\${i}].position.y\`);
        assertFiniteNumber(b.position.z, \`\${label}.balls[\${i}].position.z\`);
        assertFiniteNumber(b.velocity.x, \`\${label}.balls[\${i}].velocity.x\`);
        assertFiniteNumber(b.velocity.y, \`\${label}.balls[\${i}].velocity.y\`);
        assertFiniteNumber(b.velocity.vz, \`\${label}.balls[\${i}].velocity.vz\`);
    }
    for (let i = 0; i < snap.flippers.length; i += 1) {
        assertFiniteNumber(snap.flippers[i].currentAngleRad, \`\${label}.flippers[\${i}].currentAngleRad\`);
    }
}

function makeCanvas(width, height) {
    const c = document.createElement('canvas');
    c.style.width = width + 'px';
    c.style.height = height + 'px';
    c.width = width;
    c.height = height;
    document.body.appendChild(c);
    return c;
}

function makeScriptedFrames() {
    const baseSnap = {
        tickIndex: 0,
        elapsedSeconds: 0,
        hud: {
            score: 0,
            highScore: 0,
            ballNumber: 1,
            ballsRemaining: 3,
            totalBalls: 3,
            multiplier: 1,
            comboCount: 0,
            activeBallCount: 1,
            phase: 'BallInPlay',
            ballSaveActive: true,
            ballSaveRemainingSeconds: 8,
            tilted: false,
            tiltWarnings: 0,
            statusBanner: '',
        },
        balls: [],
        flippers: starterTable.flippers.map((f) => ({
            id: f.id,
            side: f.side === 'left' ? 'Left' : 'Right',
            pivot: { ...f.pivot },
            length: f.length,
            baseRadius: f.baseRadius,
            tipRadius: f.tipRadius,
            currentAngleRad: f.restAngleRad,
        })),
        plungers: [{
            id: starterTable.plunger.id,
            position: { ...starterTable.plunger.position },
            width: starterTable.plunger.width,
            height: starterTable.plunger.height,
            pullRatio: 0,
        }],
        bumpers: starterTable.bumpers.map((b) => ({
            id: b.id,
            position: { ...b.position },
            radius: b.radius,
            flashIntensity: 0,
        })),
        slingshots: starterTable.slingshots.map((s) => ({
            id: s.id,
            flashIntensity: 0,
        })),
        targets: starterTable.targets.map((t) => ({
            id: t.id,
            kind: t.kind === 'drop' ? 'Drop' : 'Standup',
            bankId: t.bankId || '',
            dropped: false,
            flashIntensity: 0,
        })),
        rollovers: starterTable.rollovers.map((r) => ({
            id: r.id,
            occupied: false,
            flashIntensity: 0,
        })),
        spinners: starterTable.spinners.map((sp) => ({
            id: sp.id,
            spinAngleRad: 0,
            spinVelocity: 0,
        })),
        saucers: starterTable.saucers.map((sc) => ({
            id: sc.id,
            hasBall: false,
            flashIntensity: 0,
        })),
        lamps: starterTable.lamps.map((l) => ({
            id: l.id,
            position: { ...l.position },
            radius: l.radius,
            color: l.color,
            groupTag: l.groupTag,
            intensity: 0.2,
        })),
    };

    const cloneSnap = (overrides = {}) => {
        const s = structuredClone(baseSnap);
        Object.assign(s, overrides);
        if (overrides.hud) s.hud = { ...baseSnap.hud, ...overrides.hud };
        return s;
    };

    const frames = [];
    // 1. inlane_entry
    frames.push({
        name: 'inlane_entry',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 1,
            elapsedSeconds: 0.1,
            balls: [{ position: { x: 54, y: 610, z: 0 }, radius: 10, velocity: { x: 120, y: 180, vz: 0 } }],
        }),
    });
    // 2. identical_skip
    frames.push({
        name: 'identical_skip',
        dt: 1 / 60,
        expectSkip: true,
        snap: cloneSnap({
            tickIndex: 1,
            elapsedSeconds: 0.1,
            balls: [{ position: { x: 54, y: 610, z: 0 }, radius: 10, velocity: { x: 120, y: 180, vz: 0 } }],
        }),
    });
    // 3. inlane_slope
    frames.push({
        name: 'inlane_slope',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 2,
            elapsedSeconds: 0.12,
            hud: { score: 250, highScore: 250 },
            balls: [{ position: { x: 84, y: 659, z: 0 }, radius: 10, velocity: { x: 150, y: 95, vz: 0 } }],
        }),
    });
    // 4. inlane_to_paddle
    frames.push({
        name: 'inlane_to_paddle',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 3,
            elapsedSeconds: 0.14,
            balls: [{ position: { x: 118, y: 677, z: 0 }, radius: 10, velocity: { x: 160, y: 80, vz: 0 } }],
        }),
    });
    // 5. on_paddle
    frames.push({
        name: 'on_paddle',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 4,
            elapsedSeconds: 0.16,
            balls: [{ position: { x: 142, y: 694, z: 0 }, radius: 10, velocity: { x: 40, y: 20, vz: 0 } }],
        }),
    });
    // 6. raised_paddle
    {
        const s = cloneSnap({
            tickIndex: 5,
            elapsedSeconds: 0.18,
            balls: [{ position: { x: 126, y: 678, z: 0 }, radius: 10, velocity: { x: 0, y: 0, vz: 0 } }],
        });
        s.flippers[0].currentAngleRad = -0.52;
        frames.push({ name: 'raised_paddle', dt: 1 / 60, snap: s });
    }
    // 7. bumper_flash
    {
        const s = cloneSnap({
            tickIndex: 6,
            elapsedSeconds: 0.2,
            hud: { score: 1250, highScore: 1250, ballNumber: 2 },
            balls: [{ position: { x: 165, y: 250, z: 0 }, radius: 10, velocity: { x: 420, y: -520, vz: 0 } }],
        });
        s.bumpers[0].flashIntensity = 0.9;
        s.lamps[3].intensity = 1.0;
        frames.push({ name: 'bumper_flash', dt: 1 / 60, snap: s });
    }
    // 8. skyway_ramp
    frames.push({
        name: 'skyway_ramp',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 7,
            elapsedSeconds: 0.22,
            hud: { score: 3500, highScore: 3500, ballNumber: 2, multiplier: 2 },
            balls: [{ position: { x: 245, y: 195, z: 44 }, radius: 10, velocity: { x: 300, y: 80, vz: 0 } }],
        }),
    });
    // 9. plunger_pull
    {
        const s = cloneSnap({
            tickIndex: 8,
            elapsedSeconds: 0.24,
            balls: [{ position: { x: 380, y: 700, z: 0 }, radius: 10, velocity: { x: 0, y: 0, vz: 0 } }],
        });
        s.plungers[0].pullRatio = 0.95;
        frames.push({ name: 'plunger_pull', dt: 1 / 60, snap: s });
    }
    // 10. ball_drain
    frames.push({
        name: 'ball_drain',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 9,
            elapsedSeconds: 0.26,
            hud: { activeBallCount: 0 },
            balls: [],
        }),
    });
    // 11. tilt_start
    frames.push({
        name: 'tilt_start',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 10,
            elapsedSeconds: 0.28,
            hud: { tilted: true, tiltWarnings: 3, statusBanner: 'TILT!' },
            balls: [{ position: { x: 180, y: 400, z: 0 }, radius: 10, velocity: { x: 0, y: 150, vz: 0 } }],
        }),
    });
    // 12. tilt_shake_end (finishes shake, full redraw clears shake offset)
    frames.push({
        name: 'tilt_shake_end',
        dt: 0.5,
        snap: cloneSnap({
            tickIndex: 11,
            elapsedSeconds: 0.78,
            hud: { tilted: true, tiltWarnings: 3, statusBanner: 'TILT!' },
            balls: [{ position: { x: 186, y: 410, z: 0 }, radius: 10, velocity: { x: 0, y: 150, vz: 0 } }],
        }),
    });
    // 13. tilt_post_shake_partial (true partial redraw while tilted)
    frames.push({
        name: 'tilt_post_shake_partial',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 12,
            elapsedSeconds: 0.8,
            hud: { tilted: true, tiltWarnings: 3, statusBanner: 'TILT!' },
            balls: [{ position: { x: 192, y: 420, z: 0 }, radius: 10, velocity: { x: 0, y: 150, vz: 0 } }],
        }),
    });

    return frames;
}

function compareImageData(imgA, imgB) {
    const dataA = imgA.data;
    const dataB = imgB.data;
    const w = imgA.width;
    const h = imgA.height;
    let diffPixels = 0;
    let nonEdgeDiffPixels = 0;
    let maxChannelDelta = 0;
    let nonEdgeMaxDelta = 0;
    let minX = w;
    let minY = h;
    let maxX = -1;
    let maxY = -1;

    for (let y = 0; y < h; y += 1) {
        const rowOff = y * w * 4;
        for (let x = 0; x < w; x += 1) {
            const idx = rowOff + x * 4;
            const dR = Math.abs(dataA[idx] - dataB[idx]);
            const dG = Math.abs(dataA[idx + 1] - dataB[idx + 1]);
            const dB = Math.abs(dataA[idx + 2] - dataB[idx + 2]);
            const dA = Math.abs(dataA[idx + 3] - dataB[idx + 3]);
            const m = Math.max(dR, dG, dB, dA);
            if (m > 2) {
                diffPixels += 1;
                if (m > maxChannelDelta) maxChannelDelta = m;
                if (x < minX) minX = x;
                if (y < minY) minY = y;
                if (x > maxX) maxX = x;
                if (y > maxY) maxY = y;

                // Verify whether the differing pixel falls within the reference 3x3 edge-AA
                // color envelope (compensating for Skia CPU clip-rect stroke AA micro-shifts).
                let minR = 255, maxR = 0;
                let minG = 255, maxG = 0;
                let minB = 255, maxB = 0;
                let minA = 255, maxA = 0;
                for (let dy = -1; dy <= 1; dy += 1) {
                    const ny = Math.max(0, Math.min(h - 1, y + dy));
                    const nRow = ny * w * 4;
                    for (let dx = -1; dx <= 1; dx += 1) {
                        const nx = Math.max(0, Math.min(w - 1, x + dx));
                        const nIdx = nRow + nx * 4;
                        const r = dataB[nIdx];
                        const g = dataB[nIdx + 1];
                        const b = dataB[nIdx + 2];
                        const a = dataB[nIdx + 3];
                        if (r < minR) minR = r;
                        if (r > maxR) maxR = r;
                        if (g < minG) minG = g;
                        if (g > maxG) maxG = g;
                        if (b < minB) minB = b;
                        if (b > maxB) maxB = b;
                        if (a < minA) minA = a;
                        if (a > maxA) maxA = a;
                    }
                }
                const inEdgeEnvelope =
                    dataA[idx] >= minR - 8 && dataA[idx] <= maxR + 8 &&
                    dataA[idx + 1] >= minG - 8 && dataA[idx + 1] <= maxG + 8 &&
                    dataA[idx + 2] >= minB - 8 && dataA[idx + 2] <= maxB + 8 &&
                    dataA[idx + 3] >= minA - 8 && dataA[idx + 3] <= maxA + 8;
                if (!inEdgeEnvelope) {
                    nonEdgeDiffPixels += 1;
                    if (m > nonEdgeMaxDelta) nonEdgeMaxDelta = m;
                }
            }
        }
    }
    return {
        diffPixels,
        nonEdgeDiffPixels,
        maxChannelDelta,
        nonEdgeMaxDelta,
        totalPixels: w * h,
        bbox: diffPixels > 0 ? { minX, minY, maxX, maxY } : null,
    };
}

function makeDiffPngDataUrl(imgA, imgB) {
    const c = document.createElement('canvas');
    c.width = imgA.width;
    c.height = imgA.height;
    const ctx = c.getContext('2d');
    const out = ctx.createImageData(imgA.width, imgA.height);
    for (let i = 0; i < imgA.data.length; i += 4) {
        const d = Math.max(
            Math.abs(imgA.data[i] - imgB.data[i]),
            Math.abs(imgA.data[i + 1] - imgB.data[i + 1]),
            Math.abs(imgA.data[i + 2] - imgB.data[i + 2]),
            Math.abs(imgA.data[i + 3] - imgB.data[i + 3]),
        );
        if (d > 2) {
            out.data[i] = 255;
            out.data[i + 1] = 40;
            out.data[i + 2] = 40;
            out.data[i + 3] = 255;
        } else {
            out.data[i] = Math.round(imgB.data[i] * 0.25);
            out.data[i + 1] = Math.round(imgB.data[i + 1] * 0.25);
            out.data[i + 2] = Math.round(imgB.data[i + 2] * 0.25);
            out.data[i + 3] = 255;
        }
    }
    ctx.putImageData(out, 0, 0);
    return c.toDataURL('image/png');
}

function samplePixel(imgData, cssX, cssY, dpr) {
    const px = Math.max(0, Math.min(imgData.width - 1, Math.round(cssX * dpr)));
    const py = Math.max(0, Math.min(imgData.height - 1, Math.round(cssY * dpr)));
    const idx = (py * imgData.width + px) * 4;
    return {
        px,
        py,
        r: imgData.data[idx],
        g: imgData.data[idx + 1],
        b: imgData.data[idx + 2],
        a: imgData.data[idx + 3],
    };
}

function samplePatchMaxRgb(imgData, cssX, cssY, dpr, radiusPx = 1) {
    const cx = Math.round(cssX * dpr);
    const cy = Math.round(cssY * dpr);
    let best = samplePixel(imgData, cssX, cssY, dpr);
    let bestSum = best.r + best.g + best.b;
    for (let dy = -radiusPx; dy <= radiusPx; dy += 1) {
        for (let dx = -radiusPx; dx <= radiusPx; dx += 1) {
            const x = Math.max(0, Math.min(imgData.width - 1, cx + dx));
            const y = Math.max(0, Math.min(imgData.height - 1, cy + dy));
            const idx = (y * imgData.width + x) * 4;
            const s = imgData.data[idx] + imgData.data[idx + 1] + imgData.data[idx + 2];
            if (s > bestSum) {
                bestSum = s;
                best = {
                    px: x,
                    py: y,
                    r: imgData.data[idx],
                    g: imgData.data[idx + 1],
                    b: imgData.data[idx + 2],
                    a: imgData.data[idx + 3],
                };
            }
        }
    }
    return best;
}

window.__runPlaytests = async (wantScreenshots) => {
    const starterResp = await fetch('/assets/tables/classic_starter.json');
    if (!starterResp.ok) {
        throw new Error('Failed to fetch classic_starter.json: ' + starterResp.status);
    }
    starterJson = await starterResp.text();
    starterTable = JSON.parse(starterJson);

    const screenshots = {};
    window.__lastScreenshots = screenshots;

    // =========================================================================
    // Suite 1: Real WASM Gameplay & Bot Soak Playtest
    // =========================================================================
    const suite1 = { launchResults: [], botScore: 0, botMaxBallZ: 0, botPhaseCount: 0 };
    const rt = await createPinballRuntime({ wasmModuleUrl: '/build/wasm/pck_wasm.js' });
    try {
        const loadRes = rt.loadTableJson(starterJson);
        if (!loadRes.ok) {
            throw new Error('WASM loadTableJson failed: ' + loadRes.error);
        }

        // Plunger launch sweep
        for (const pull of [0.5, 0.8, 1.0]) {
            rt.resetGame();
            rt.startGame();
            const startY = rt.getRenderSnapshot().balls[0].position.y;
            rt.setInput({ plungerPull: pull });
            for (let i = 0; i < 6; i += 1) rt.step(1 / 60);
            rt.setInput({ plungerPull: pull, plungerReleased: true });
            rt.step(1 / 60);
            rt.setInput({});

            let exitedLane = false;
            let minX = Infinity;
            let minY = Infinity;
            for (let i = 0; i < 180; i += 1) {
                rt.step(1 / 60);
                rt.drainAudioCues();
                const snap = rt.getRenderSnapshot();
                validateSnapshotNumbers(snap, \`sweep(\${pull})#\${i}\`);
                if (snap.balls.length > 0) {
                    const b = snap.balls[0];
                    if (b.position.x < -2 || b.position.x > 402 || b.position.y < -2 || b.position.y > 820) {
                        throw new Error(\`Ball out of bounds at pull=\${pull} step=\${i}: (\${b.position.x}, \${b.position.y})\`);
                    }
                    if (b.position.z < 0 || b.position.z > 120) {
                        throw new Error(\`Ball Z out of bounds at pull=\${pull} step=\${i}: z=\${b.position.z}\`);
                    }
                    if (b.position.x < 350) exitedLane = true;
                    if (b.position.x < minX) minX = b.position.x;
                    if (b.position.y < minY) minY = b.position.y;
                }
            }
            if (minY > startY - 120) {
                throw new Error(\`Plunger pull=\${pull} barely moved upward (startY=\${startY}, minY=\${minY})\`);
            }
            if (pull >= 0.75 && !exitedLane) {
                throw new Error(\`Plunger pull=\${pull} never exited shooter lane (minX=\${minX})\`);
            }
            suite1.launchResults.push({ pull, minX: Math.round(minX * 10) / 10, minY: Math.round(minY) });
        }

        // Reactive bot soak (900 frames = 15s, varying plunge power so balls enter top lanes/bumpers & flippers)
        rt.resetGame();
        rt.startGame();
        let prevBallPos = null;
        let stuckCount = 0;
        let maxStuck = 0;
        let launchCount = 0;
        const phasesSeen = new Set();

        for (let frame = 0; frame < 900; frame += 1) {
            const snapBefore = rt.getRenderSnapshot();
            phasesSeen.add(snapBefore.hud.phase);
            const input = {};

            if (snapBefore.hud.phase === 'GameOver') {
                rt.startGame();
            } else if (snapBefore.hud.phase === 'ReadyToLaunch') {
                const mod = frame % 12;
                const pullPower = [0.72, 0.69, 0.71, 0.85][launchCount % 4];
                if (mod < 8) {
                    input.plungerPull = pullPower;
                } else if (mod === 8) {
                    input.plungerPull = pullPower;
                    input.plungerReleased = true;
                    launchCount += 1;
                }
            } else if (snapBefore.hud.phase === 'BallInPlay') {
                let leftTrigger = false;
                let rightTrigger = false;
                for (const b of snapBefore.balls) {
                    if (b.position.x >= 95 && b.position.x <= 190 && b.position.y >= 655 && b.position.y <= 735) {
                        leftTrigger = true;
                    }
                    if (b.position.x >= 170 && b.position.x <= 265 && b.position.y >= 655 && b.position.y <= 735) {
                        rightTrigger = true;
                    }
                }
                const pulseOn = (frame % 16) < 11;
                input.leftFlipperHeld = leftTrigger && pulseOn;
                input.rightFlipperHeld = rightTrigger && pulseOn;
            }

            rt.setInput(input);
            rt.step(1 / 60);
            rt.drainAudioCues();
            const snap = rt.getRenderSnapshot();
            validateSnapshotNumbers(snap, \`bot#\${frame}\`);
            phasesSeen.add(snap.hud.phase);

            if (snap.hud.score > suite1.botScore) suite1.botScore = snap.hud.score;
            for (const b of snap.balls) {
                if (b.position.x < -2 || b.position.x > 402 || b.position.y < -2 || b.position.y > 820) {
                    throw new Error(\`Bot ball out of bounds frame=\${frame}: (\${b.position.x}, \${b.position.y})\`);
                }
                if (b.position.z < 0 || b.position.z > 120) {
                    throw new Error(\`Bot ball Z out of bounds frame=\${frame}: z=\${b.position.z}\`);
                }
                if (b.position.z > suite1.botMaxBallZ) suite1.botMaxBallZ = b.position.z;
            }

            if (snap.hud.phase === 'BallInPlay' && snap.balls.length === 1 && !input.leftFlipperHeld && !input.rightFlipperHeld) {
                const p = snap.balls[0].position;
                if (prevBallPos && Math.hypot(p.x - prevBallPos.x, p.y - prevBallPos.y) < 0.05) {
                    stuckCount += 1;
                    if (stuckCount > maxStuck) maxStuck = stuckCount;
                } else {
                    stuckCount = 0;
                }
                prevBallPos = { x: p.x, y: p.y };
            } else {
                stuckCount = 0;
                prevBallPos = null;
            }
        }

        if (maxStuck > 180) {
            throw new Error(\`Bot ball froze for \${maxStuck} consecutive ticks while BallInPlay\`);
        }
        if (suite1.botScore <= 0) {
            throw new Error(\`Expected bot soak to score points, got \${suite1.botScore}\`);
        }
        if (!phasesSeen.has('ReadyToLaunch') || !phasesSeen.has('BallInPlay')) {
            throw new Error(\`Missing expected phases during bot soak: \${[...phasesSeen].join(',')}\`);
        }
        suite1.botPhaseCount = phasesSeen.size;
        suite1.maxStuck = maxStuck;
    } finally {
        rt.destroy();
    }

    // =========================================================================
    // Suite 2: Pixel-Exact Dirty-Rect vs Full-Redraw Differential Test
    // =========================================================================
    const frames = makeScriptedFrames();
    const captureSet = new Set(['inlane_slope', 'inlane_to_paddle', 'on_paddle', 'raised_paddle', 'skyway_ramp']);
    const captured25dFrames = {};

    const runDifferential = (mode, width, height) => {
        const canvasDirty = makeCanvas(width, height);
        const canvasRef = makeCanvas(width, height);
        const ctxDirty = canvasDirty.getContext('2d', { willReadFrequently: true });
        const ctxRef = canvasRef.getContext('2d', { willReadFrequently: true });

        const dirtyRenderer = mode === '25d' ? createPinballRenderer25D(canvasDirty) : createPinballRenderer(canvasDirty);
        const refRenderer = mode === '25d' ? createPinballRenderer25D(canvasRef) : createPinballRenderer(canvasRef);

        dirtyRenderer.setTable(starterTable);
        refRenderer.setTable(starterTable);
        if (mode === '25d') {
            dirtyRenderer.setCameraMode('cabinet');
            refRenderer.setCameraMode('cabinet');
        }

        const frameResults = [];
        try {
            for (let idx = 0; idx < frames.length; idx += 1) {
                const f = frames[idx];
                dirtyRenderer.render(f.snap, f.dt);
                refRenderer.staticDirty = true;
                refRenderer.render(f.snap, f.dt);

                if (f.expectSkip) {
                    const st = dirtyRenderer.getRenderStats();
                    if (st.skippedFrames < 1) {
                        throw new Error(\`[\${mode}] Expected frame '\${f.name}' to skip, stats=\${JSON.stringify(st)}\`);
                    }
                }

                const imgDirty = ctxDirty.getImageData(0, 0, canvasDirty.width, canvasDirty.height);
                const imgRef = ctxRef.getImageData(0, 0, canvasRef.width, canvasRef.height);
                const cmp = compareImageData(imgDirty, imgRef);
                const requireZeroDiff = f.name === 'inlane_entry' || f.name === 'identical_skip' || f.name === 'tilt_start' || f.name === 'tilt_shake_end';
                const maxAllowedEdgeRatio = 0.001;
                const failedStrict = requireZeroDiff && cmp.diffPixels > 0;
                const failedPartial = cmp.nonEdgeDiffPixels > 0 || cmp.diffPixels / cmp.totalPixels > maxAllowedEdgeRatio;
                if (failedStrict || failedPartial) {
                    if (wantScreenshots) {
                        screenshots[\`\${mode}_\${f.name}_diff\`] = makeDiffPngDataUrl(imgDirty, imgRef);
                    }
                    throw new Error(
                        \`[\${mode}] Pixel diff on frame '\${f.name}': diffPixels=\${cmp.diffPixels}, nonEdgeDiffPixels=\${cmp.nonEdgeDiffPixels}, maxChannelDelta=\${cmp.maxChannelDelta}, bbox=\${JSON.stringify(cmp.bbox)}\`,
                    );
                }
                frameResults.push({ name: f.name, diffPixels: cmp.diffPixels, nonEdgeDiffPixels: cmp.nonEdgeDiffPixels });

                if (mode === '25d' && captureSet.has(f.name)) {
                    captured25dFrames[f.name] = {
                        imgData: imgDirty,
                        dpr: dirtyRenderer.dpr,
                        cssW: dirtyRenderer.cssWidth,
                        cssH: dirtyRenderer.cssHeight,
                        pose: dirtyRenderer.getCameraPose(),
                    };
                    if (wantScreenshots) {
                        screenshots[\`\${f.name}_25d\`] = canvasDirty.toDataURL('image/png');
                    }
                }
                if (mode === '25d' && f.name === 'plunger_pull') {
                    captured25dFrames.plunger_pull = {
                        imgData: imgDirty,
                        dpr: dirtyRenderer.dpr,
                        cssW: dirtyRenderer.cssWidth,
                        cssH: dirtyRenderer.cssHeight,
                        pose: dirtyRenderer.getCameraPose(),
                    };
                }
                if (wantScreenshots && idx === 0) {
                    screenshots[mode === '25d' ? 'full_25d_cabinet' : 'full_2d_flat'] = canvasDirty.toDataURL('image/png');
                }
            }

            const stats = dirtyRenderer.getRenderStats();
            if (stats.partialRedraws < 6) {
                throw new Error(\`[\${mode}] Expected >= 6 partialRedraws, got \${stats.partialRedraws}\`);
            }
            if (stats.staticBakes !== 1) {
                throw new Error(\`[\${mode}] Expected staticBakes === 1, got \${stats.staticBakes}\`);
            }
            const maxEdgeDiffPixels = frameResults.reduce((acc, row) => Math.max(acc, row.diffPixels), 0);
            return { stats, frameCount: frameResults.length, maxEdgeDiffPixels };
        } finally {
            dirtyRenderer.destroy();
            refRenderer.destroy();
            canvasDirty.remove();
            canvasRef.remove();
        }
    };

    const diff25d = runDifferential('25d', 600, 900);
    const diff2d = runDifferential('2d', 500, 900);

    // =========================================================================
    // Suite 3: Pixel-Level 2.5D Occlusion & Cabinet Integrity Assertions
    // =========================================================================
    const suite3 = {};
    {
        const onPaddle = captured25dFrames.on_paddle;
        const camOn = buildPinballCameraMatrices(onPaddle.pose, onPaddle.cssW, onPaddle.cssH);
        const fLeft = starterTable.flippers[0];
        const fAngleRest = fLeft.restAngleRad;
        const ptOn = {
            x: fLeft.pivot.x + Math.cos(fAngleRest) * 27,
            y: fLeft.pivot.y + Math.sin(fAngleRest) * 27,
            z: (fLeft.z ?? 0) + (fLeft.height ?? 22),
        };
        const scrOn = projectPointToScreen(vec3(ptOn.x, ptOn.y, ptOn.z), camOn.viewProj, onPaddle.cssW, onPaddle.cssH);
        const pxOn = samplePixel(onPaddle.imgData, scrOn.x, scrOn.y, onPaddle.dpr);
        if (!(pxOn.r > 215 && pxOn.g > 215 && pxOn.b > 215)) {
            throw new Error(
                \`on_paddle top face clobbered at (\${scrOn.x.toFixed(1)}, \${scrOn.y.toFixed(1)}): rgba=(\${pxOn.r},\${pxOn.g},\${pxOn.b},\${pxOn.a})\`,
            );
        }
        suite3.onPaddlePixel = pxOn;

        const raisedPaddle = captured25dFrames.raised_paddle;
        const camRaised = buildPinballCameraMatrices(raisedPaddle.pose, raisedPaddle.cssW, raisedPaddle.cssH);
        const fAngleActive = fLeft.activeAngleRad;
        const ptRaised = {
            x: fLeft.pivot.x + Math.cos(fAngleActive) * 14,
            y: fLeft.pivot.y + Math.sin(fAngleActive) * 14,
            z: (fLeft.z ?? 0) + (fLeft.height ?? 22),
        };
        const scrRaised = projectPointToScreen(
            vec3(ptRaised.x, ptRaised.y, ptRaised.z),
            camRaised.viewProj,
            raisedPaddle.cssW,
            raisedPaddle.cssH,
        );
        const pxRaised = samplePixel(raisedPaddle.imgData, scrRaised.x, scrRaised.y, raisedPaddle.dpr);
        if (!(pxRaised.r > 215 && pxRaised.g > 215 && pxRaised.b > 215)) {
            throw new Error(
                \`raised_paddle top face clobbered at (\${scrRaised.x.toFixed(1)}, \${scrRaised.y.toFixed(1)}): rgba=(\${pxRaised.r},\${pxRaised.g},\${pxRaised.b},\${pxRaised.a})\`,
            );
        }
        suite3.raisedPaddlePixel = pxRaised;

        // Inlane wall un-clobbered check: compare left_inlane_guide pixels with ball vs ball-free reference.
        const inlaneFrame = captured25dFrames.inlane_slope;
        const inlaneWall = starterTable.walls.find((w) => w.id === 'left_inlane_guide');
        if (!inlaneWall || inlaneWall.polyline.length < 3) {
            throw new Error('left_inlane_guide missing from classic_starter.json');
        }
        const pA = inlaneWall.polyline[1];
        const pB = inlaneWall.polyline[2];
        const tSeg = (84 - pA.x) / (pB.x - pA.x);
        const wallY = pA.y + tSeg * (pB.y - pA.y);
        const wallZ = (inlaneWall.z ?? 0) + (inlaneWall.height ?? 22);

        const canvasNoBall = makeCanvas(inlaneFrame.cssW, inlaneFrame.cssH);
        const ctxNoBall = canvasNoBall.getContext('2d', { willReadFrequently: true });
        const refNoBall = createPinballRenderer25D(canvasNoBall);
        let imgNoBall = null;
        try {
            refNoBall.setTable(starterTable);
            refNoBall.setCameraMode('cabinet');
            const ballFreeSnap = structuredClone(frames[0].snap);
            ballFreeSnap.balls = [];
            refNoBall.render(ballFreeSnap, 1 / 60);
            imgNoBall = ctxNoBall.getImageData(0, 0, canvasNoBall.width, canvasNoBall.height);
        } finally {
            refNoBall.destroy();
            canvasNoBall.remove();
        }

        const camInlane = buildPinballCameraMatrices(inlaneFrame.pose, inlaneFrame.cssW, inlaneFrame.cssH);
        // Sample along the wall's extruded front face & top rim at x = 84 directly in front of ball (84, 659).
        const wallSamples = [0.55, 0.75, 0.98];
        const inlaneDeltas = [];
        for (const zFrac of wallSamples) {
            const scrW = projectPointToScreen(
                vec3(84, wallY, wallZ * zFrac),
                camInlane.viewProj,
                inlaneFrame.cssW,
                inlaneFrame.cssH,
            );
            const pxWithBall = samplePixel(inlaneFrame.imgData, scrW.x, scrW.y, inlaneFrame.dpr);
            const pxFree = samplePixel(imgNoBall, scrW.x, scrW.y, inlaneFrame.dpr);
            const maxD = Math.max(
                Math.abs(pxWithBall.r - pxFree.r),
                Math.abs(pxWithBall.g - pxFree.g),
                Math.abs(pxWithBall.b - pxFree.b),
            );
            inlaneDeltas.push({ zFrac, maxD, pxWithBall, pxFree });
            const maxAllowedDelta = zFrac >= 0.95 ? 12 : 24;
            if (maxD > maxAllowedDelta || Math.max(pxWithBall.r, pxWithBall.g, pxWithBall.b) <= 70) {
                throw new Error(
                    \`Inlane wall occluded/clobbered at zFrac=\${zFrac} (\${scrW.x.toFixed(1)}, \${scrW.y.toFixed(1)}): delta=\${maxD}, withBall=\${JSON.stringify(pxWithBall)}, ballFree=\${JSON.stringify(pxFree)}\`,
                );
            }
        }
        suite3.inlaneMaxDelta = Math.max(...inlaneDeltas.map((d) => d.maxD));

        // Plunger containment check: sample below cabinet bottom edge under shooter lane (x = 380).
        const plungerFrame = captured25dFrames.plunger_pull;
        const pfH = starterTable.playfield.height;
        const camPlunger = buildPinballCameraMatrices(plungerFrame.pose, plungerFrame.cssW, plungerFrame.cssH);
        const scrBelow = projectPointToScreen(
            vec3(380, pfH + 22, -(starterTable.playfield.playfieldDepth || 32)),
            camPlunger.viewProj,
            plungerFrame.cssW,
            plungerFrame.cssH,
        );
        const pxBelow = samplePatchMaxRgb(plungerFrame.imgData, scrBelow.x, scrBelow.y, plungerFrame.dpr, 2);
        if (!(pxBelow.r < 30 && pxBelow.g < 35 && pxBelow.b < 50)) {
            throw new Error(
                \`Plunger/element leaked below front cabinet edge at (\${scrBelow.x.toFixed(1)}, \${scrBelow.y.toFixed(1)}): rgba=(\${pxBelow.r},\${pxBelow.g},\${pxBelow.b},\${pxBelow.a})\`,
            );
        }
        suite3.plungerBelowCabinet = pxBelow;

        // Backbox / head visibility check: backglass center (y = -18, z = 150) is bright non-background.
        const scrHead = projectPointToScreen(
            vec3(starterTable.playfield.width * 0.5, -18, 150),
            camInlane.viewProj,
            inlaneFrame.cssW,
            inlaneFrame.cssH,
        );
        const pxHead = samplePatchMaxRgb(inlaneFrame.imgData, scrHead.x, scrHead.y, inlaneFrame.dpr, 4);
        if (Math.max(pxHead.r, pxHead.g, pxHead.b) <= 70) {
            throw new Error(
                \`Backbox backglass missing or too dark at (\${scrHead.x.toFixed(1)}, \${scrHead.y.toFixed(1)}): rgba=(\${pxHead.r},\${pxHead.g},\${pxHead.b},\${pxHead.a})\`,
            );
        }
        suite3.backboxPixel = pxHead;
    }

    return {
        suite1,
        suite2: { diff25d, diff2d },
        suite3,
        screenshots,
    };
};
</script>
</body>
</html>`;
}

function startHttpServer() {
    const server = http.createServer(async (req, res) => {
        try {
            const urlPath = (req.url || '/').split('?')[0];
            if (urlPath === '/__playtest_harness.html') {
                res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' });
                res.end(buildHarnessHtml());
                return;
            }
            const safeRel = path.normalize(decodeURIComponent(urlPath)).replace(/^(\.\.(\/|\\|$))+/, '');
            const filePath = path.join(REPO_ROOT, safeRel);
            if (!filePath.startsWith(REPO_ROOT)) {
                res.writeHead(403);
                res.end('Forbidden');
                return;
            }
            const data = await fs.readFile(filePath);
            const ext = path.extname(filePath).toLowerCase();
            res.writeHead(200, { 'Content-Type': MIME_TYPES[ext] || 'application/octet-stream' });
            res.end(data);
        } catch (_err) {
            res.writeHead(404);
            res.end('Not found');
        }
    });

    return new Promise((resolve, reject) => {
        server.once('error', reject);
        server.listen(0, '127.0.0.1', () => {
            const addr = server.address();
            resolve({ server, port: addr.port });
        });
    });
}

class CdpClient {
    constructor(wsUrl) {
        this.ws = new WebSocket(wsUrl);
        this.nextId = 1;
        this.pending = new Map();
        this.events = [];
        this.waiters = [];

        this.ws.addEventListener('message', (event) => {
            const msg = JSON.parse(String(event.data));
            if (msg.id) {
                const entry = this.pending.get(msg.id);
                if (entry) {
                    this.pending.delete(msg.id);
                    if (msg.error) {
                        entry.reject(new Error(`CDP error (${msg.error.code}): ${msg.error.message}`));
                    } else {
                        entry.resolve(msg.result);
                    }
                }
            } else if (msg.method) {
                this.events.push(msg);
                for (let i = this.waiters.length - 1; i >= 0; i -= 1) {
                    const w = this.waiters[i];
                    if (w.predicate(msg)) {
                        this.waiters.splice(i, 1);
                        w.resolve(msg);
                    }
                }
            }
        });
    }

    async open() {
        await new Promise((resolve, reject) => {
            if (this.ws.readyState === WebSocket.OPEN) {
                resolve();
                return;
            }
            this.ws.addEventListener('open', () => resolve(), { once: true });
            this.ws.addEventListener('error', (e) => reject(new Error(`WebSocket error: ${e.message || 'failed'}`)), {
                once: true,
            });
        });
    }

    send(method, params = {}) {
        const id = this.nextId++;
        return new Promise((resolve, reject) => {
            const timer = setTimeout(() => {
                if (this.pending.has(id)) {
                    this.pending.delete(id);
                    reject(new Error(`CDP call timed out: ${method}`));
                }
            }, 30000);
            this.pending.set(id, {
                resolve: (res) => {
                    clearTimeout(timer);
                    resolve(res);
                },
                reject: (err) => {
                    clearTimeout(timer);
                    reject(err);
                },
            });
            this.ws.send(JSON.stringify({ id, method, params }));
        });
    }

    waitForEvent(method, timeoutMs = 15000) {
        const existing = this.events.find((e) => e.method === method);
        if (existing) {
            return Promise.resolve(existing);
        }
        return new Promise((resolve, reject) => {
            const timer = setTimeout(() => reject(new Error(`Timed out waiting for CDP event ${method}`)), timeoutMs);
            this.waiters.push({
                predicate: (m) => m.method === method,
                resolve: (m) => {
                    clearTimeout(timer);
                    resolve(m);
                },
            });
        });
    }

    close() {
        try {
            this.ws.close();
        } catch (_err) {
            // Ignore close errors.
        }
    }
}

async function waitForDevToolsWsUrl(userDataDir, proc) {
    const devToolsFile = path.join(userDataDir, 'DevToolsActivePort');
    const deadline = Date.now() + 15000;
    while (Date.now() < deadline) {
        if (proc.exitCode !== null) {
            throw new Error(`Headless browser exited prematurely with code ${proc.exitCode}`);
        }
        try {
            const raw = await fs.readFile(devToolsFile, 'utf8');
            const lines = raw.trim().split(/\r?\n/);
            const port = Number(lines[0]);
            if (port > 0) {
                const resp = await fetch(`http://127.0.0.1:${port}/json/list`);
                if (resp.ok) {
                    const targets = await resp.json();
                    const pageTarget = targets.find((t) => t.type === 'page' && t.webSocketDebuggerUrl);
                    if (pageTarget) {
                        return pageTarget.webSocketDebuggerUrl;
                    }
                }
            }
        } catch (_err) {
            // Poll briefly until DevToolsActivePort is ready.
        }
        await new Promise((r) => setTimeout(r, 80));
    }
    throw new Error('Timed out waiting for Chromium DevTools endpoint');
}

async function saveScreenshots(dir, screenshotsMap) {
    if (!dir || !screenshotsMap) {
        return;
    }
    await fs.mkdir(dir, { recursive: true });
    for (const [name, dataUrl] of Object.entries(screenshotsMap)) {
        if (typeof dataUrl !== 'string' || !dataUrl.startsWith('data:image/png;base64,')) {
            continue;
        }
        const b64 = dataUrl.slice('data:image/png;base64,'.length);
        const outPath = path.join(dir, `${name}.png`);
        await fs.writeFile(outPath, Buffer.from(b64, 'base64'));
    }
}

const { screenshotsDir } = parseCliArgs(process.argv.slice(2));
const browser = detectBrowserBinary();
const profileDir = `/tmp/pck_playtest_profile_${process.pid}`;
let server = null;
let browserProc = null;
let cdp = null;
let exitCode = 1;

try {
    await fs.rm(profileDir, { recursive: true, force: true });
    await fs.mkdir(profileDir, { recursive: true });

    const started = await startHttpServer();
    server = started.server;
    const harnessUrl = `http://127.0.0.1:${started.port}/__playtest_harness.html`;

    browserProc = spawn(
        browser.bin,
        [
            '--headless=new',
            '--disable-gpu',
            '--no-sandbox',
            '--disable-dev-shm-usage',
            '--remote-debugging-port=0',
            `--user-data-dir=${profileDir}`,
            'about:blank',
        ],
        { stdio: 'ignore' },
    );

    const wsUrl = await waitForDevToolsWsUrl(profileDir, browserProc);
    cdp = new CdpClient(wsUrl);
    await cdp.open();
    await cdp.send('Page.enable');
    await cdp.send('Runtime.enable');

    const loadEvent = cdp.waitForEvent('Page.loadEventFired');
    await cdp.send('Page.navigate', { url: harnessUrl });
    await loadEvent;

    const readyCheck = await cdp.send('Runtime.evaluate', {
        expression: `new Promise((resolve, reject) => {
            const deadline = Date.now() + 10000;
            const check = () => {
                if (typeof window.__runPlaytests === 'function') { resolve(true); return; }
                if (Date.now() > deadline) { reject(new Error('Module did not register __runPlaytests in time')); return; }
                setTimeout(check, 20);
            };
            check();
        })`,
        awaitPromise: true,
        returnByValue: true,
    });
    if (readyCheck.exceptionDetails) {
        throw new Error(readyCheck.exceptionDetails.exception?.description || readyCheck.exceptionDetails.text);
    }

    const evalRes = await cdp.send('Runtime.evaluate', {
        expression: `window.__runPlaytests(${Boolean(screenshotsDir)})`,
        awaitPromise: true,
        returnByValue: true,
    });

    if (evalRes.exceptionDetails) {
        if (screenshotsDir) {
            const shotRes = await cdp.send('Runtime.evaluate', {
                expression: 'window.__lastScreenshots || {}',
                returnByValue: true,
            }).catch(() => null);
            if (shotRes?.result?.value) {
                await saveScreenshots(screenshotsDir, shotRes.result.value);
            }
        }
        const desc = evalRes.exceptionDetails.exception?.description || evalRes.exceptionDetails.text;
        throw new Error(`Browser playtest failed:\n${desc}`);
    }

    const result = evalRes.result.value;
    if (screenshotsDir) {
        await saveScreenshots(screenshotsDir, result.screenshots);
    }

    assert.ok(result.suite1.botScore > 0);
    assert.equal(result.suite2.diff25d.stats.staticBakes, 1);
    assert.equal(result.suite2.diff2d.stats.staticBakes, 1);

    console.log(
        `Browser playtest passed (${browser.version}): ` +
            `Suite1 launches=${JSON.stringify(result.suite1.launchResults)} botScore=${result.suite1.botScore} maxZ=${result.suite1.botMaxBallZ.toFixed(1)} | ` +
            `Suite2 2.5D(partial=${result.suite2.diff25d.stats.partialRedraws}, bakes=${result.suite2.diff25d.stats.staticBakes}, nonEdgeDiff=0, maxClipAA=${result.suite2.diff25d.maxEdgeDiffPixels}px) ` +
            `2D(partial=${result.suite2.diff2d.stats.partialRedraws}, bakes=${result.suite2.diff2d.stats.staticBakes}, nonEdgeDiff=0, maxClipAA=${result.suite2.diff2d.maxEdgeDiffPixels}px) | ` +
            `Suite3 paddle=ok inlaneDelta=${result.suite3.inlaneMaxDelta} plungerCabinet=ok`,
    );
    exitCode = 0;
} catch (err) {
    console.error(err?.stack || String(err));
    exitCode = 1;
} finally {
    if (cdp) {
        cdp.close();
    }
    if (browserProc && browserProc.exitCode === null) {
        try {
            browserProc.kill('SIGKILL');
        } catch (_err) {
            // Ignore kill errors.
        }
    }
    if (server) {
        await new Promise((resolve) => server.close(() => resolve()));
    }
    await fs.rm(profileDir, { recursive: true, force: true }).catch(() => {});
    process.exit(exitCode);
}
