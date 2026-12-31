// Zero-DOM automated WASM playtester and dynamic visual probe generator.

import { findFlipperFeedGuides } from './table-preflight.js';

function assertFinite(value, label, errors) {
    if (typeof value !== 'number' || !Number.isFinite(value)) {
        errors.push(`Non-finite ${label}: ${value}`);
        return false;
    }
    return true;
}

function validateSnapshot(snap, pfW, pfH, maxZBound, label, errors) {
    if (!snap || !snap.hud) {
        errors.push(`${label}: missing snapshot.hud`);
        return false;
    }
    let ok = true;
    ok = assertFinite(snap.hud.score, `${label}.hud.score`, errors) && ok;
    ok = assertFinite(snap.hud.multiplier, `${label}.hud.multiplier`, errors) && ok;
    for (let i = 0; i < (snap.balls || []).length; i += 1) {
        const b = snap.balls[i];
        ok = assertFinite(b.position?.x, `${label}.balls[${i}].x`, errors) && ok;
        ok = assertFinite(b.position?.y, `${label}.balls[${i}].y`, errors) && ok;
        ok = assertFinite(b.position?.z, `${label}.balls[${i}].z`, errors) && ok;
        ok = assertFinite(b.velocity?.x, `${label}.balls[${i}].vx`, errors) && ok;
        ok = assertFinite(b.velocity?.y, `${label}.balls[${i}].vy`, errors) && ok;
        if (b.position) {
            if (b.position.x < -4 || b.position.x > pfW + 4 || b.position.y < -4 || b.position.y > pfH + 40) {
                errors.push(`${label}: ball[${i}] out of XY bounds (${b.position.x.toFixed(1)}, ${b.position.y.toFixed(1)})`);
                ok = false;
            }
            if (b.position.z < -2 || b.position.z > maxZBound) {
                errors.push(`${label}: ball[${i}] out of Z bounds (${b.position.z.toFixed(1)})`);
                ok = false;
            }
        }
    }
    for (let i = 0; i < (snap.flippers || []).length; i += 1) {
        ok = assertFinite(snap.flippers[i].currentAngleRad, `${label}.flippers[${i}].angle`, errors) && ok;
    }
    return ok;
}

function insideRect(x, y, rect, pad = 0) {
    if (!rect || !rect.min || !rect.max) {
        return false;
    }
    return (
        x >= rect.min.x - pad &&
        x <= rect.max.x + pad &&
        y >= rect.min.y - pad &&
        y <= rect.max.y + pad
    );
}

function computeFlipperTriggerZones(table) {
    const ballR = table.playfield?.ballRadius || 10;
    const margin = ballR + 28;
    const leftZones = [];
    const rightZones = [];
    for (const f of table.flippers || []) {
        const len = f.length || 50;
        const rMax = Math.max(f.baseRadius || 9, f.tipRadius || 5);
        const restTip = {
            x: f.pivot.x + Math.cos(f.restAngleRad) * len,
            y: f.pivot.y + Math.sin(f.restAngleRad) * len,
        };
        const actTip = {
            x: f.pivot.x + Math.cos(f.activeAngleRad) * len,
            y: f.pivot.y + Math.sin(f.activeAngleRad) * len,
        };
        const zone = {
            id: f.id,
            minX: Math.min(f.pivot.x, restTip.x, actTip.x) - rMax - margin * 0.5,
            maxX: Math.max(f.pivot.x, restTip.x, actTip.x) + rMax + margin * 0.5,
            minY: Math.min(f.pivot.y, restTip.y, actTip.y) - rMax - margin,
            maxY: Math.max(f.pivot.y, restTip.y, actTip.y) + rMax + margin * 0.4,
        };
        if (String(f.side || '').toLowerCase() === 'left') {
            leftZones.push(zone);
        } else {
            rightZones.push(zone);
        }
    }
    return { leftZones, rightZones };
}

export async function runTablePlaytest(runtime, table, options = {}) {
    const {
        soakTicks = 1800,
        sampleEvery = 0,
        pulls = [0.45, 0.75, 1.0],
        dt = 1 / 60,
        loadTable = true,
    } = options;

    const errors = [];
    const warnings = [];
    const pfW = table.playfield?.width || 400;
    const pfH = table.playfield?.height || 800;
    const laneRect = table.plunger?.laneRect || null;
    const maxRampZ = (table.ramps || []).reduce(
        (acc, ramp) => Math.max(acc, ...(ramp.points || []).map((p) => p.z ?? 0)),
        0,
    );
    const maxZBound = Math.max(120, maxRampZ + 80);

    if (loadTable) {
        const res = runtime.loadTableJson(JSON.stringify(table));
        if (!res?.ok) {
            errors.push(`loadTableJson failed: ${res?.error || 'unknown error'}`);
            return {
                passed: false,
                errors,
                warnings,
                plungeSweep: [],
                lifecycle: { passed: false },
                determinism: { passed: false },
                soak: {},
                coverage: {},
                sampledFrames: [],
            };
        }
    }

    // Check 1: Plunger sweep.
    const plungeSweep = [];
    let anyExitedLane = false;
    for (const pull of pulls) {
        runtime.resetGame();
        runtime.startGame();
        runtime.setInput({ plungerPull: pull });
        for (let t = 0; t < 45; t += 1) {
            runtime.step(dt);
            const s = runtime.getRenderSnapshot();
            if ((s.plungers?.[0]?.pullRatio ?? 0) >= pull * 0.96) {
                break;
            }
        }
        runtime.setInput({ plungerPull: pull, plungerReleased: true });
        runtime.step(dt);
        runtime.setInput({});

        let exitedLane = false;
        let minX = Infinity;
        let minY = Infinity;
        let maxZ = 0;
        for (let t = 0; t < 180; t += 1) {
            runtime.step(dt);
            runtime.drainAudioCues();
            const snap = runtime.getRenderSnapshot();
            if (!validateSnapshot(snap, pfW, pfH, maxZBound, `sweep(${pull})#${t}`, errors)) {
                break;
            }
            for (const b of snap.balls || []) {
                if (b.position.x < minX) minX = b.position.x;
                if (b.position.y < minY) minY = b.position.y;
                if (b.position.z > maxZ) maxZ = b.position.z;
                if (!laneRect || !insideRect(b.position.x, b.position.y, laneRect, 2)) {
                    exitedLane = true;
                }
            }
        }
        if (exitedLane) {
            anyExitedLane = true;
        }
        plungeSweep.push({ pull, exitedLane, minX, minY, maxZ });
    }
    if (!anyExitedLane) {
        errors.push(`Plunger sweep failed: ball never exited shooter lane across pulls [${pulls.join(', ')}].`);
    }

    // Check 2: Lifecycle & tilt lockout.
    const lifecycle = { passed: false, reachedTilt: false, flippersLockedWhenTilted: false, resetClean: false };
    {
        runtime.resetGame();
        const attractSnap = runtime.getRenderSnapshot();
        if (attractSnap.hud.phase !== 'Attract' || attractSnap.balls.length !== 0 || attractSnap.hud.score !== 0) {
            errors.push(`Lifecycle: expected Attract/empty/score=0 after reset, got phase=${attractSnap.hud.phase}`);
        }
        runtime.startGame();
        const readySnap = runtime.getRenderSnapshot();
        if (readySnap.hud.phase !== 'ReadyToLaunch') {
            errors.push(`Lifecycle: expected ReadyToLaunch after startGame, got ${readySnap.hud.phase}`);
        }
        runtime.setInput({ plungerPull: 0.9 });
        for (let t = 0; t < 12; t += 1) runtime.step(dt);
        runtime.setInput({ plungerPull: 0.9, plungerReleased: true });
        runtime.step(dt);
        runtime.setInput({});
        for (let t = 0; t < 60; t += 1) {
            runtime.step(dt);
            if (runtime.getRenderSnapshot().hud.phase === 'BallInPlay') {
                break;
            }
        }

        // Trigger nudges until tilted.
        for (let t = 0; t < 80; t += 1) {
            if (t % 2 === 0) {
                runtime.setInput({ nudgeLeft: true, nudgeUp: true });
            } else {
                runtime.setInput({});
            }
            runtime.step(dt);
            runtime.drainAudioCues();
            if (runtime.getRenderSnapshot().hud.tilted) {
                lifecycle.reachedTilt = true;
                break;
            }
        }
        if (!lifecycle.reachedTilt) {
            errors.push('Lifecycle: failed to trigger tilted state via nudges.');
        } else {
            runtime.setInput({ leftFlipperHeld: true, rightFlipperHeld: true });
            let locked = true;
            for (let t = 0; t < 10; t += 1) {
                runtime.step(dt);
                const snap = runtime.getRenderSnapshot();
                for (let i = 0; i < (table.flippers || []).length; i += 1) {
                    const f = snap.flippers?.[i];
                    const def = table.flippers[i];
                    if (f && Math.abs(f.currentAngleRad - def.restAngleRad) > 1e-3) {
                        locked = false;
                    }
                }
            }
            runtime.setInput({});
            lifecycle.flippersLockedWhenTilted = locked;
            if (!locked) {
                errors.push('Lifecycle: flippers moved while tilted.');
            }
        }

        runtime.resetGame();
        const postReset = runtime.getRenderSnapshot();
        lifecycle.resetClean =
            postReset.hud.score === 0 && !postReset.hud.tilted && (postReset.balls || []).length === 0;
        if (!lifecycle.resetClean) {
            errors.push('Lifecycle: resetGame did not restore clean initial state.');
        }
        lifecycle.passed = lifecycle.reachedTilt && lifecycle.flippersLockedWhenTilted && lifecycle.resetClean;
    }

    // Check 3: Determinism across two identical 180-tick scripted runs.
    const runTrace = () => {
        runtime.resetGame();
        runtime.startGame();
        for (let t = 0; t < 180; t += 1) {
            if (t < 10) {
                runtime.setInput({ plungerPull: 0.9 });
            } else if (t === 10) {
                runtime.setInput({ plungerPull: 0.9, plungerReleased: true });
            } else if (t >= 90 && t <= 105) {
                runtime.setInput({ leftFlipperHeld: true, rightFlipperHeld: true });
            } else {
                runtime.setInput({});
            }
            runtime.step(dt);
            runtime.drainAudioCues();
        }
        const s = runtime.getRenderSnapshot();
        return {
            tickIndex: s.tickIndex,
            score: s.hud.score,
            balls: (s.balls || []).map((b) => ({
                x: b.position.x,
                y: b.position.y,
                z: b.position.z,
                vx: b.velocity.x,
                vy: b.velocity.y,
                vz: b.velocity.vz,
            })),
            flippers: (s.flippers || []).map((f) => f.currentAngleRad),
        };
    };
    const traceA = runTrace();
    const traceB = runTrace();
    const detMatch = JSON.stringify(traceA) === JSON.stringify(traceB);
    if (!detMatch) {
        errors.push('Determinism check failed: two identical 180-tick traces diverged.');
    }

    // Check 4: Dynamic multi-flipper bot soak.
    const { leftZones, rightZones } = computeFlipperTriggerZones(table);
    const bumpersHit = new Set();
    const slingshotsHit = new Set();
    const targetsHit = new Set();
    const rolloversHit = new Set();
    const spinnersSpun = new Set();
    const saucersEntered = new Set();
    const phasesSeen = new Set();
    const sampledFrames = [];

    runtime.resetGame();
    runtime.startGame();
    let launchCount = 0;
    let prevBallPos = null;
    let stuckCount = 0;
    let maxStuck = 0;
    let maxZ = 0;
    let maxScore = 0;
    let ballsDrained = 0;
    let prevBallNumber = 1;
    let prevBumperFlash = (table.bumpers || []).map(() => 0);
    let prevSlingFlash = (table.slingshots || []).map(() => 0);
    let prevTargetFlash = (table.targets || []).map(() => 0);
    let prevRolloverActive = (table.rollovers || []).map(() => false);
    let prevSpinnerAngle = (table.spinners || []).map(() => 0);

    for (let tick = 0; tick < soakTicks; tick += 1) {
        const snapBefore = runtime.getRenderSnapshot();
        phasesSeen.add(snapBefore.hud.phase);
        const input = {};

        if (snapBefore.hud.phase === 'GameOver') {
            runtime.startGame();
        } else if (snapBefore.hud.phase === 'ReadyToLaunch') {
            const pullsCycle = [0.78, 0.9, 1.0, 0.84];
            const pullPower = pullsCycle[launchCount % pullsCycle.length];
            const mod = tick % 14;
            if (mod < 9) {
                input.plungerPull = pullPower;
            } else if (mod === 9) {
                input.plungerPull = pullPower;
                input.plungerReleased = true;
                launchCount += 1;
            }
        } else if (snapBefore.hud.phase === 'BallInPlay') {
            let leftTrigger = false;
            let rightTrigger = false;
            for (const b of snapBefore.balls || []) {
                const bx = b.position.x;
                const by = b.position.y;
                if (leftZones.some((z) => bx >= z.minX && bx <= z.maxX && by >= z.minY && by <= z.maxY)) {
                    leftTrigger = true;
                }
                if (rightZones.some((z) => bx >= z.minX && bx <= z.maxX && by >= z.minY && by <= z.maxY)) {
                    rightTrigger = true;
                }
            }
            const pulseOn = (tick % 16) < 11;
            input.leftFlipperHeld = leftTrigger && pulseOn;
            input.rightFlipperHeld = rightTrigger && pulseOn;
        }

        runtime.setInput(input);
        runtime.step(dt);
        runtime.drainAudioCues();

        const snap = runtime.getRenderSnapshot();
        phasesSeen.add(snap.hud.phase);
        if (!validateSnapshot(snap, pfW, pfH, maxZBound, `soak#${tick}`, errors)) {
            break;
        }

        if (snap.hud.score > maxScore) maxScore = snap.hud.score;
        if (snap.hud.ballNumber > prevBallNumber || (snapBefore.hud.phase === 'BallInPlay' && snap.hud.phase === 'ReadyToLaunch')) {
            ballsDrained += 1;
        }
        prevBallNumber = snap.hud.ballNumber;

        for (const b of snap.balls || []) {
            if (b.position.z > maxZ) maxZ = b.position.z;
        }

        // Coverage tracking.
        for (let i = 0; i < (table.bumpers || []).length; i += 1) {
            const fl = snap.bumpers?.[i]?.flashIntensity ?? 0;
            if (fl > prevBumperFlash[i] + 0.05) bumpersHit.add(table.bumpers[i].id || `bumper_${i}`);
            prevBumperFlash[i] = fl;
        }
        for (let i = 0; i < (table.slingshots || []).length; i += 1) {
            const fl = snap.slingshots?.[i]?.flashIntensity ?? 0;
            if (fl > prevSlingFlash[i] + 0.05) slingshotsHit.add(table.slingshots[i].id || `sling_${i}`);
            prevSlingFlash[i] = fl;
        }
        for (let i = 0; i < (table.targets || []).length; i += 1) {
            const fl = snap.targets?.[i]?.flashIntensity ?? 0;
            if (fl > prevTargetFlash[i] + 0.05 || snap.targets?.[i]?.dropped) {
                targetsHit.add(table.targets[i].id || `target_${i}`);
            }
            prevTargetFlash[i] = fl;
        }
        for (let i = 0; i < (table.rollovers || []).length; i += 1) {
            const active = Boolean(snap.rollovers?.[i]?.occupied || (snap.rollovers?.[i]?.flashIntensity ?? 0) > 0.05);
            if (active && !prevRolloverActive[i]) rolloversHit.add(table.rollovers[i].id || `rollover_${i}`);
            prevRolloverActive[i] = active;
        }
        for (let i = 0; i < (table.spinners || []).length; i += 1) {
            const ang = snap.spinners?.[i]?.spinAngleRad ?? 0;
            if (Math.abs(ang - prevSpinnerAngle[i]) > 0.05) spinnersSpun.add(table.spinners[i].id || `spinner_${i}`);
            prevSpinnerAngle[i] = ang;
        }
        for (let i = 0; i < (table.saucers || []).length; i += 1) {
            if (snap.saucers?.[i]?.hasBall || (snap.saucers?.[i]?.flashIntensity ?? 0) > 0.05) {
                saucersEntered.add(table.saucers[i].id || `saucer_${i}`);
            }
        }

        // Stuck-ball trap detection.
        if (
            snap.hud.phase === 'BallInPlay' &&
            (snap.balls || []).length === 1 &&
            !input.leftFlipperHeld &&
            !input.rightFlipperHeld
        ) {
            const p = snap.balls[0].position;
            const inLane = laneRect && insideRect(p.x, p.y, laneRect, 2);
            const inSaucer = (table.saucers || []).some(
                (sc) => Math.hypot(p.x - sc.position.x, p.y - sc.position.y) <= (sc.radius || 16) + 4,
            );
            if (!inLane && !inSaucer && prevBallPos && Math.hypot(p.x - prevBallPos.x, p.y - prevBallPos.y) < 1.5) {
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

        if (sampleEvery > 0 && tick % sampleEvery === 0 && sampledFrames.length < 12 && (snap.balls || []).length > 0) {
            sampledFrames.push({
                name: `bot_tick_${tick}`,
                dt,
                snap: structuredClone(snap),
            });
        }
    }

    if (maxStuck > 180) {
        errors.push(`Bot soak detected stuck ball (${maxStuck} consecutive ticks moving < 1.5px).`);
    }
    if (maxScore <= 0) {
        errors.push(`Bot soak scored 0 points over ${soakTicks} ticks.`);
    }

    const untouchedElements = [];
    for (const b of table.bumpers || []) if (!bumpersHit.has(b.id)) untouchedElements.push(b.id);
    for (const s of table.slingshots || []) if (!slingshotsHit.has(s.id)) untouchedElements.push(s.id);
    for (const t of table.targets || []) if (!targetsHit.has(t.id)) untouchedElements.push(t.id);
    for (const r of table.rollovers || []) if (!rolloversHit.has(r.id)) untouchedElements.push(r.id);
    for (const sp of table.spinners || []) if (!spinnersSpun.has(sp.id)) untouchedElements.push(sp.id);
    for (const sc of table.saucers || []) if (!saucersEntered.has(sc.id)) untouchedElements.push(sc.id);
    if (untouchedElements.length > 0) {
        warnings.push(`Untouched elements during ${soakTicks}-tick soak: ${untouchedElements.join(', ')}`);
    }

    return {
        passed: errors.length === 0,
        errors,
        warnings,
        plungeSweep,
        lifecycle,
        determinism: { passed: detMatch, traceA, traceB },
        soak: { soakTicks, maxStuck, maxZ, maxScore, ballsDrained, phasesSeen: [...phasesSeen] },
        coverage: {
            bumpersHit: [...bumpersHit],
            slingshotsHit: [...slingshotsHit],
            targetsHit: [...targetsHit],
            rolloversHit: [...rolloversHit],
            spinnersSpun: [...spinnersSpun],
            saucersEntered: [...saucersEntered],
            untouchedElements,
        },
        sampledFrames,
    };
}

export function generateTableVisualProbes(table) {
    const pfW = table.playfield?.width || 400;
    const pfH = table.playfield?.height || 800;
    const ballR = table.playfield?.ballRadius || 10;
    const flippers = table.flippers || [];
    const leftFlippers = flippers
        .filter((f) => String(f.side || '').toLowerCase() === 'left')
        .sort((a, b) => b.pivot.y - a.pivot.y);
    const rightFlippers = flippers
        .filter((f) => String(f.side || '').toLowerCase() === 'right')
        .sort((a, b) => b.pivot.y - a.pivot.y);
    const bottomLeft = leftFlippers[0] || flippers[0];
    const bottomRight = rightFlippers[0] || flippers[flippers.length - 1];
    const feedGuides = findFlipperFeedGuides(table);

    const baseSnap = {
        tickIndex: 0,
        elapsedSeconds: 0,
        hud: {
            score: 0,
            highScore: 0,
            ballNumber: 1,
            ballsRemaining: table.playfield?.ballsPerGame || 3,
            totalBalls: table.playfield?.ballsPerGame || 3,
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
        flippers: flippers.map((f) => ({
            id: f.id,
            side: String(f.side || '').toLowerCase() === 'left' ? 'Left' : 'Right',
            pivot: { ...f.pivot },
            length: f.length,
            baseRadius: f.baseRadius,
            tipRadius: f.tipRadius,
            currentAngleRad: f.restAngleRad,
        })),
        plungers: table.plunger
            ? [
                  {
                      id: table.plunger.id,
                      position: { ...table.plunger.position },
                      width: table.plunger.width,
                      height: table.plunger.height,
                      pullRatio: 0,
                  },
              ]
            : [],
        bumpers: (table.bumpers || []).map((b) => ({
            id: b.id,
            position: { ...b.position },
            radius: b.radius,
            flashIntensity: 0,
        })),
        slingshots: (table.slingshots || []).map((s) => ({
            id: s.id,
            flashIntensity: 0,
        })),
        targets: (table.targets || []).map((t) => ({
            id: t.id,
            kind: String(t.kind || '').toLowerCase() === 'drop' ? 'Drop' : 'Standup',
            bankId: t.bankId || '',
            dropped: false,
            flashIntensity: 0,
        })),
        rollovers: (table.rollovers || []).map((r) => ({
            id: r.id,
            occupied: false,
            flashIntensity: 0,
        })),
        spinners: (table.spinners || []).map((sp) => ({
            id: sp.id,
            spinAngleRad: 0,
            spinVelocity: 0,
        })),
        saucers: (table.saucers || []).map((sc) => ({
            id: sc.id,
            hasBall: false,
            flashIntensity: 0,
        })),
        lamps: (table.lamps || []).map((l) => ({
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
        if (overrides.hud) {
            s.hud = { ...baseSnap.hud, ...overrides.hud };
        }
        return s;
    };

    const frames = [];
    const idleBallPos = { x: pfW * 0.45, y: pfH * 0.38, z: 0 };

    // 1. initial_idle -> identical_skip
    frames.push({
        name: 'initial_idle',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 1,
            elapsedSeconds: 0.1,
            balls: [{ position: { ...idleBallPos }, radius: ballR, velocity: { x: 100, y: 120, vz: 0 } }],
        }),
    });
    frames.push({
        name: 'identical_skip',
        dt: 1 / 60,
        expectSkip: true,
        snap: cloneSnap({
            tickIndex: 1,
            elapsedSeconds: 0.1,
            balls: [{ position: { ...idleBallPos }, radius: ballR, velocity: { x: 100, y: 120, vz: 0 } }],
        }),
    });

    // 2. Flipper-feeding inlane probes (if present)
    const leftGuide = feedGuides.find((g) => g.flipperSide === 'left') || feedGuides[0];
    let inlaneProbeMeta = null;
    if (leftGuide) {
        const a = leftGuide.start;
        const b = leftGuide.end;
        const dx = b.x - a.x;
        const dy = b.y - a.y;
        const len = Math.hypot(dx, dy) || 1;
        let upNx = dy / len;
        let upNy = -dx / len;
        if (upNy > 0) {
            upNx = -upNx;
            upNy = -upNy;
        }
        const midX = (a.x + b.x) * 0.52 + upNx * (ballR + 1.5);
        const midY = (a.y + b.y) * 0.52 + upNy * (ballR + 1.5);
        const endX = b.x + upNx * (ballR + 2);
        const endY = b.y + upNy * (ballR + 2);
        inlaneProbeMeta = {
            ...leftGuide,
            sampleX: (a.x + b.x) * 0.52,
            sampleY: (a.y + b.y) * 0.52,
        };

        frames.push({
            name: 'inlane_slope',
            dt: 1 / 60,
            snap: cloneSnap({
                tickIndex: 2,
                elapsedSeconds: 0.12,
                hud: { score: 250, highScore: 250 },
                balls: [{ position: { x: midX, y: midY, z: 0 }, radius: ballR, velocity: { x: 150, y: 90, vz: 0 } }],
            }),
        });
        frames.push({
            name: 'inlane_to_paddle',
            dt: 1 / 60,
            snap: cloneSnap({
                tickIndex: 3,
                elapsedSeconds: 0.14,
                hud: { score: 250, highScore: 250 },
                balls: [{ position: { x: endX, y: endY, z: 0 }, radius: ballR, velocity: { x: 150, y: 80, vz: 0 } }],
            }),
        });
    }

    // 3. on_paddle & raised_paddle
    if (bottomLeft) {
        const restA = bottomLeft.restAngleRad;
        const upNx = Math.sin(restA);
        const upNy = -Math.cos(restA);
        const midDist = (bottomLeft.length || 52) * 0.52;
        const onX = bottomLeft.pivot.x + Math.cos(restA) * midDist + upNx * (ballR + 3);
        const onY = bottomLeft.pivot.y + Math.sin(restA) * midDist + upNy * (ballR + 3);
        frames.push({
            name: 'on_paddle',
            dt: 1 / 60,
            snap: cloneSnap({
                tickIndex: 4,
                elapsedSeconds: 0.16,
                hud: { score: 1250, highScore: 1250 },
                balls: [{ position: { x: onX, y: onY, z: 0 }, radius: ballR, velocity: { x: 40, y: 20, vz: 0 } }],
            }),
        });

        const actA = bottomLeft.activeAngleRad;
        const rUpNx = Math.sin(actA);
        const rUpNy = -Math.cos(actA);
        const crDist = (bottomLeft.length || 52) * 0.25;
        const crX = bottomLeft.pivot.x + Math.cos(actA) * crDist + rUpNx * (ballR + 4);
        const crY = bottomLeft.pivot.y + Math.sin(actA) * crDist + rUpNy * (ballR + 4);
        const raisedSnap = cloneSnap({
            tickIndex: 5,
            elapsedSeconds: 0.18,
            hud: { score: 2500, highScore: 2500 },
            balls: [{ position: { x: crX, y: crY, z: 0 }, radius: ballR, velocity: { x: 0, y: 0, vz: 0 } }],
        });
        const fIdx = flippers.indexOf(bottomLeft);
        if (fIdx >= 0) {
            raisedSnap.flippers[fIdx].currentAngleRad = bottomLeft.activeAngleRad;
        }
        frames.push({ name: 'raised_paddle', dt: 1 / 60, snap: raisedSnap });
    }

    // 4. bumper_flash (if bumpers exist)
    if ((table.bumpers || []).length > 0) {
        const b0 = table.bumpers[0];
        const s = cloneSnap({
            tickIndex: 6,
            elapsedSeconds: 0.2,
            hud: { score: 2750, highScore: 2750, ballNumber: 2 },
            balls: [
                {
                    position: { x: b0.position.x + b0.radius + ballR + 4, y: b0.position.y + 12, z: 0 },
                    radius: ballR,
                    velocity: { x: 420, y: -520, vz: 0 },
                },
            ],
        });
        s.bumpers[0].flashIntensity = 0.9;
        if (s.lamps.length > 0) {
            s.lamps[Math.min(3, s.lamps.length - 1)].intensity = 1.0;
        }
        frames.push({ name: 'bumper_flash', dt: 1 / 60, snap: s });
    }

    // 5. ramp_elevated (if ramps exist)
    const hasRamps = (table.ramps || []).length > 0;
    if (hasRamps) {
        let bestPt = table.ramps[0].points[0];
        for (const ramp of table.ramps) {
            for (const pt of ramp.points || []) {
                if ((pt.z ?? 0) > (bestPt?.z ?? -1)) {
                    bestPt = pt;
                }
            }
        }
        frames.push({
            name: 'ramp_elevated',
            dt: 1 / 60,
            snap: cloneSnap({
                tickIndex: 7,
                elapsedSeconds: 0.22,
                hud: { score: 3500, highScore: 3500, ballNumber: 2, multiplier: 2 },
                balls: [{ position: { x: bestPt.x, y: bestPt.y, z: bestPt.z ?? 0 }, radius: ballR, velocity: { x: 260, y: 80, vz: 0 } }],
            }),
        });
    }

    // 6. plunger_pull
    if (table.plunger) {
        const pl = table.plunger;
        const s = cloneSnap({
            tickIndex: 8,
            elapsedSeconds: 0.24,
            hud: { score: 3500, highScore: 3500 },
            balls: [
                {
                    position: { x: pl.position.x, y: pl.position.y - (pl.height || 40), z: 0 },
                    radius: ballR,
                    velocity: { x: 0, y: 0, vz: 0 },
                },
            ],
        });
        s.plungers[0].pullRatio = 0.95;
        frames.push({ name: 'plunger_pull', dt: 1 / 60, snap: s });
    }

    // 7. ball_drain
    frames.push({
        name: 'ball_drain',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 9,
            elapsedSeconds: 0.26,
            hud: { score: 3500, highScore: 3500, activeBallCount: 0 },
            balls: [],
        }),
    });

    // 8. tilt_start -> tilt_shake_end -> tilt_post_shake_partial
    frames.push({
        name: 'tilt_start',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 10,
            elapsedSeconds: 0.28,
            hud: { score: 3500, highScore: 3500, tilted: true, tiltWarnings: 3, statusBanner: 'TILT!' },
            balls: [{ position: { x: pfW * 0.45, y: pfH * 0.5, z: 0 }, radius: ballR, velocity: { x: 0, y: 150, vz: 0 } }],
        }),
    });
    frames.push({
        name: 'tilt_shake_end',
        dt: 0.5,
        snap: cloneSnap({
            tickIndex: 11,
            elapsedSeconds: 0.78,
            hud: { score: 3500, highScore: 3500, tilted: true, tiltWarnings: 3, statusBanner: 'TILT!' },
            balls: [{ position: { x: pfW * 0.45 + 6, y: pfH * 0.5 + 10, z: 0 }, radius: ballR, velocity: { x: 0, y: 150, vz: 0 } }],
        }),
    });
    frames.push({
        name: 'tilt_post_shake_partial',
        dt: 1 / 60,
        snap: cloneSnap({
            tickIndex: 12,
            elapsedSeconds: 0.8,
            hud: { score: 3500, highScore: 3500, tilted: true, tiltWarnings: 3, statusBanner: 'TILT!' },
            balls: [{ position: { x: pfW * 0.45 + 12, y: pfH * 0.5 + 20, z: 0 }, radius: ballR, velocity: { x: 0, y: 150, vz: 0 } }],
        }),
    });

    return {
        frames,
        probes: {
            bottomFlippers: [bottomLeft, bottomRight].filter(Boolean),
            inlaneGuides: feedGuides,
            inlaneProbe: inlaneProbeMeta,
            plunger: table.plunger || null,
            hasRamps,
        },
    };
}
