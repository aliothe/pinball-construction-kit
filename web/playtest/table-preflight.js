// Pure zero-DOM preflight static validator for Pinball Construction Kit tables.

function clamp(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

function pointToSegmentDist(px, py, ax, ay, bx, by) {
    const dx = bx - ax;
    const dy = by - ay;
    const lenSq = dx * dx + dy * dy;
    if (lenSq <= 1e-9) {
        return Math.hypot(px - ax, py - ay);
    }
    const t = clamp(((px - ax) * dx + (py - ay) * dy) / lenSq, 0, 1);
    return Math.hypot(px - (ax + dx * t), py - (ay + dy * t));
}

function zSpansOverlap(a0, a1, b0, b1) {
    return a0 < b1 && b0 < a1;
}

function flipperTip(f, angle) {
    const len = f.length || 50;
    return {
        x: f.pivot.x + Math.cos(angle) * len,
        y: f.pivot.y + Math.sin(angle) * len,
    };
}

export function findFlipperFeedGuides(table) {
    const guides = [];
    const flippers = table?.flippers || [];
    for (const wall of table?.walls || []) {
        const pts = wall.polyline || [];
        if (pts.length < 2) {
            continue;
        }
        const count = wall.closed ? pts.length : pts.length - 1;
        for (let i = 0; i < count; i += 1) {
            const a = pts[i];
            const b = pts[(i + 1) % pts.length];
            for (const f of flippers) {
                const rBase = f.baseRadius || 9;
                const dist = Math.hypot(b.x - f.pivot.x, b.y - f.pivot.y);
                if (b.y <= f.pivot.y && dist <= rBase + 4) {
                    const wallZ = (wall.z ?? 0) + (wall.height ?? 28);
                    const flipperZ = (f.z ?? 0) + (f.height ?? 22);
                    guides.push({
                        wallId: wall.id,
                        segmentIndex: i,
                        start: { x: a.x, y: a.y },
                        end: { x: b.x, y: b.y },
                        flipperId: f.id,
                        flipperSide: String(f.side || '').toLowerCase(),
                        wallTopZ: wallZ,
                        flipperTopZ: flipperZ,
                        stepDeltaZ: Math.abs(wallZ - flipperZ),
                    });
                }
            }
        }
    }
    return guides;
}

export function analyzeTablePreflight(table, assets = {}) {
    const errors = [];
    const warnings = [];
    const addIssue = (severity, code, elementId, message, location = undefined) => {
        const issue = location
            ? { code, severity, elementId, message, location }
            : { code, severity, elementId, message };
        if (severity === 'error') {
            errors.push(issue);
        } else {
            warnings.push(issue);
        }
    };

    if (!table || typeof table !== 'object') {
        addIssue('error', 'MISSING_TABLE', 'table', 'Table definition must be an object.');
        return { passed: false, errors, warnings, metrics: {} };
    }

    const pf = table.playfield;
    if (!pf || !(pf.width > 0) || !(pf.height > 0)) {
        addIssue('error', 'INVALID_PLAYFIELD', 'playfield', 'Missing or non-positive playfield dimensions.');
        return { passed: false, errors, warnings, metrics: {} };
    }

    const pfW = pf.width;
    const pfH = pf.height;
    const ballR = pf.ballRadius > 0 ? pf.ballRadius : 10;
    const gravity = pf.gravity > 0 ? pf.gravity : 780;

    if (!table.plunger) {
        addIssue('error', 'MISSING_PLUNGER', 'plunger', 'Table must define a plunger.');
    }
    if (!table.drain?.rect) {
        addIssue('error', 'MISSING_DRAIN', 'drain', 'Table must define a drain zone.');
    }
    const flippers = table.flippers || [];
    if (flippers.length === 0) {
        addIssue('error', 'MISSING_FLIPPERS', 'flippers', 'Table must define at least one flipper.');
    }

    // 1. Duplicate ID integrity across all element collections.
    const seenIds = new Set();
    const idGroups = [
        ['wall', table.walls],
        ['arcWall', table.arcWalls],
        ['oneWayGate', table.oneWayGates],
        ['flipper', table.flippers],
        ['bumper', table.bumpers],
        ['slingshot', table.slingshots],
        ['target', table.targets],
        ['rollover', table.rollovers],
        ['spinner', table.spinners],
        ['saucer', table.saucers],
        ['ramp', table.ramps],
        ['upperPlayfield', table.upperPlayfields],
        ['lamp', table.lamps],
    ];
    for (const [kind, list] of idGroups) {
        for (const item of list || []) {
            if (!item?.id) {
                addIssue('warning', 'MISSING_ID', kind, `Element of type '${kind}' is missing an id.`);
                continue;
            }
            if (seenIds.has(item.id)) {
                addIssue('error', 'DUPLICATE_ID', item.id, `Duplicate element id '${item.id}'.`);
            } else {
                seenIds.add(item.id);
            }
        }
    }

    // Asset integrity if manifest supplied.
    if (assets && assets.images && table.theme?.backgroundAssetKey) {
        const key = table.theme.backgroundAssetKey;
        if (!(key in assets.images)) {
            addIssue('warning', 'MISSING_IMAGE_ASSET', key, `Referenced background asset '${key}' not in manifest.`);
        }
    }
    if (assets && assets.sounds) {
        const soundSources = [
            ...(table.bumpers || []),
            ...(table.slingshots || []),
            ...(table.targets || []),
            ...(table.rollovers || []),
            ...(table.spinners || []),
            ...(table.saucers || []),
            ...(table.ramps || []),
        ];
        for (const el of soundSources) {
            if (el.soundKey && !(el.soundKey in assets.sounds)) {
                addIssue(
                    'warning',
                    'MISSING_SOUND_ASSET',
                    el.id || el.soundKey,
                    `Missing sound asset '${el.soundKey}'.`,
                );
            }
        }
    }

    // 2. Plunger, shooter lane & launch energy.
    if (table.plunger) {
        const pl = table.plunger;
        const lr = pl.laneRect;
        if (!lr || !lr.min || !lr.max) {
            addIssue('error', 'MISSING_LANE_RECT', pl.id || 'plunger', 'Plunger is missing laneRect bounds.');
        } else {
            const laneW = lr.max.x - lr.min.x;
            if (laneW < 2 * ballR + 2) {
                addIssue(
                    'error',
                    'NARROW_SHOOTER_LANE',
                    pl.id || 'plunger',
                    `Shooter lane width ${laneW.toFixed(1)} is narrower than minimum ${2 * ballR + 2}.`,
                    { x: pl.position.x, y: pl.position.y, z: pl.z ?? 0 },
                );
            }
            if (lr.min.x < 0 || lr.min.y < 0 || lr.max.x > pfW || lr.max.y > pfH) {
                addIssue(
                    'error',
                    'LANE_OUT_OF_BOUNDS',
                    pl.id || 'plunger',
                    'Shooter laneRect extends outside playfield bounds.',
                    { x: pl.position.x, y: pl.position.y, z: pl.z ?? 0 },
                );
            }
            if (
                pl.position.x < lr.min.x ||
                pl.position.x > lr.max.x ||
                pl.position.y < lr.min.y ||
                pl.position.y > lr.max.y
            ) {
                addIssue(
                    'error',
                    'PLUNGER_OUTSIDE_LANE',
                    pl.id || 'plunger',
                    'Plunger position lies outside laneRect.',
                    { x: pl.position.x, y: pl.position.y, z: pl.z ?? 0 },
                );
            }
        }
        if (pl.position.x < 0 || pl.position.x > pfW || pl.position.y < 0 || pl.position.y > pfH) {
            addIssue(
                'error',
                'PLUNGER_OUT_OF_BOUNDS',
                pl.id || 'plunger',
                'Plunger position lies outside playfield bounds.',
                { x: pl.position.x, y: pl.position.y, z: pl.z ?? 0 },
            );
        }
        const launchV = pl.maxLaunchSpeed || 0;
        const reachHeight = (launchV * launchV) / (2 * gravity);
        if (reachHeight < pfH * 0.4) {
            addIssue(
                'error',
                'WEAK_PLUNGER_CRITICAL',
                pl.id || 'plunger',
                `Plunger vertical reach (${reachHeight.toFixed(0)}) is < 40% of playfield height (${pfH}).`,
            );
        } else if (reachHeight < pfH * 0.75) {
            addIssue(
                'warning',
                'WEAK_PLUNGER',
                pl.id || 'plunger',
                `Plunger vertical reach (${reachHeight.toFixed(0)}) is < 75% of playfield height (${pfH}).`,
            );
        }
    }

    // 3. Flipper swept bounds, bumper collision, opposing drain gap & inlane guide step-up.
    const bumpers = table.bumpers || [];
    for (const f of flippers) {
        const z0 = f.z ?? 0;
        const z1 = z0 + (f.height ?? 22);
        const rTip = f.tipRadius || 5;
        const rBase = f.baseRadius || 9;
        const aMin = Math.min(f.restAngleRad, f.activeAngleRad);
        const aMax = Math.max(f.restAngleRad, f.activeAngleRad);
        const steps = 8;
        let outOfBounds = false;
        for (let s = 0; s <= steps; s += 1) {
            const ang = aMin + ((aMax - aMin) * s) / steps;
            const tip = flipperTip(f, ang);
            if (
                tip.x - rTip < -1 ||
                tip.x + rTip > pfW + 1 ||
                tip.y - rTip < -1 ||
                tip.y + rTip > pfH + 1 ||
                f.pivot.x - rBase < -1 ||
                f.pivot.x + rBase > pfW + 1 ||
                f.pivot.y - rBase < -1 ||
                f.pivot.y + rBase > pfH + 1
            ) {
                outOfBounds = true;
                break;
            }
        }
        if (outOfBounds) {
            addIssue(
                'error',
                'FLIPPER_OUT_OF_BOUNDS',
                f.id || 'flipper',
                `Flipper '${f.id}' sweeps outside playfield bounds.`,
                { x: f.pivot.x, y: f.pivot.y, z: z0 },
            );
        }

        for (const bmp of bumpers) {
            const bz0 = bmp.z ?? 0;
            const bz1 = bz0 + (bmp.height ?? 26);
            if (!zSpansOverlap(z0, z1, bz0, bz1)) {
                continue;
            }
            const restTip = flipperTip(f, f.restAngleRad);
            const actTip = flipperTip(f, f.activeAngleRad);
            const dMin = Math.min(
                pointToSegmentDist(bmp.position.x, bmp.position.y, f.pivot.x, f.pivot.y, restTip.x, restTip.y),
                pointToSegmentDist(bmp.position.x, bmp.position.y, f.pivot.x, f.pivot.y, actTip.x, actTip.y),
            );
            if (dMin < bmp.radius + Math.max(rBase, rTip)) {
                addIssue(
                    'error',
                    'FLIPPER_BUMPER_OVERLAP',
                    f.id || 'flipper',
                    `Flipper '${f.id}' overlaps bumper '${bmp.id}'.`,
                    { x: f.pivot.x, y: f.pivot.y, z: z0 },
                );
            }
        }
    }

    const leftFlippers = flippers.filter((f) => String(f.side || '').toLowerCase() === 'left');
    const rightFlippers = flippers.filter((f) => String(f.side || '').toLowerCase() === 'right');
    let bottomDrainGap = null;
    if (leftFlippers.length > 0 && rightFlippers.length > 0) {
        const botL = [...leftFlippers].sort((a, b) => b.pivot.y - a.pivot.y)[0];
        const botR = [...rightFlippers].sort((a, b) => b.pivot.y - a.pivot.y)[0];
        const tL = flipperTip(botL, botL.restAngleRad);
        const tR = flipperTip(botR, botR.restAngleRad);
        bottomDrainGap = Math.hypot(tL.x - tR.x, tL.y - tR.y) - (botL.tipRadius || 5) - (botR.tipRadius || 5);
        if (bottomDrainGap < 2 * ballR + 1) {
            addIssue(
                'error',
                'UNDRAINABLE_FLIPPER_GAP',
                `${botL.id}/${botR.id}`,
                `Bottom flipper rest gap (${bottomDrainGap.toFixed(2)}) is narrower than ball clearance (${2 * ballR + 1}).`,
                { x: (tL.x + tR.x) * 0.5, y: (tL.y + tR.y) * 0.5, z: 0 },
            );
        } else if (bottomDrainGap < 2 * ballR + 2) {
            addIssue(
                'warning',
                'TIGHT_FLIPPER_GAP',
                `${botL.id}/${botR.id}`,
                `Bottom flipper rest gap (${bottomDrainGap.toFixed(2)}) is slightly tight (< ${2 * ballR + 2}).`,
                { x: (tL.x + tR.x) * 0.5, y: (tL.y + tR.y) * 0.5, z: 0 },
            );
        }
    }

    const feedGuides = findFlipperFeedGuides(table);
    for (const guide of feedGuides) {
        if (guide.stepDeltaZ > ballR * 0.45) {
            addIssue(
                'warning',
                'INLANE_HEIGHT_MISMATCH',
                guide.wallId,
                `Inlane guide '${guide.wallId}' top Z (${guide.wallTopZ}) differs from flipper '${guide.flipperId}' (${guide.flipperTopZ}) by ${guide.stepDeltaZ}.`,
                { x: guide.end.x, y: guide.end.y, z: guide.wallTopZ },
            );
        }
    }

    // 4. Pairwise bumper pinch-point audit (bumpers vs bumpers, slingshots, targets, walls on overlapping Z).
    const minPinchGap = 2 * ballR + 1;
    for (let i = 0; i < bumpers.length; i += 1) {
        const a = bumpers[i];
        const az0 = a.z ?? 0;
        const az1 = az0 + (a.height ?? 26);

        for (let j = i + 1; j < bumpers.length; j += 1) {
            const b = bumpers[j];
            const bz0 = b.z ?? 0;
            const bz1 = bz0 + (b.height ?? 26);
            if (!zSpansOverlap(az0, az1, bz0, bz1)) {
                continue;
            }
            const gap = Math.hypot(a.position.x - b.position.x, a.position.y - b.position.y) - a.radius - b.radius;
            if (gap > 0.5 && gap < minPinchGap) {
                addIssue(
                    'error',
                    'PINCH_TRAP',
                    `${a.id}/${b.id}`,
                    `Pinch gap (${gap.toFixed(1)}) between bumpers '${a.id}' and '${b.id}' is < ${minPinchGap}.`,
                    { x: (a.position.x + b.position.x) * 0.5, y: (a.position.y + b.position.y) * 0.5, z: az0 },
                );
            }
        }

        for (const sl of table.slingshots || []) {
            const sz0 = sl.z ?? 0;
            const sz1 = sz0 + (sl.height ?? 24);
            if (!zSpansOverlap(az0, az1, sz0, sz1)) {
                continue;
            }
            const edges = [
                [sl.a, sl.b],
                [sl.b, sl.c],
                [sl.c, sl.a],
            ];
            let minD = Infinity;
            for (const [p0, p1] of edges) {
                minD = Math.min(minD, pointToSegmentDist(a.position.x, a.position.y, p0.x, p0.y, p1.x, p1.y));
            }
            const gap = minD - a.radius;
            if (gap > 0.5 && gap < minPinchGap) {
                addIssue(
                    'error',
                    'PINCH_TRAP',
                    `${a.id}/${sl.id}`,
                    `Pinch gap (${gap.toFixed(1)}) between bumper '${a.id}' and slingshot '${sl.id}' is < ${minPinchGap}.`,
                    { x: a.position.x, y: a.position.y, z: az0 },
                );
            }
        }

        for (const tg of table.targets || []) {
            const tz0 = tg.z ?? 0;
            const tz1 = tz0 + (tg.height ?? 24);
            if (!zSpansOverlap(az0, az1, tz0, tz1)) {
                continue;
            }
            const gap =
                pointToSegmentDist(a.position.x, a.position.y, tg.start.x, tg.start.y, tg.end.x, tg.end.y) - a.radius;
            if (gap > 0.5 && gap < minPinchGap) {
                addIssue(
                    'error',
                    'PINCH_TRAP',
                    `${a.id}/${tg.id}`,
                    `Pinch gap (${gap.toFixed(1)}) between bumper '${a.id}' and target '${tg.id}' is < ${minPinchGap}.`,
                    { x: a.position.x, y: a.position.y, z: az0 },
                );
            }
        }

        for (const wall of table.walls || []) {
            const wz0 = wall.z ?? 0;
            const wz1 = wz0 + (wall.height ?? 28);
            if (!zSpansOverlap(az0, az1, wz0, wz1)) {
                continue;
            }
            const pts = wall.polyline || [];
            const count = wall.closed ? pts.length : Math.max(0, pts.length - 1);
            let minD = Infinity;
            for (let k = 0; k < count; k += 1) {
                const p0 = pts[k];
                const p1 = pts[(k + 1) % pts.length];
                minD = Math.min(minD, pointToSegmentDist(a.position.x, a.position.y, p0.x, p0.y, p1.x, p1.y));
            }
            const gap = minD - a.radius;
            if (gap > 0.5 && gap < minPinchGap) {
                addIssue(
                    'error',
                    'PINCH_TRAP',
                    `${a.id}/${wall.id}`,
                    `Pinch gap (${gap.toFixed(1)}) between bumper '${a.id}' and wall '${wall.id}' is < ${minPinchGap}.`,
                    { x: a.position.x, y: a.position.y, z: az0 },
                );
            }
        }
    }

    // 5. Z-elevation, upperPlayfields & ramps.
    const upperPlayfields = table.upperPlayfields || [];
    for (const up of upperPlayfields) {
        const min = up.bounds?.min;
        const max = up.bounds?.max;
        if (!min || !max || min.x < 0 || min.y < 0 || max.x > pfW || max.y > pfH || min.x >= max.x || min.y >= max.y) {
            addIssue(
                'error',
                'UPPER_PLAYFIELD_BOUNDS',
                up.id || 'upperPlayfield',
                `Upper playfield '${up.id}' bounds are invalid or outside playfield.`,
            );
        }
        if ((up.z ?? 0) < 18) {
            addIssue(
                'error',
                'UPPER_PLAYFIELD_LOW_Z',
                up.id || 'upperPlayfield',
                `Upper playfield '${up.id}' z (${up.z}) must be >= 18.`,
            );
        }
    }

    const matchesSurfaceZ = (z) => {
        if (z <= 2) {
            return true;
        }
        return upperPlayfields.some((up) => Math.abs((up.z ?? 0) - z) <= 4);
    };

    for (const ramp of table.ramps || []) {
        const pts = ramp.points || [];
        if ((ramp.width ?? 0) < 2 * ballR + 4) {
            addIssue(
                'error',
                'NARROW_RAMP',
                ramp.id || 'ramp',
                `Ramp '${ramp.id}' width (${ramp.width}) must be >= ${2 * ballR + 4}.`,
            );
        }
        if (pts.length >= 2) {
            const pStart = pts[0];
            const pEnd = pts[pts.length - 1];
            const startZ = pStart.z ?? 0;
            const endZ = pEnd.z ?? 0;
            if (!matchesSurfaceZ(startZ)) {
                addIssue(
                    'error',
                    'RAMP_DISCONNECTED_ENTRY',
                    ramp.id || 'ramp',
                    `Ramp '${ramp.id}' entry Z (${startZ}) floats disconnected above base/upper playfields.`,
                    { x: pStart.x, y: pStart.y, z: startZ },
                );
            }
            if (!matchesSurfaceZ(endZ)) {
                if (endZ > 18) {
                    addIssue(
                        'error',
                        'RAMP_DISCONNECTED_EXIT',
                        ramp.id || 'ramp',
                        `Ramp '${ramp.id}' exit Z (${endZ}) floats too high above base/upper playfields.`,
                        { x: pEnd.x, y: pEnd.y, z: endZ },
                    );
                } else {
                    addIssue(
                        'warning',
                        'RAMP_DROP_EXIT',
                        ramp.id || 'ramp',
                        `Ramp '${ramp.id}' drops out at Z=${endZ} onto the main playfield.`,
                        { x: pEnd.x, y: pEnd.y, z: endZ },
                    );
                }
            }
            for (let i = 0; i + 1 < pts.length; i += 1) {
                const a = pts[i];
                const b = pts[i + 1];
                const dxy = Math.hypot(b.x - a.x, b.y - a.y);
                const dz = Math.abs((b.z ?? 0) - (a.z ?? 0));
                if (dxy > 1e-4) {
                    const slope = dz / dxy;
                    if (slope > 1.5) {
                        addIssue(
                            'error',
                            'RAMP_TOO_STEEP',
                            ramp.id || 'ramp',
                            `Ramp '${ramp.id}' segment ${i} slope (${slope.toFixed(2)}) exceeds 1.5.`,
                            { x: a.x, y: a.y, z: a.z ?? 0 },
                        );
                    } else if (slope > 0.9) {
                        addIssue(
                            'warning',
                            'RAMP_STEEP',
                            ramp.id || 'ramp',
                            `Ramp '${ramp.id}' segment ${i} slope (${slope.toFixed(2)}) exceeds 0.9.`,
                            { x: a.x, y: a.y, z: a.z ?? 0 },
                        );
                    }
                }
            }
        }
    }

    return {
        passed: errors.length === 0,
        errors,
        warnings,
        metrics: {
            playfieldWidth: pfW,
            playfieldHeight: pfH,
            ballRadius: ballR,
            flipperCount: flippers.length,
            bottomDrainGap,
            feedGuideCount: feedGuides.length,
            bumperCount: bumpers.length,
            rampCount: (table.ramps || []).length,
        },
    };
}
