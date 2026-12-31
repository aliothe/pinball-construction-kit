import assert from 'node:assert/strict';
import fs from 'node:fs';
import {
    alignRectToDevicePixels,
    clampRect,
    expandRect,
    mergeDirtyRects,
    rectArea,
    rectFromPoints,
    rectUnion,
    rectsIntersect,
} from '../web/player/dirty-rects.js';
import { createPinballRenderer } from '../web/player/pinball-renderer.js';
import { createPinballRenderer25D } from '../web/player/pinball-renderer-25d.js';
import { buildPinballCameraMatrices, projectPointToScreen, vec3 } from '../web/player/math3d.js';

// 1. Pure dirty-rects.js unit tests
{
    assert.equal(rectFromPoints([]), null);
    assert.equal(rectFromPoints([{ x: 10, y: 20, visible: false }]), null);

    const r = rectFromPoints(
        [
            { x: 10, y: 20, visible: true },
            { x: 30, y: 50, visible: true },
            { x: 999, y: 999, visible: false },
        ],
        4,
    );
    assert.deepEqual(r, { x: 6, y: 16, w: 28, h: 38 });
    assert.deepEqual(expandRect(r, 2), { x: 4, y: 14, w: 32, h: 42 });
    assert.deepEqual(clampRect({ x: -5, y: 10, w: 30, h: 50 }, 20, 40), { x: 0, y: 10, w: 20, h: 30 });
    assert.equal(clampRect({ x: 30, y: 10, w: 10, h: 10 }, 20, 40), null);

    // Outward device-pixel alignment at dpr = 2
    const aligned = alignRectToDevicePixels({ x: 10.1, y: 20.6, w: 5.1, h: 5.1 }, 2, 100, 100);
    assert.deepEqual(aligned, { x: 10, y: 20.5, w: 5.5, h: 5.5 });
    assert.equal(Number.isInteger(Math.round(aligned.x * 2)), true);
    assert.equal((aligned.x * 2) % 1, 0);
    assert.equal((aligned.y * 2) % 1, 0);
    assert.equal((aligned.w * 2) % 1, 0);
    assert.equal((aligned.h * 2) % 1, 0);

    // Overlap and mergeGap merging
    const mergedOverlap = mergeDirtyRects(
        [
            { x: 10, y: 10, w: 20, h: 20 },
            { x: 34, y: 12, w: 15, h: 15 }, // gap is 4 <= mergeGap(8)
            { x: 200, y: 200, w: 20, h: 20 },
        ],
        { maxRects: 12, mergeGap: 8, viewportWidth: 400, viewportHeight: 800, dpr: 2, fullRedrawThreshold: 0.65 },
    );
    assert.equal(mergedOverlap.fullRedraw, false);
    assert.equal(mergedOverlap.rects.length, 2);
    assert.ok(rectsIntersect(mergedOverlap.rects[0], { x: 10, y: 10, w: 39, h: 20 }));

    // maxRects cap test
    const many = [];
    for (let i = 0; i < 20; i += 1) {
        many.push({ x: (i % 4) * 50, y: Math.floor(i / 4) * 50, w: 10, h: 10 });
    }
    const capped = mergeDirtyRects(many, {
        maxRects: 6,
        mergeGap: 2,
        viewportWidth: 400,
        viewportHeight: 800,
        dpr: 1,
        fullRedrawThreshold: 0.65,
    });
    assert.equal(capped.fullRedraw, false);
    assert.ok(capped.rects.length <= 6);

    // 65% threshold fallback
    const huge = mergeDirtyRects(
        [{ x: 0, y: 0, w: 350, h: 650 }],
        { maxRects: 12, mergeGap: 8, viewportWidth: 400, viewportHeight: 800, dpr: 1, fullRedrawThreshold: 0.65 },
    );
    assert.equal(huge.fullRedraw, true);
    assert.ok(huge.areaRatio > 0.65);
    assert.deepEqual(huge.rects, [{ x: 0, y: 0, w: 400, h: 800 }]);
    assert.equal(rectArea(rectUnion({ x: 0, y: 0, w: 10, h: 10 }, { x: 5, y: 5, w: 10, h: 10 })), 225);
}

// Helper: instrumented mock Canvas 2D with draw-call counter
function createTrackedCanvas(width, height) {
    let drawCalls = 0;
    let clipCalls = 0;
    let drawImageCalls = 0;
    let fillRectColors = [];
    let drawEvents = [];
    let lastMoveX = 0;
    let lastMoveY = 0;
    let lastLineX = 0;
    let lastLineY = 0;
    let currentPathPts = [];
    let lastPathKind = null;
    const countDraw = () => {
        drawCalls += 1;
    };
    const noop = () => {};
    const state = {};
    const ctx = new Proxy(
        {
            save: noop,
            restore: noop,
            beginPath: () => {
                lastPathKind = null;
                currentPathPts = [];
            },
            moveTo: (x, y) => {
                lastMoveX = x;
                lastMoveY = y;
                currentPathPts.push({ x, y });
            },
            lineTo: (x, y) => {
                lastLineX = x;
                lastLineY = y;
                currentPathPts.push({ x, y });
            },
            closePath: noop,
            arc: () => {
                lastPathKind = 'arc';
            },
            ellipse: () => {
                lastPathKind = 'ellipse';
            },
            rect: noop,
            quadraticCurveTo: noop,
            bezierCurveTo: noop,
            setTransform: noop,
            translate: noop,
            scale: noop,
            rotate: noop,
            setLineDash: noop,
            clip: () => {
                clipCalls += 1;
            },
            fill: () => {
                drawCalls += 1;
                if (lastPathKind === 'ellipse') {
                    drawEvents.push({ kind: 'groundShadow', x: lastMoveX });
                } else if (state.fillStyle && state.fillStyle.__isBallGrad) {
                    drawEvents.push({ kind: 'ball', x: state.fillStyle.cx, y: state.fillStyle.cy });
                } else if (state.fillStyle === '#f8fafc') {
                    drawEvents.push({ kind: 'flipper', x: lastMoveX });
                }
            },
            stroke: () => {
                drawCalls += 1;
                if (
                    state.lineWidth === 1.8 &&
                    state.fillStyle !== '#f8fafc' &&
                    state.fillStyle !== '#e2e8f0' &&
                    lastMoveX > 360 &&
                    lastMoveY > 450
                ) {
                    drawEvents.push({ kind: 'slingRight', x: lastMoveX, y: lastMoveY });
                }
                if (state.lineWidth === 1.8 && currentPathPts.length >= 4) {
                    drawEvents.push({
                        kind: 'polyRim',
                        x0: currentPathPts[0].x,
                        y0: currentPathPts[0].y,
                        x1: currentPathPts[1].x,
                        y1: currentPathPts[1].y,
                    });
                } else if (state.lineWidth === 2.4) {
                    drawEvents.push({ kind: 'wallRim', x0: lastMoveX, y0: lastMoveY, x1: lastLineX, y1: lastLineY });
                } else if (state.strokeStyle === '#94a3b8' || state.strokeStyle === '#94A3B8') {
                    drawEvents.push({ kind: 'plungerSpring', points: [...currentPathPts] });
                }
            },
            fillRect: () => {
                drawCalls += 1;
                fillRectColors.push(state.fillStyle);
            },
            strokeRect: countDraw,
            clearRect: countDraw,
            fillText: countDraw,
            drawImage: () => {
                drawCalls += 1;
                drawImageCalls += 1;
            },
            createLinearGradient: () => ({ addColorStop: noop }),
            createRadialGradient: (_x0, _y0, r0, x1, y1) => ({
                __isBallGrad: r0 > 0 && r0 < 10,
                cx: x1,
                cy: y1,
                addColorStop: noop,
            }),
            measureText: () => ({ width: 0 }),
        },
        {
            get: (t, p) => (p in t ? t[p] : p in state ? state[p] : noop),
            set: (t, p, v) => {
                state[p] = v;
                return true;
            },
        },
    );
    const canvas = {
        width,
        height,
        clientWidth: width,
        clientHeight: height,
        getContext: () => ctx,
        getBoundingClientRect: () => ({ left: 0, top: 0, width: canvas.clientWidth, height: canvas.clientHeight }),
    };
    return {
        canvas,
        resetCounters() {
            drawCalls = 0;
            clipCalls = 0;
            drawImageCalls = 0;
            fillRectColors = [];
            drawEvents = [];
        },
        getCounters() {
            return { drawCalls, clipCalls, drawImageCalls, fillRectColors, drawEvents };
        },
    };
}

const table = JSON.parse(fs.readFileSync('assets/tables/classic_starter.json', 'utf8'));

function makeSnapshot(tableDef, overrides = {}) {
    return {
        tickIndex: overrides.tickIndex ?? 1,
        elapsedSeconds: overrides.elapsedSeconds ?? 0.016,
        hud: { tiltWarnings: 0, tilted: false, ...(overrides.hud || {}) },
        balls: overrides.balls || [
            {
                id: 1,
                position: { x: 200, y: 400, z: 0 },
                radius: tableDef.playfield.ballRadius || 10,
                velocity: { x: 0, y: 0, vz: 0 },
            },
        ],
        flippers:
            overrides.flippers ||
            tableDef.flippers.map((f) => ({
                ...f,
                currentAngleRad: f.restAngleRad,
            })),
        plungers: tableDef.plunger ? [{ position: tableDef.plunger.position, pullRatio: 0 }] : [],
        bumpers: overrides.bumpers || tableDef.bumpers.map(() => ({ flashIntensity: 0 })),
        slingshots: tableDef.slingshots.map(() => ({ flashIntensity: 0 })),
        targets: tableDef.targets.map(() => ({ dropped: false, flashIntensity: 0 })),
        rollovers: tableDef.rollovers.map(() => ({ occupied: false, flashIntensity: 0 })),
        spinners: tableDef.spinners.map(() => ({ spinAngleRad: 0 })),
        saucers: tableDef.saucers.map(() => ({ hasBall: false, flashIntensity: 0 })),
        lamps: tableDef.lamps.map((l) => ({ ...l, intensity: 0 })),
    };
}

function runRendererSuite(name, createFn, triggerViewChange) {
    const tracked = createTrackedCanvas(720, 960);
    const renderer = createFn(tracked.canvas);
    renderer.setTable(table, {
        createCanvas: (w, h) => createTrackedCanvas(w, h).canvas,
    });

    const snap1 = makeSnapshot(table);

    // Frame 1: initial full redraw + static bake
    tracked.resetCounters();
    renderer.render(snap1, 1 / 60);
    let stats = renderer.getRenderStats();
    assert.equal(stats.fullRedraws, 1, `${name}: Frame 1 fullRedraws === 1`);
    assert.equal(stats.staticBakes, 1, `${name}: Frame 1 staticBakes === 1`);
    assert.ok(tracked.getCounters().drawCalls > 0, `${name}: Frame 1 drew to canvas`);

    // Frame 2: identical snapshot -> skipped frame with 0 canvas draw calls
    tracked.resetCounters();
    renderer.render(snap1, 1 / 60);
    stats = renderer.getRenderStats();
    assert.equal(stats.skippedFrames, 1, `${name}: Frame 2 skippedFrames === 1`);
    assert.equal(tracked.getCounters().drawCalls, 0, `${name}: Frame 2 zero draw calls`);
    assert.equal(stats.staticBakes, 1, `${name}: Frame 2 staticBakes still 1`);

    // Frame 3: move 1 ball by 6px -> partial redraw
    const snap3 = makeSnapshot(table, {
        tickIndex: 2,
        balls: [{ id: 1, position: { x: 206, y: 400, z: 0 }, radius: 10, velocity: { x: 50, y: 0, vz: 0 } }],
    });
    tracked.resetCounters();
    renderer.render(snap3, 1 / 60);
    stats = renderer.getRenderStats();
    assert.equal(stats.partialRedraws, 1, `${name}: Frame 3 partialRedraws === 1`);
    assert.ok(stats.lastDirtyRectCount >= 1, `${name}: Frame 3 dirty rect count >= 1`);
    assert.ok(
        stats.lastDirtyAreaRatio > 0 && stats.lastDirtyAreaRatio < 0.2,
        `${name}: Frame 3 dirty area ratio small (${stats.lastDirtyAreaRatio})`,
    );
    assert.equal(stats.staticBakes, 1, `${name}: Frame 3 staticBakes still 1`);
    assert.ok(tracked.getCounters().drawImageCalls >= 1, `${name}: Frame 3 blitted staticCanvas sub-rect`);

    // Frame 4: flip 1 flipper -> partial redraw
    const flipped = snap3.flippers.map((f, idx) =>
        idx === 0 ? { ...f, currentAngleRad: f.activeAngleRad } : f,
    );
    const snap4 = { ...snap3, tickIndex: 3, flippers: flipped };
    tracked.resetCounters();
    renderer.render(snap4, 1 / 60);
    stats = renderer.getRenderStats();
    assert.equal(stats.partialRedraws, 2, `${name}: Frame 4 partialRedraws === 2`);
    assert.ok(
        stats.lastDirtyAreaRatio > 0 && stats.lastDirtyAreaRatio < 0.25,
        `${name}: Frame 4 dirty area ratio small (${stats.lastDirtyAreaRatio})`,
    );
    assert.equal(stats.staticBakes, 1, `${name}: Frame 4 staticBakes still 1`);

    // Frame 5: view/camera change -> full redraw + static rebake
    triggerViewChange(renderer, tracked.canvas);
    tracked.resetCounters();
    renderer.render(snap4, 1 / 60);
    stats = renderer.getRenderStats();
    assert.equal(stats.fullRedraws, 2, `${name}: Frame 5 fullRedraws === 2`);
    assert.equal(stats.staticBakes, 2, `${name}: Frame 5 staticBakes === 2`);

    // Frame 6: staticDirty rebake (e.g. lazy bgImage.onload) on identical snapshot triggers fullRedraw
    renderer.staticDirty = true;
    tracked.resetCounters();
    renderer.render(snap4, 1 / 60);
    stats = renderer.getRenderStats();
    assert.equal(stats.staticBakes, 3, `${name}: Frame 6 staticBakes === 3`);
    assert.equal(stats.fullRedraws, 3, `${name}: Frame 6 fullRedraws === 3`);
    assert.ok(tracked.getCounters().drawCalls > 0, `${name}: Frame 6 repainted canvas`);

    // Frame 7-9: tilted overlay stays applied during partial redraws after tilt shake finishes
    const tiltedSnap = { ...snap4, tickIndex: 4, hud: { tiltWarnings: 3, tilted: true } };
    renderer.render(tiltedSnap, 1 / 60); // triggers 0.35s tilt shake -> fullRedraw
    renderer.render(tiltedSnap, 0.5); // finishes shake (wasShaking -> fullRedraw)
    const tiltedMovedBall = {
        ...tiltedSnap,
        tickIndex: 5,
        balls: [{ id: 1, position: { x: 212, y: 400, z: 0 }, radius: 10, velocity: { x: 50, y: 0, vz: 0 } }],
    };
    tracked.resetCounters();
    const prevPartials = renderer.getRenderStats().partialRedraws;
    renderer.render(tiltedMovedBall, 1 / 60);
    stats = renderer.getRenderStats();
    assert.equal(stats.partialRedraws, prevPartials + 1, `${name}: tilted move uses partialRedraw`);
    assert.ok(
        tracked.getCounters().fillRectColors.some((c) => typeof c === 'string' && c.includes('220, 38, 38')),
        `${name}: tilted partial redraw preserves red tilt overlay`,
    );

    renderer.destroy();
    assert.equal(renderer.staticCanvas, null, `${name}: destroy clears staticCanvas`);
}

// 2. Run suite on both PinballRenderer25D and PinballRenderer
runRendererSuite(
    'PinballRenderer25D',
    createPinballRenderer25D,
    (renderer) => renderer.setCameraPose({ yawDeg: 15 }),
);

runRendererSuite(
    'PinballRenderer',
    createPinballRenderer,
    (_renderer, canvas) => {
        canvas.clientWidth = 800;
        canvas.clientHeight = 1000;
    },
);

// 3. Graceful fallback when no offscreen canvas factory exists
{
    const tracked = createTrackedCanvas(600, 800);
    const r = createPinballRenderer25D(tracked.canvas);
    r.setTable(table); // no assets.createCanvas, no DOM/OffscreenCanvas in Node
    const snap = makeSnapshot(table);
    r.render(snap, 1 / 60);
    r.render(snap, 1 / 60);
    const stats = r.getRenderStats();
    assert.equal(stats.staticBakes, 0);
    assert.equal(stats.fullRedraws, 2);
    r.destroy();
}

// 4. PinballRenderer25D closest-point occlusion & ground shadow draw-order tests
{
    const extractLeftFlipperOrder = (events) => {
        const out = [];
        for (const ev of events) {
            if (ev.kind === 'groundShadow' || ev.kind === 'ball') {
                out.push(ev.kind);
            } else if (ev.kind === 'flipper' && ev.x < 340) {
                out.push('flipper');
            }
        }
        return out;
    };

    // 4a. Ball resting behind left flipper (rest angle): groundShadow -> ball -> flipper
    {
        const tracked = createTrackedCanvas(720, 960);
        const r = createPinballRenderer25D(tracked.canvas);
        r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        const snap = makeSnapshot(table, {
            balls: [{ id: 1, position: { x: 142, y: 694, z: 0 }, radius: 10, velocity: { x: 0, y: 0, vz: 0 } }],
        });
        tracked.resetCounters();
        r.render(snap, 1 / 60);
        assert.deepEqual(
            extractLeftFlipperOrder(tracked.getCounters().drawEvents),
            ['groundShadow', 'ball', 'flipper'],
            'Ball behind rest left flipper draws groundShadow -> ball -> flipper',
        );
        r.destroy();
    }

    // 4b. Ball cradled near pivot of RAISED left flipper (-0.52 rad): groundShadow -> ball -> flipper
    {
        const tracked = createTrackedCanvas(720, 960);
        const r = createPinballRenderer25D(tracked.canvas);
        r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        const raisedFlippers = table.flippers.map((f, idx) =>
            idx === 0 ? { ...f, currentAngleRad: -0.52 } : { ...f, currentAngleRad: f.restAngleRad },
        );
        const snap = makeSnapshot(table, {
            flippers: raisedFlippers,
            balls: [{ id: 1, position: { x: 126, y: 678, z: 0 }, radius: 10, velocity: { x: 0, y: 0, vz: 0 } }],
        });
        tracked.resetCounters();
        r.render(snap, 1 / 60);
        assert.deepEqual(
            extractLeftFlipperOrder(tracked.getCounters().drawEvents),
            ['groundShadow', 'ball', 'flipper'],
            'Ball cradled near raised left flipper pivot draws groundShadow -> ball -> flipper',
        );
        r.destroy();
    }

    // 4c. Ball draining in front of (below) left flipper: groundShadow -> flipper -> ball
    {
        const tracked = createTrackedCanvas(720, 960);
        const r = createPinballRenderer25D(tracked.canvas);
        r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        const snap = makeSnapshot(table, {
            balls: [{ id: 1, position: { x: 142, y: 726, z: 0 }, radius: 10, velocity: { x: 0, y: 60, vz: 0 } }],
        });
        tracked.resetCounters();
        r.render(snap, 1 / 60);
        assert.deepEqual(
            extractLeftFlipperOrder(tracked.getCounters().drawEvents),
            ['groundShadow', 'flipper', 'ball'],
            'Ball draining below left flipper draws groundShadow -> flipper -> ball',
        );
        r.destroy();
    }

    // 4d. Partial redraw parity when moving ball along stationary left flipper
    {
        const tracked = createTrackedCanvas(720, 960);
        const r = createPinballRenderer25D(tracked.canvas);
        r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        const snapA = makeSnapshot(table, {
            tickIndex: 1,
            balls: [{ id: 1, position: { x: 136, y: 691, z: 0 }, radius: 10, velocity: { x: 40, y: 18, vz: 0 } }],
        });
        r.render(snapA, 1 / 60);

        const snapB = makeSnapshot(table, {
            tickIndex: 2,
            balls: [{ id: 1, position: { x: 144, y: 695, z: 0 }, radius: 10, velocity: { x: 40, y: 18, vz: 0 } }],
        });
        tracked.resetCounters();
        r.render(snapB, 1 / 60);
        const stats = r.getRenderStats();
        assert.equal(stats.partialRedraws, 1, 'Moving ball along stationary flipper uses partialRedraw');
        assert.deepEqual(
            extractLeftFlipperOrder(tracked.getCounters().drawEvents),
            ['groundShadow', 'ball', 'flipper'],
            'Partial redraw preserves groundShadow -> ball -> flipper occlusion order',
        );
        r.destroy();
    }

    // 4e. Multiball near sling_right in yawed inspect mode: sling_right -> B1 (farther) -> B2 (nearer)
    {
        const tracked = createTrackedCanvas(720, 960);
        const r = createPinballRenderer25D(tracked.canvas);
        r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        r.setCameraMode('inspect');
        r.setCameraPose({ pitchDeg: 48, yawDeg: -18, distance: 920 });
        const snap = makeSnapshot(table, {
            balls: [
                { id: 1, position: { x: 272, y: 565, z: 0 }, radius: 10, velocity: { x: 0, y: 0, vz: 0 } },
                { id: 2, position: { x: 262, y: 583, z: 0 }, radius: 10, velocity: { x: 0, y: 0, vz: 0 } },
            ],
        });
        tracked.resetCounters();
        r.render(snap, 1 / 60);
        const events = tracked.getCounters().drawEvents;
        const slingIdx = events.findIndex((e) => e.kind === 'slingRight');
        const ballIndices = events
            .map((e, idx) => (e.kind === 'ball' ? { idx, y: e.y } : null))
            .filter(Boolean);
        assert.ok(slingIdx !== -1, 'Expected slingRight draw event');
        assert.equal(ballIndices.length, 2, 'Expected 2 ball draw events');
        assert.ok(slingIdx < ballIndices[0].idx, 'sling_right draws before B1');
        assert.ok(slingIdx < ballIndices[1].idx, 'sling_right draws before B2');
        assert.ok(
            ballIndices[0].y < ballIndices[1].y,
            `Expected farther ball B1 (cy=${ballIndices[0].y}) to draw before nearer ball B2 (cy=${ballIndices[1].y})`,
        );
        r.destroy();
    }
}

// 5. Task 15 regressions: inlane wall occlusion & plunger shooter-lane containment
{
    // 5a. Ball rolling down left inlane (84, 659) draws groundShadow -> ball -> left_inlane_guide (full & partial)
    const tracked = createTrackedCanvas(720, 960);
    const r = createPinballRenderer25D(tracked.canvas);
    r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });

    const cam = buildPinballCameraMatrices(r.getCameraPose(), 720, 960);
    const guideStart = projectPointToScreen(vec3(42, 650, 22), cam.viewProj, 720, 960);
    const dx = 122.76 - 42;
    const dy = 690.36 - 650;
    const len = Math.hypot(dx, dy);
    let nx = -dy / len;
    let ny = dx / len;
    if (ny < 0) {
        nx = -nx;
        ny = -ny;
    }
    const fLeft = table.flippers[0];
    const bTop = { x: fLeft.pivot.x - nx * fLeft.baseRadius, y: fLeft.pivot.y - ny * fLeft.baseRadius };
    const guideEnd = projectPointToScreen(vec3(bTop.x, bTop.y, 22), cam.viewProj, 720, 960);

    const extractInlaneOrder = (events) => {
        const out = [];
        for (const ev of events) {
            if (ev.kind === 'groundShadow' || ev.kind === 'ball') {
                out.push(ev.kind);
            } else if (
                ev.kind === 'polyRim' &&
                Math.abs(ev.x0 - guideStart.x) < 1 &&
                Math.abs(ev.y0 - guideStart.y) < 1 &&
                Math.abs(ev.x1 - guideEnd.x) < 1 &&
                Math.abs(ev.y1 - guideEnd.y) < 1
            ) {
                out.push('leftInlaneGuide');
            }
        }
        return out;
    };

    const snapA = makeSnapshot(table, {
        tickIndex: 1,
        balls: [{ id: 1, position: { x: 78, y: 656, z: 0 }, radius: 10, velocity: { x: 60, y: 30, vz: 0 } }],
    });
    tracked.resetCounters();
    r.render(snapA, 1 / 60);
    assert.deepEqual(
        extractInlaneOrder(tracked.getCounters().drawEvents),
        ['groundShadow', 'ball', 'leftInlaneGuide'],
        'Full redraw: ball in left inlane draws groundShadow -> ball -> leftInlaneGuide',
    );

    const snapB = makeSnapshot(table, {
        tickIndex: 2,
        balls: [{ id: 1, position: { x: 84, y: 659, z: 0 }, radius: 10, velocity: { x: 60, y: 30, vz: 0 } }],
    });
    tracked.resetCounters();
    r.render(snapB, 1 / 60);
    assert.equal(r.getRenderStats().partialRedraws, 1, 'Inlane move triggers partialRedraw');
    assert.deepEqual(
        extractInlaneOrder(tracked.getCounters().drawEvents),
        ['groundShadow', 'ball', 'leftInlaneGuide'],
        'Partial redraw: ball in left inlane draws groundShadow -> ball -> leftInlaneGuide',
    );
    r.destroy();
}

{
    // 5b. Plunger spring stays strictly inside laneRect.max.y (pull = 0 and pull = 1) in both renderers
    const laneMaxY = table.plunger.laneRect.max.y;

    for (const pull of [0, 1]) {
        // 2D renderer
        const t2d = createTrackedCanvas(720, 960);
        const r2d = createPinballRenderer(t2d.canvas);
        r2d.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        const snap = makeSnapshot(table);
        snap.plungers = [{ position: table.plunger.position, pullRatio: pull }];
        t2d.resetCounters();
        r2d.render(snap, 1 / 60);
        const spring2d = t2d.getCounters().drawEvents.find((e) => e.kind === 'plungerSpring');
        assert.ok(spring2d && spring2d.points.length > 0, `2D plunger spring drew at pull=${pull}`);
        for (const pt of spring2d.points) {
            assert.ok(pt.y <= laneMaxY + 1e-6, `2D spring y=${pt.y} <= laneMaxY=${laneMaxY} at pull=${pull}`);
        }
        r2d.destroy();

        // 2.5D renderer
        const t25 = createTrackedCanvas(720, 960);
        const r25 = createPinballRenderer25D(t25.canvas);
        r25.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });
        const cam = buildPinballCameraMatrices(r25.getCameraPose(), 720, 960);
        const zMid = ((table.plunger.z ?? 0) + (table.plunger.z ?? 0) + (table.plunger.zHeight ?? 20)) * 0.5;
        const maxLaneScreen = projectPointToScreen(
            vec3(table.plunger.position.x, laneMaxY, zMid),
            cam.viewProj,
            720,
            960,
        );
        t25.resetCounters();
        r25.render(snap, 1 / 60);
        const spring25 = t25.getCounters().drawEvents.find((e) => e.kind === 'plungerSpring');
        assert.ok(spring25 && spring25.points.length > 0, `2.5D plunger spring drew at pull=${pull}`);
        for (const pt of spring25.points) {
            assert.ok(
                pt.y <= maxLaneScreen.y + 0.5,
                `2.5D spring screen y=${pt.y} <= maxLaneScreen.y=${maxLaneScreen.y} at pull=${pull}`,
            );
        }
        r25.destroy();
    }
}

// 6. Task 17: Live 2.5D backbox DMD dirty-rect updates (tight partial rect + zero-draw idle skip)
{
    const tracked = createTrackedCanvas(720, 960);
    const r = createPinballRenderer25D(tracked.canvas);
    r.setTable(table, { createCanvas: (w, h) => createTrackedCanvas(w, h).canvas });

    const snap0 = makeSnapshot(table, { hud: { score: 0, ballNumber: 1, totalBalls: 3, multiplier: 1 } });
    tracked.resetCounters();
    r.render(snap0, 1 / 60);
    assert.equal(r.getRenderStats().fullRedraws, 1);
    assert.equal(r.getRenderStats().staticBakes, 1);

    // Idle frame skips completely
    tracked.resetCounters();
    r.render(snap0, 1 / 60);
    assert.equal(r.getRenderStats().skippedFrames, 1);
    assert.equal(tracked.getCounters().drawCalls, 0);

    // Changing only hud.score triggers a tight partial redraw (< 15% of canvas) with staticBakes === 1
    const snap1 = makeSnapshot(table, {
        hud: { score: 12500, highScore: 12500, ballNumber: 1, totalBalls: 3, multiplier: 1 },
    });
    tracked.resetCounters();
    r.render(snap1, 1 / 60);
    const stats = r.getRenderStats();
    assert.equal(stats.partialRedraws, 1, 'DMD score update uses partialRedraw');
    assert.equal(stats.staticBakes, 1, 'DMD score update does not rebake staticCanvas');
    assert.ok(
        stats.lastDirtyAreaRatio > 0 && stats.lastDirtyAreaRatio < 0.15,
        `DMD dirty area ratio tight (${stats.lastDirtyAreaRatio})`,
    );

    // Subsequent identical frame skips with 0 draw calls
    tracked.resetCounters();
    r.render(snap1, 1 / 60);
    assert.equal(r.getRenderStats().skippedFrames, 2);
    assert.equal(tracked.getCounters().drawCalls, 0);
    r.destroy();
}

console.log('dirty rects tests passed');
