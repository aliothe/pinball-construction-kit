import assert from 'node:assert/strict';
import {
    buildPinballCameraMatrices,
    fitPinballCameraPose,
    mat4Identity,
    mat4Invert,
    mat4Multiply,
    projectPointToScreen,
    unprojectRayToPlaneZ,
    vec3,
} from '../web/player/math3d.js';

function assertClose(a, b, eps, label) {
    assert.ok(Math.abs(a - b) <= eps, `${label}: expected ${a} ≈ ${b} (diff=${Math.abs(a - b)})`);
}

// 1. Matrix multiply and invert round-trip
{
    const cam = buildPinballCameraMatrices(
        { pitchDeg: 48, yawDeg: -15, distance: 920, fovDeg: 42, targetX: 200, targetY: 400, targetZ: 0 },
        800,
        900,
    );
    assert.ok(cam.invViewProj !== null);
    const prod = mat4Multiply(cam.viewProj, cam.invViewProj);
    const id = mat4Identity();
    for (let i = 0; i < 16; i += 1) {
        assertClose(prod[i], id[i], 1e-6, `M * inv(M) [${i}]`);
    }

    const zero = new Float64Array(16);
    assert.equal(mat4Invert(zero), null);
}

// 2. Handedness & coordinate orientation checks at pitchDeg = 0 and pitchDeg = 42
for (const pitchDeg of [0, 42]) {
    const cam = buildPinballCameraMatrices(
        { pitchDeg, yawDeg: 0, distance: 920, fovDeg: 42, targetX: 200, targetY: 400, targetZ: 0 },
        800,
        1000,
    );
    const left = projectPointToScreen(vec3(0, 400, 0), cam.viewProj, 800, 1000);
    const right = projectPointToScreen(vec3(400, 400, 0), cam.viewProj, 800, 1000);
    assert.ok(left.visible && right.visible);
    assert.ok(left.x < right.x, `pitch=${pitchDeg}: expected x=0 left of x=400 (${left.x} < ${right.x})`);

    const top = projectPointToScreen(vec3(200, 0, 0), cam.viewProj, 800, 1000);
    const bottom = projectPointToScreen(vec3(200, 800, 0), cam.viewProj, 800, 1000);
    assert.ok(top.visible && bottom.visible);
    assert.ok(top.y < bottom.y, `pitch=${pitchDeg}: expected y=0 above y=800 (${top.y} < ${bottom.y})`);

    if (pitchDeg > 0) {
        const lowZ = projectPointToScreen(vec3(200, 400, 0), cam.viewProj, 800, 1000);
        const highZ = projectPointToScreen(vec3(200, 400, 44), cam.viewProj, 800, 1000);
        assert.ok(lowZ.visible && highZ.visible);
        assert.ok(highZ.y < lowZ.y, `pitch=${pitchDeg}: expected z=44 above z=0 (${highZ.y} < ${lowZ.y})`);
    }
}

// 3. Round-trip project -> unprojectRayToPlaneZ across cabinet, inspect, and topdown poses
const poses = [
    { name: 'cabinet', pitchDeg: 48, yawDeg: 0, distance: 920, fovDeg: 42, targetX: 200, targetY: 400, targetZ: 0 },
    { name: 'inspect', pitchDeg: 52, yawDeg: -18, distance: 880, fovDeg: 44, targetX: 200, targetY: 380, targetZ: 12 },
    { name: 'topdown', pitchDeg: 0, yawDeg: 0, distance: 1140, fovDeg: 40, targetX: 200, targetY: 400, targetZ: 0 },
];

const viewportW = 720;
const viewportH = 960;

for (const pose of poses) {
    const cam = buildPinballCameraMatrices(pose, viewportW, viewportH);
    for (const targetZ of [0, 44]) {
        const samples = [
            vec3(60, 160, targetZ),
            vec3(200, 400, targetZ),
            vec3(340, 680, targetZ),
        ];
        for (const pt of samples) {
            const screen = projectPointToScreen(pt, cam.viewProj, viewportW, viewportH);
            assert.ok(screen.visible, `${pose.name} z=${targetZ} point should be visible`);
            const ndcX = (screen.x / viewportW) * 2 - 1;
            const ndcY = 1 - (screen.y / viewportH) * 2;
            const unproj = unprojectRayToPlaneZ(ndcX, ndcY, cam.invViewProj, targetZ);
            assert.ok(unproj !== null, `${pose.name} z=${targetZ} unproject returned null`);
            assertClose(unproj.x, pt.x, 1e-3, `${pose.name} z=${targetZ} x`);
            assertClose(unproj.y, pt.y, 1e-3, `${pose.name} z=${targetZ} y`);
            assertClose(unproj.z, targetZ, 1e-6, `${pose.name} z=${targetZ} z`);
        }
    }
}

// 4. Viewport framing checks for cabinet, inspect, and topdown presets
{
    const bounds = { width: 400, height: 800, depth: 32, cabinetMargin: 18, backRimZ: 28, frontLipZ: 6, topZ: 48 };
    const viewports = [
        [560, 840],
        [720, 960],
        [900, 700],
    ];
    const presetPoses = [
        { name: 'cabinet', pitchDeg: 48, yawDeg: 0, distance: 920, fovDeg: 42, targetX: 200, targetY: 416, targetZ: 0 },
        { name: 'inspect', pitchDeg: 52, yawDeg: -18, distance: 880, fovDeg: 44, targetX: 200, targetY: 416, targetZ: 12 },
        { name: 'topdown', pitchDeg: 0, yawDeg: 0, distance: 1140, fovDeg: 40, targetX: 200, targetY: 400, targetZ: 0 },
    ];
    const checkPoints = [
        vec3(0, 0, 0),
        vec3(400, 0, 0),
        vec3(0, 800, 0),
        vec3(400, 800, 0),
        vec3(200, 0, 28), // top arch
        vec3(200, 800, 0), // drain
        vec3(-18, -18, 28),
        vec3(418, -18, 28),
        vec3(-18, 818, 6),
        vec3(418, 818, 6),
    ];

    for (const [w, h] of viewports) {
        for (const base of presetPoses) {
            const fitted = fitPinballCameraPose(base, bounds, w, h, 0.05);
            assert.ok(fitted.distance >= 420 && fitted.distance <= 1800, `${base.name} ${w}x${h} distance in range`);
            const cam = buildPinballCameraMatrices(fitted, w, h);
            for (const pt of checkPoints) {
                const screen = projectPointToScreen(pt, cam.viewProj, w, h);
                assert.ok(screen.visible, `${base.name} ${w}x${h} point (${pt.x},${pt.y},${pt.z}) visible`);
                assert.ok(
                    screen.x >= 0 && screen.x <= w && screen.y >= 0 && screen.y <= h,
                    `${base.name} ${w}x${h} point (${pt.x},${pt.y},${pt.z}) inside viewport: (${screen.x.toFixed(1)}, ${screen.y.toFixed(1)})`,
                );
            }
        }
    }
}

// 5. Viewport framing with upright 2.5D cabinet backbox/head (headHeight=195, headDepth=64, headOverhang=14)
{
    const headBounds = {
        width: 400,
        height: 800,
        depth: 32,
        cabinetMargin: 18,
        backRimZ: 28,
        frontLipZ: 6,
        topZ: 48,
        headHeight: 195,
        headDepth: 64,
        headOverhang: 14,
    };
    const headViewports = [
        [560, 840],
        [600, 900],
        [720, 960],
        [900, 700],
    ];
    const headPresets = [
        { name: 'cabinet', pitchDeg: 48, yawDeg: 0, distance: 920, fovDeg: 42, targetX: 200, targetY: 352, targetZ: 28 },
        { name: 'inspect', pitchDeg: 52, yawDeg: -18, distance: 880, fovDeg: 44, targetX: 200, targetY: 352, targetZ: 36 },
    ];
    const hx0 = -18 - 14;
    const hx1 = 418 + 14;
    const hyFront = -18;
    const hyBack = -18 - 64;
    const hzBot = 28;
    const hzTop = 28 + 195;
    const headCorners = [
        vec3(hx0, hyFront, hzBot),
        vec3(hx1, hyFront, hzBot),
        vec3(hx0, hyBack, hzBot),
        vec3(hx1, hyBack, hzBot),
        vec3(hx0, hyFront, hzTop),
        vec3(hx1, hyFront, hzTop),
        vec3(hx0, hyBack, hzTop),
        vec3(hx1, hyBack, hzTop),
        vec3(0, 800, 0),
        vec3(400, 800, 0),
    ];

    for (const [w, h] of headViewports) {
        for (const base of headPresets) {
            const fitted = fitPinballCameraPose(base, headBounds, w, h, 0.05);
            assert.ok(fitted.distance >= 420 && fitted.distance <= 1800, `${base.name} head ${w}x${h} distance in range`);
            const cam = buildPinballCameraMatrices(fitted, w, h);
            for (const pt of headCorners) {
                const screen = projectPointToScreen(pt, cam.viewProj, w, h);
                assert.ok(screen.visible, `${base.name} head ${w}x${h} corner (${pt.x},${pt.y},${pt.z}) visible`);
                assert.ok(
                    screen.x >= 0 && screen.x <= w && screen.y >= 0 && screen.y <= h,
                    `${base.name} head ${w}x${h} corner (${pt.x},${pt.y},${pt.z}) inside viewport: (${screen.x.toFixed(1)}, ${screen.y.toFixed(1)})`,
                );
            }
        }
    }
}

console.log('math3d tests passed');
