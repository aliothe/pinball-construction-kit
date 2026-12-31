// Zero-dependency 2.5D perspective Canvas 2D renderer for Pinball Construction Kit.

import {
    buildPinballCameraMatrices,
    fitPinballCameraPose,
    projectPointToScreen,
    unprojectRayToPlaneZ,
    vec3,
} from './math3d.js';
import {
    mergeDirtyRects,
    rectFromPoints,
    rectUnion,
    rectsIntersect,
} from './dirty-rects.js';

function createOffscreenCanvas(width, height, assets) {
    let canvas = null;
    if (typeof assets?.createCanvas === 'function') {
        canvas = assets.createCanvas(width, height);
    } else if (typeof document !== 'undefined' && typeof document.createElement === 'function') {
        canvas = document.createElement('canvas');
        canvas.width = width;
        canvas.height = height;
    } else if (typeof OffscreenCanvas !== 'undefined') {
        canvas = new OffscreenCanvas(width, height);
    }
    if (!canvas || typeof canvas.getContext !== 'function') {
        return null;
    }
    if (canvas.width !== width) {
        canvas.width = width;
    }
    if (canvas.height !== height) {
        canvas.height = height;
    }
    const ctx = canvas.getContext('2d');
    if (!ctx) {
        return null;
    }
    return { canvas, ctx };
}

function clamp(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

function parseColor(color) {
    if (!color) {
        return [255, 255, 255, 1];
    }
    if (typeof color === 'string') {
        if (color.startsWith('#') && (color.length === 7 || color.length === 9)) {
            const r = Number.parseInt(color.slice(1, 3), 16);
            const g = Number.parseInt(color.slice(3, 5), 16);
            const b = Number.parseInt(color.slice(5, 7), 16);
            const a = color.length === 9 ? Number.parseInt(color.slice(7, 9), 16) / 255 : 1;
            return [r, g, b, a];
        }
        return [255, 255, 255, 1];
    }
    return [
        color.r ?? 255,
        color.g ?? 255,
        color.b ?? 255,
        (color.a ?? 255) / 255,
    ];
}

function rgbaCss([r, g, b, a], shade = 1, alphaOverride = null) {
    const sr = Math.round(clamp(r * shade, 0, 255));
    const sg = Math.round(clamp(g * shade, 0, 255));
    const sb = Math.round(clamp(b * shade, 0, 255));
    const sa = clamp(alphaOverride != null ? alphaOverride : a, 0, 1);
    return `rgba(${sr}, ${sg}, ${sb}, ${sa})`;
}

function toCssColor(color, alphaOverride = null) {
    if (!color) {
        return alphaOverride == null ? '#ffffff' : `rgba(255, 255, 255, ${alphaOverride})`;
    }
    if (typeof color === 'string' && !color.startsWith('#')) {
        return color;
    }
    return rgbaCss(parseColor(color), 1, alphaOverride);
}

function buildCapsulePerimeter(pivotX, pivotY, angle, len, rBase, rTip, steps = 8) {
    const tipX = pivotX + Math.cos(angle) * len;
    const tipY = pivotY + Math.sin(angle) * len;
    const pts = [];
    for (let i = 0; i <= steps; i += 1) {
        const a = angle - Math.PI * 0.5 + (Math.PI * i) / steps;
        pts.push({ x: tipX + Math.cos(a) * rTip, y: tipY + Math.sin(a) * rTip });
    }
    for (let i = 0; i <= steps; i += 1) {
        const a = angle + Math.PI * 0.5 + (Math.PI * i) / steps;
        pts.push({ x: pivotX + Math.cos(a) * rBase, y: pivotY + Math.sin(a) * rBase });
    }
    return pts;
}

function closestPointOnSegmentXY(px, py, ax, ay, bx, by) {
    const dx = bx - ax;
    const dy = by - ay;
    const lenSq = dx * dx + dy * dy;
    if (lenSq <= 1e-9) {
        return { x: ax, y: ay };
    }
    const t = clamp(((px - ax) * dx + (py - ay) * dy) / lenSq, 0, 1);
    return { x: ax + dx * t, y: ay + dy * t };
}

function closestPointOnTriangleXY(px, py, a, b, c) {
    const d1 = (px - b.x) * (a.y - b.y) - (a.x - b.x) * (py - b.y);
    const d2 = (px - c.x) * (b.y - c.y) - (b.x - c.x) * (py - c.y);
    const d3 = (px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y);
    const hasNeg = d1 < 0 || d2 < 0 || d3 < 0;
    const hasPos = d1 > 0 || d2 > 0 || d3 > 0;
    if (!(hasNeg && hasPos)) {
        return { x: px, y: py };
    }
    const p1 = closestPointOnSegmentXY(px, py, a.x, a.y, b.x, b.y);
    const p2 = closestPointOnSegmentXY(px, py, b.x, b.y, c.x, c.y);
    const p3 = closestPointOnSegmentXY(px, py, c.x, c.y, a.x, a.y);
    const s1 = (px - p1.x) ** 2 + (py - p1.y) ** 2;
    const s2 = (px - p2.x) ** 2 + (py - p2.y) ** 2;
    const s3 = (px - p3.x) ** 2 + (py - p3.y) ** 2;
    if (s1 <= s2 && s1 <= s3) return p1;
    return s2 <= s3 ? p2 : p3;
}

function closestPointOnRectXY(px, py, minX, minY, maxX, maxY) {
    return {
        x: clamp(px, minX, maxX),
        y: clamp(py, minY, maxY),
    };
}

function closestPointOnPolygonXY(px, py, verts) {
    let inside = false;
    for (let i = 0, j = verts.length - 1; i < verts.length; j = i, i += 1) {
        const xi = verts[i].x;
        const yi = verts[i].y;
        const xj = verts[j].x;
        const yj = verts[j].y;
        if ((yi > py) !== (yj > py) && px < ((xj - xi) * (py - yi)) / (yj - yi || 1e-9) + xi) {
            inside = !inside;
        }
    }
    if (inside) {
        return { x: px, y: py };
    }
    let best = verts[0];
    let bestSq = Infinity;
    for (let i = 0; i < verts.length; i += 1) {
        const a = verts[i];
        const b = verts[(i + 1) % verts.length];
        const cand = closestPointOnSegmentXY(px, py, a.x, a.y, b.x, b.y);
        const dSq = (px - cand.x) ** 2 + (py - cand.y) ** 2;
        if (dSq < bestSq) {
            bestSq = dSq;
            best = cand;
        }
    }
    return best;
}

function buildFlipperFeedTrapezoid(a, b, flippers) {
    if (!flippers || flippers.length === 0) {
        return null;
    }
    const dx = b.x - a.x;
    const dy = b.y - a.y;
    const len = Math.hypot(dx, dy);
    if (len <= 1e-6) {
        return null;
    }
    for (const f of flippers) {
        const rBase = f.baseRadius || 9;
        if (b.y <= f.pivot.y && Math.hypot(b.x - f.pivot.x, b.y - f.pivot.y) <= rBase + 4) {
            const tx = dx / len;
            const ty = dy / len;
            let nx = -ty;
            let ny = tx;
            if (ny < 0) {
                nx = -nx;
                ny = -ny;
            }
            const wStart = 6;
            const aOuter = { x: a.x + nx * wStart, y: a.y + ny * wStart };
            const bTop = { x: f.pivot.x - nx * rBase, y: f.pivot.y - ny * rBase };
            const bBot = { x: f.pivot.x + nx * rBase, y: f.pivot.y + ny * rBase };
            return {
                verts: [a, bTop, bBot, aOuter],
                flipper: f,
            };
        }
    }
    return null;
}

function getCabinetHeadMetrics(pfW) {
    const margin = 18;
    const backRimZ = 28;
    const headDepth = 64;
    const headHeight = 195;
    const headOverhang = 14;
    const x0 = -margin - headOverhang;
    const x1 = pfW + margin + headOverhang;
    const yFront = -margin;
    const yBack = -margin - headDepth;
    const zBot = backRimZ;
    const zTop = backRimZ + headHeight;
    const speakerH = Math.round(headHeight * 0.34);
    return {
        x0,
        x1,
        yFront,
        yBack,
        zBot,
        zTop,
        headDepth,
        headHeight,
        headOverhang,
        speakerH,
        bgX0: x0 + 12,
        bgX1: x1 - 12,
        bgZ0: zBot + speakerH + 8,
        bgZ1: zTop - 10,
        dmdX0: x0 + 96,
        dmdX1: x1 - 96,
        dmdZ0: zBot + 10,
        dmdZ1: zBot + speakerH - 8,
    };
}

function applyQuadAffineTransform(ctx, tl, tr, bl, localW, localH) {
    const a = (tr.x - tl.x) / localW;
    const b = (tr.y - tl.y) / localW;
    const c = (bl.x - tl.x) / localH;
    const d = (bl.y - tl.y) / localH;
    if (Math.abs(a * d - b * c) <= 1e-6) {
        return false;
    }
    ctx.transform(a, b, c, d, tl.x, tl.y);
    return true;
}

export class PinballRenderer25D {
    constructor(canvas) {
        if (!canvas) {
            throw new Error('PinballRenderer25D requires a canvas element.');
        }
        this.canvas = canvas;
        this.ctx = canvas.getContext('2d');
        this.table = null;
        this.assets = { images: {} };
        this.imageCache = new Map();
        this.dpr = 1;
        this.cssWidth = 400;
        this.cssHeight = 800;
        this.shakeTimer = 0;
        this.shakeDuration = 0.22;
        this.shakeIntensity = 0;
        this.lastTiltWarnings = 0;
        this.lastTilted = false;
        this.cameraMode = 'cabinet';
        this.userAdjustedCamera = false;
        this.staticCanvas = null;
        this.staticCtx = null;
        this.staticDirty = true;
        this.wasShaking = false;
        this.prevFrame = null;
        this.renderStats = {
            fullRedraws: 0,
            partialRedraws: 0,
            skippedFrames: 0,
            staticBakes: 0,
            lastDirtyRectCount: 0,
            lastDirtyAreaRatio: 0,
        };
        this.pose = {
            mode: 'cabinet',
            pitchDeg: 48,
            yawDeg: 0,
            distance: 920,
            targetX: 200,
            targetY: 416,
            targetZ: 0,
            fovDeg: 42,
        };
        this.resize();
    }

    setTable(tableDef, assets = {}) {
        this.table = tableDef || null;
        this.assets = assets || { images: {} };
        this.imageCache.clear();
        this.lastTiltWarnings = 0;
        this.lastTilted = false;
        this.shakeTimer = 0;
        this.wasShaking = false;
        this.staticDirty = true;
        this.prevFrame = null;
        this.resetCamera();
    }

    getRenderStats() {
        return { ...this.renderStats };
    }

    setCameraMode(mode) {
        if (mode !== 'cabinet' && mode !== 'inspect' && mode !== 'topdown') {
            return;
        }
        this.cameraMode = mode;
        this.resetCamera();
    }

    getCameraMode() {
        return this.cameraMode;
    }

    applyCameraPose(partialPose = {}) {
        const next = { ...this.pose, ...partialPose, mode: this.cameraMode };
        next.pitchDeg = clamp(Number.isFinite(next.pitchDeg) ? next.pitchDeg : 48, 0, 62);
        next.yawDeg = clamp(Number.isFinite(next.yawDeg) ? next.yawDeg : 0, -40, 40);
        next.distance = clamp(Number.isFinite(next.distance) ? next.distance : 920, 420, 1800);
        next.fovDeg = clamp(Number.isFinite(next.fovDeg) ? next.fovDeg : 42, 24, 65);
        next.targetX = Number.isFinite(next.targetX) ? next.targetX : 200;
        next.targetY = Number.isFinite(next.targetY) ? next.targetY : 400;
        next.targetZ = Number.isFinite(next.targetZ) ? next.targetZ : 0;
        this.pose = next;
        this.staticDirty = true;
        this.prevFrame = null;
    }

    setCameraPose(partialPose = {}) {
        this.userAdjustedCamera = true;
        this.applyCameraPose(partialPose);
    }

    getCameraPose() {
        return { ...this.pose, mode: this.cameraMode };
    }

    getPresetBasePose() {
        const pf = this.table?.playfield || { width: 400, height: 800 };
        const pfW = pf.width || 400;
        const pfH = pf.height || 800;
        const defCam = pf.defaultCamera || {};

        if (this.cameraMode === 'topdown') {
            return {
                pitchDeg: 0,
                yawDeg: 0,
                distance: 1140,
                targetX: pfW * 0.5,
                targetY: pfH * 0.5,
                targetZ: 0,
                fovDeg: 40,
            };
        }

        if (this.cameraMode === 'inspect') {
            return {
                pitchDeg: 52,
                yawDeg: -18,
                distance: 880,
                targetX: pfW * 0.5,
                targetY: pfH * 0.44,
                targetZ: 36,
                fovDeg: 44,
            };
        }

        return {
            pitchDeg: defCam.pitchDeg ?? 48,
            yawDeg: defCam.yawDeg ?? 0,
            distance: defCam.distance ?? 920,
            targetX: pfW * 0.5,
            targetY: pfH * 0.44,
            targetZ: 28,
            fovDeg: defCam.fovDeg ?? 42,
        };
    }

    fitCameraToViewport() {
        const pf = this.table?.playfield || { width: 400, height: 800 };
        const pfW = Math.max(1, pf.width || 400);
        const pfH = Math.max(1, pf.height || 800);
        const pfDepth = Math.max(8, pf.playfieldDepth || 32);
        const basePose = this.getPresetBasePose();
        const fitted = fitPinballCameraPose(
            basePose,
            {
                width: pfW,
                height: pfH,
                depth: pfDepth,
                cabinetMargin: 18,
                backRimZ: 28,
                frontLipZ: 6,
                topZ: 48,
                headHeight: 195,
                headDepth: 64,
                headOverhang: 14,
            },
            this.cssWidth,
            this.cssHeight,
            0.05,
        );
        this.applyCameraPose(fitted);
    }

    resetCamera() {
        this.userAdjustedCamera = false;
        this.fitCameraToViewport();
    }

    screenToPlayfield(clientX, clientY, targetZ = 0) {
        const rect = this.canvas.getBoundingClientRect();
        const width = rect.width || this.cssWidth;
        const height = rect.height || this.cssHeight;
        if (width <= 0 || height <= 0) {
            return null;
        }
        const ndcX = ((clientX - rect.left) / width) * 2 - 1;
        const ndcY = 1 - ((clientY - rect.top) / height) * 2;
        const cam = buildPinballCameraMatrices(this.pose, width, height);
        return unprojectRayToPlaneZ(ndcX, ndcY, cam.invViewProj, targetZ);
    }

    triggerShake(intensity = 5, duration = 0.2) {
        this.shakeIntensity = Math.max(this.shakeIntensity, intensity);
        this.shakeDuration = Math.max(0.05, duration);
        this.shakeTimer = this.shakeDuration;
    }

    resize() {
        const rect = this.canvas.getBoundingClientRect();
        const width = Math.max(1, Math.round(rect.width || this.canvas.clientWidth || 400));
        const height = Math.max(1, Math.round(rect.height || this.canvas.clientHeight || 800));
        const nativeDpr = typeof window !== 'undefined' ? (window.devicePixelRatio || 1) : 1;
        const dpr = Math.min(Math.max(nativeDpr, 2), 3);
        const targetW = Math.round(width * dpr);
        const targetH = Math.round(height * dpr);
        const sizeChanged =
            width !== this.cssWidth ||
            height !== this.cssHeight ||
            dpr !== this.dpr ||
            this.canvas.width !== targetW ||
            this.canvas.height !== targetH;
        if (this.canvas.width !== targetW || this.canvas.height !== targetH) {
            this.canvas.width = targetW;
            this.canvas.height = targetH;
        }
        this.cssWidth = width;
        this.cssHeight = height;
        this.dpr = dpr;
        if (sizeChanged) {
            this.staticDirty = true;
            this.prevFrame = null;
            if (this.table && !this.userAdjustedCamera) {
                this.fitCameraToViewport();
            }
        }
    }

    resolveImage(key) {
        if (!key || !this.assets || !this.assets.images) {
            return null;
        }
        const entry = this.assets.images[key];
        if (!entry) {
            return null;
        }
        if (typeof entry !== 'string') {
            return entry;
        }
        if (this.imageCache.has(key)) {
            const cached = this.imageCache.get(key);
            return cached.complete && cached.naturalWidth > 0 ? cached : null;
        }
        if (typeof Image === 'undefined') {
            return null;
        }
        const img = new Image();
        img.onload = () => {
            this.staticDirty = true;
        };
        img.src = entry;
        this.imageCache.set(key, img);
        return img.complete && img.naturalWidth > 0 ? img : null;
    }

    ensureStaticCache() {
        const targetW = Math.max(1, this.canvas.width);
        const targetH = Math.max(1, this.canvas.height);
        if (!this.staticCanvas || this.staticCanvas.width !== targetW || this.staticCanvas.height !== targetH) {
            const off = createOffscreenCanvas(targetW, targetH, this.assets);
            if (!off) {
                this.staticCanvas = null;
                this.staticCtx = null;
                return false;
            }
            this.staticCanvas = off.canvas;
            this.staticCtx = off.ctx;
            this.staticDirty = true;
        }
        return Boolean(this.staticCanvas && this.staticCtx);
    }

    bakeStaticLayer(table, pfW, pfH, pfDepth, proj, cam) {
        if (!this.ensureStaticCache()) {
            return false;
        }
        const sCtx = this.staticCtx;
        sCtx.save();
        sCtx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
        sCtx.imageSmoothingEnabled = true;
        sCtx.imageSmoothingQuality = 'high';
        sCtx.lineJoin = 'round';
        sCtx.lineCap = 'round';

        const bgGrad = sCtx.createLinearGradient(0, 0, 0, this.cssHeight);
        bgGrad.addColorStop(0, '#070a14');
        bgGrad.addColorStop(1, '#04060d');
        sCtx.fillStyle = bgGrad;
        sCtx.fillRect(0, 0, this.cssWidth, this.cssHeight);

        this.drawCabinetBack(sCtx, table, pfW, pfH, pfDepth, proj, cam);
        this.drawCabinetHeadStatic(sCtx, table, pfW, proj, cam);
        this.drawPlayfieldFloor(sCtx, table, pfW, pfH, proj);
        this.drawCabinetFront(sCtx, table, pfW, pfH, pfDepth, proj, cam);
        this.drawStaticLower3D(sCtx, table, proj, cam);
        sCtx.restore();

        this.staticDirty = false;
        this.renderStats.staticBakes += 1;
        return true;
    }

    render(snapshot, dt = 1 / 60) {
        const ctx = this.ctx;
        if (!ctx) {
            return;
        }
        this.resize();

        const hud = snapshot?.hud;
        if (hud) {
            if (hud.tiltWarnings > this.lastTiltWarnings) {
                this.triggerShake(6, 0.24);
            }
            if (hud.tilted && !this.lastTilted) {
                this.triggerShake(11, 0.35);
            }
            this.lastTiltWarnings = hud.tiltWarnings;
            this.lastTilted = hud.tilted;
        }

        if (this.shakeTimer > 0) {
            this.shakeTimer = Math.max(0, this.shakeTimer - Math.max(0, dt));
            if (this.shakeTimer === 0) {
                this.shakeIntensity = 0;
            }
        }

        const table = this.table;
        if (!table || !table.playfield) {
            ctx.save();
            ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
            ctx.imageSmoothingEnabled = true;
            ctx.imageSmoothingQuality = 'high';
            ctx.lineJoin = 'round';
            ctx.lineCap = 'round';
            const bgGrad = ctx.createLinearGradient(0, 0, 0, this.cssHeight);
            bgGrad.addColorStop(0, '#070a14');
            bgGrad.addColorStop(1, '#04060d');
            ctx.fillStyle = bgGrad;
            ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
            ctx.fillStyle = '#9aa8c7';
            ctx.font = '600 16px system-ui, sans-serif';
            ctx.textAlign = 'center';
            ctx.fillText('No table loaded', this.cssWidth * 0.5, this.cssHeight * 0.5);
            ctx.restore();
            return;
        }

        const cam = buildPinballCameraMatrices(this.pose, this.cssWidth, this.cssHeight);
        const proj = (x, y, z = 0) => projectPointToScreen(vec3(x, y, z), cam.viewProj, this.cssWidth, this.cssHeight);
        const pfW = Math.max(1, table.playfield.width);
        const pfH = Math.max(1, table.playfield.height);
        const pfDepth = Math.max(8, table.playfield.playfieldDepth || 32);

        const isShaking = this.shakeTimer > 0 && this.shakeIntensity > 0;
        const tilted = Boolean(hud?.tilted);
        const dyn = this.buildDynamicFrame(table, snapshot, proj, cam);

        // Ensure static cache is baked when dirty before checking partial-redraw capability.
        const didRebake = this.staticDirty || !this.staticCanvas;
        let cacheReady = Boolean(this.staticCanvas && !this.staticDirty);
        if (didRebake) {
            cacheReady = this.bakeStaticLayer(table, pfW, pfH, pfDepth, proj, cam);
        }

        const tiltedChanged = !this.prevFrame || this.prevFrame.tilted !== tilted;
        const forceFullRedraw = !cacheReady || didRebake || !this.prevFrame || isShaking || this.wasShaking || tiltedChanged;

        let dirtyRects = [];
        if (!forceFullRedraw) {
            const prevMap = this.prevFrame.entriesMap;
            for (const [key, curr] of dyn.entriesMap.entries()) {
                const prev = prevMap.get(key);
                if (!prev) {
                    if (curr.bounds) dirtyRects.push(curr.bounds);
                } else if (prev.sig !== curr.sig) {
                    if (prev.bounds) dirtyRects.push(prev.bounds);
                    if (curr.bounds) dirtyRects.push(curr.bounds);
                }
            }
            for (const [key, prev] of prevMap.entries()) {
                if (!dyn.entriesMap.has(key) && prev.bounds) {
                    dirtyRects.push(prev.bounds);
                }
            }

            if (dirtyRects.length === 0) {
                this.renderStats.skippedFrames += 1;
                this.renderStats.lastDirtyRectCount = 0;
                this.renderStats.lastDirtyAreaRatio = 0;
                this.wasShaking = false;
                return;
            }
        }

        const merged = forceFullRedraw
            ? { fullRedraw: true, rects: [{ x: 0, y: 0, w: this.cssWidth, h: this.cssHeight }], areaRatio: 1 }
            : mergeDirtyRects(dirtyRects, {
                  maxRects: 12,
                  mergeGap: 8,
                  viewportWidth: this.cssWidth,
                  viewportHeight: this.cssHeight,
                  dpr: this.dpr,
                  fullRedrawThreshold: 0.65,
              });

        if (!merged.fullRedraw && merged.rects.length === 0) {
            this.renderStats.skippedFrames += 1;
            this.renderStats.lastDirtyRectCount = 0;
            this.renderStats.lastDirtyAreaRatio = 0;
            this.prevFrame = { tilted, entriesMap: dyn.entriesMap };
            this.wasShaking = isShaking;
            return;
        }

        const elevatedItems = this.buildElevatedItems(table, proj, cam);

        const drawFrameLayers = (targetCtx, filterRect) => {
            const overlaps = (item) => !filterRect || !item.bounds || rectsIntersect(item.bounds, filterRect);

            if (dyn.dmdItem && overlaps(dyn.dmdItem)) {
                dyn.dmdItem.draw(targetCtx);
            }
            for (const item of dyn.flushItems) {
                if (overlaps(item)) item.draw(targetCtx);
            }
            for (const item of dyn.groundShadowItems) {
                if (overlaps(item)) item.draw(targetCtx);
            }
            for (const item of dyn.lower3dCombined) {
                if (overlaps(item)) item.draw(targetCtx);
            }
            for (const item of elevatedItems) {
                if (overlaps(item)) item.draw(targetCtx);
            }
            for (const item of dyn.elevatedShadowItems) {
                if (overlaps(item)) item.draw(targetCtx);
            }
            for (const item of dyn.elevatedBallItems) {
                if (overlaps(item)) item.draw(targetCtx);
            }
            if (dyn.bloomItems.length > 0) {
                targetCtx.save();
                targetCtx.globalCompositeOperation = 'lighter';
                for (const item of dyn.bloomItems) {
                    if (overlaps(item)) item.draw(targetCtx);
                }
                targetCtx.restore();
            }
        };

        if (merged.fullRedraw) {
            let shakeX = 0;
            let shakeY = 0;
            if (isShaking) {
                const decay = this.shakeTimer / this.shakeDuration;
                const elapsed = snapshot?.elapsedSeconds || 0;
                shakeX = Math.sin(elapsed * 95) * this.shakeIntensity * decay;
                shakeY = Math.cos(elapsed * 123) * this.shakeIntensity * decay;
            }

            ctx.save();
            ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
            ctx.imageSmoothingEnabled = true;
            ctx.imageSmoothingQuality = 'high';
            ctx.lineJoin = 'round';
            ctx.lineCap = 'round';

            if (cacheReady) {
                if (shakeX !== 0 || shakeY !== 0) {
                    const bgGrad = ctx.createLinearGradient(0, 0, 0, this.cssHeight);
                    bgGrad.addColorStop(0, '#070a14');
                    bgGrad.addColorStop(1, '#04060d');
                    ctx.fillStyle = bgGrad;
                    ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
                }
                ctx.drawImage(
                    this.staticCanvas,
                    0,
                    0,
                    this.staticCanvas.width,
                    this.staticCanvas.height,
                    shakeX,
                    shakeY,
                    this.cssWidth,
                    this.cssHeight,
                );
                ctx.translate(shakeX, shakeY);
            } else {
                const bgGrad = ctx.createLinearGradient(0, 0, 0, this.cssHeight);
                bgGrad.addColorStop(0, '#070a14');
                bgGrad.addColorStop(1, '#04060d');
                ctx.fillStyle = bgGrad;
                ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
                ctx.translate(shakeX, shakeY);
                this.drawCabinetBack(ctx, table, pfW, pfH, pfDepth, proj, cam);
                this.drawCabinetHeadStatic(ctx, table, pfW, proj, cam);
                this.drawPlayfieldFloor(ctx, table, pfW, pfH, proj);
                this.drawCabinetFront(ctx, table, pfW, pfH, pfDepth, proj, cam);
                this.drawStaticLower3D(ctx, table, proj, cam);
            }

            drawFrameLayers(ctx, null);

            if (tilted) {
                ctx.fillStyle = 'rgba(220, 38, 38, 0.16)';
                ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
            }
            ctx.restore();

            this.renderStats.fullRedraws += 1;
            this.renderStats.lastDirtyRectCount = 1;
            this.renderStats.lastDirtyAreaRatio = 1;
        } else {
            for (const r of merged.rects) {
                ctx.save();
                ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
                ctx.imageSmoothingEnabled = true;
                ctx.imageSmoothingQuality = 'high';
                ctx.lineJoin = 'round';
                ctx.lineCap = 'round';
                ctx.beginPath();
                ctx.rect(r.x, r.y, r.w, r.h);
                ctx.clip();

                const sx = Math.round(r.x * this.dpr);
                const sy = Math.round(r.y * this.dpr);
                const sw = Math.round(r.w * this.dpr);
                const sh = Math.round(r.h * this.dpr);
                ctx.drawImage(this.staticCanvas, sx, sy, sw, sh, r.x, r.y, r.w, r.h);

                drawFrameLayers(ctx, r);

                if (tilted) {
                    ctx.fillStyle = 'rgba(220, 38, 38, 0.16)';
                    ctx.fillRect(r.x, r.y, r.w, r.h);
                }
                ctx.restore();
            }

            this.renderStats.partialRedraws += 1;
            this.renderStats.lastDirtyRectCount = merged.rects.length;
            this.renderStats.lastDirtyAreaRatio = merged.areaRatio;
        }

        this.prevFrame = { tilted, entriesMap: dyn.entriesMap };
        this.wasShaking = isShaking;
    }

    drawPoly(ctx, pts, fillStyle, strokeStyle = null, lineWidth = 1, seamStroke = false) {
        if (pts.length < 3 || pts.some((p) => !p.visible)) {
            return;
        }
        ctx.beginPath();
        ctx.moveTo(pts[0].x, pts[0].y);
        for (let i = 1; i < pts.length; i += 1) {
            ctx.lineTo(pts[i].x, pts[i].y);
        }
        ctx.closePath();
        if (fillStyle) {
            ctx.fillStyle = fillStyle;
            ctx.fill();
            if (seamStroke) {
                ctx.lineWidth = 0.75;
                ctx.lineJoin = 'round';
                ctx.strokeStyle = fillStyle;
                ctx.stroke();
            }
        }
        if (strokeStyle) {
            ctx.lineWidth = lineWidth;
            ctx.lineJoin = 'round';
            ctx.strokeStyle = strokeStyle;
            ctx.stroke();
        }
    }

    drawExtrudedEdge(ctx, x0, y0, x1, y1, z0, z1, sideFill, topStroke, lineWidth = 2) {
        const b0 = this._proj(x0, y0, z0);
        const b1 = this._proj(x1, y1, z0);
        const t1 = this._proj(x1, y1, z1);
        const t0 = this._proj(x0, y0, z1);
        if (!b0.visible || !b1.visible || !t1.visible || !t0.visible) {
            return;
        }
        this.drawPoly(ctx, [b0, b1, t1, t0], sideFill, null, 0);
        if (topStroke) {
            ctx.beginPath();
            ctx.moveTo(t0.x, t0.y);
            ctx.lineTo(t1.x, t1.y);
            ctx.lineWidth = lineWidth;
            ctx.lineCap = 'round';
            ctx.strokeStyle = topStroke;
            ctx.stroke();
        }
    }

    drawSlopedRail(ctx, p0, p1, wallH, railSide, railRim, proj) {
        this.drawPoly(
            ctx,
            [
                proj(p0.x, p0.y, p0.z),
                proj(p1.x, p1.y, p1.z),
                proj(p1.x, p1.y, p1.z + wallH),
                proj(p0.x, p0.y, p0.z + wallH),
            ],
            railSide,
            null,
            0,
        );
        const top0 = proj(p0.x, p0.y, p0.z + wallH);
        const top1 = proj(p1.x, p1.y, p1.z + wallH);
        if (top0.visible && top1.visible) {
            ctx.beginPath();
            ctx.moveTo(top0.x, top0.y);
            ctx.lineTo(top1.x, top1.y);
            ctx.lineWidth = 2.2;
            ctx.lineCap = 'round';
            ctx.strokeStyle = railRim;
            ctx.stroke();
        }
    }

    drawCabinetBack(ctx, table, pfW, pfH, pfDepth, proj, cam) {
        this._proj = proj;
        const margin = 18;
        const backRimZ = 28;
        const frontLipZ = 6;
        const botZ = -pfDepth;
        const wallBorder = 'rgba(148, 163, 184, 0.16)';
        const railBorder = 'rgba(203, 213, 225, 0.22)';

        // Back outer cabinet wall (always behind playfield floor).
        this.drawPoly(
            ctx,
            [
                proj(-margin, -margin, botZ),
                proj(pfW + margin, -margin, botZ),
                proj(pfW + margin, -margin, backRimZ),
                proj(-margin, -margin, backRimZ),
            ],
            '#111827',
            wallBorder,
            1.35,
            true,
        );

        // Far-side outer box walls that sit behind the playfield floor.
        if (cam.eye.x >= 0) {
            this.drawPoly(
                ctx,
                [
                    proj(-margin, -margin, botZ),
                    proj(-margin, pfH + margin, botZ),
                    proj(-margin, pfH + margin, frontLipZ),
                    proj(-margin, -margin, backRimZ),
                ],
                '#172033',
                wallBorder,
                1.35,
                true,
            );
        }
        if (cam.eye.x <= pfW) {
            this.drawPoly(
                ctx,
                [
                    proj(pfW + margin, -margin, botZ),
                    proj(pfW + margin, pfH + margin, botZ),
                    proj(pfW + margin, pfH + margin, frontLipZ),
                    proj(pfW + margin, -margin, backRimZ),
                ],
                '#172033',
                wallBorder,
                1.35,
                true,
            );
        }

        // Top cabinet rail bezel and recessed inner back wall.
        this.drawPoly(
            ctx,
            [
                proj(-margin, -margin, backRimZ),
                proj(pfW + margin, -margin, backRimZ),
                proj(pfW, 0, backRimZ),
                proj(0, 0, backRimZ),
            ],
            '#1f2937',
            railBorder,
            1.35,
            true,
        );
        const innerColor = rgbaCss(parseColor(table.theme?.railColor || '#B4C8E1'), 0.26, 0.9);
        const innerRim = rgbaCss(parseColor(table.theme?.railColor || '#B4C8E1'), 0.95, 0.5);
        this.drawExtrudedEdge(ctx, 0, 0, pfW, 0, 0, backRimZ, innerColor, innerRim, 1.5);
    }

    drawCabinetFront(ctx, table, pfW, pfH, pfDepth, proj, cam) {
        this._proj = proj;
        const margin = 18;
        const backRimZ = 28;
        const frontLipZ = 6;
        const botZ = -pfDepth;
        const wallBorder = 'rgba(148, 163, 184, 0.16)';
        const railBorder = 'rgba(203, 213, 225, 0.22)';
        const innerColor = rgbaCss(parseColor(table.theme?.railColor || '#B4C8E1'), 0.26, 0.9);
        const innerRim = rgbaCss(parseColor(table.theme?.railColor || '#B4C8E1'), 0.95, 0.5);

        // Near-side outer cabinet walls when orbited past playfield side edges.
        if (cam.eye.x < 0) {
            this.drawPoly(
                ctx,
                [
                    proj(-margin, -margin, botZ),
                    proj(-margin, pfH + margin, botZ),
                    proj(-margin, pfH + margin, frontLipZ),
                    proj(-margin, -margin, backRimZ),
                ],
                '#172033',
                wallBorder,
                1.35,
                true,
            );
        }
        if (cam.eye.x > pfW) {
            this.drawPoly(
                ctx,
                [
                    proj(pfW + margin, -margin, botZ),
                    proj(pfW + margin, pfH + margin, botZ),
                    proj(pfW + margin, pfH + margin, frontLipZ),
                    proj(pfW + margin, -margin, backRimZ),
                ],
                '#172033',
                wallBorder,
                1.35,
                true,
            );
        }

        // Sloped inner side walls (tapered from backRimZ at y=0 to frontLipZ at y=pfH).
        if (cam.eye.x > 0) {
            this.drawPoly(
                ctx,
                [
                    proj(0, 0, 0),
                    proj(0, pfH, 0),
                    proj(0, pfH, frontLipZ),
                    proj(0, 0, backRimZ),
                ],
                innerColor,
                null,
                0,
                true,
            );
            const t0 = proj(0, 0, backRimZ);
            const t1 = proj(0, pfH, frontLipZ);
            if (t0.visible && t1.visible) {
                ctx.beginPath();
                ctx.moveTo(t0.x, t0.y);
                ctx.lineTo(t1.x, t1.y);
                ctx.lineWidth = 1.5;
                ctx.strokeStyle = innerRim;
                ctx.stroke();
            }
        }
        if (cam.eye.x < pfW) {
            this.drawPoly(
                ctx,
                [
                    proj(pfW, 0, 0),
                    proj(pfW, pfH, 0),
                    proj(pfW, pfH, frontLipZ),
                    proj(pfW, 0, backRimZ),
                ],
                innerColor,
                null,
                0,
                true,
            );
            const t0 = proj(pfW, 0, backRimZ);
            const t1 = proj(pfW, pfH, frontLipZ);
            if (t0.visible && t1.visible) {
                ctx.beginPath();
                ctx.moveTo(t0.x, t0.y);
                ctx.lineTo(t1.x, t1.y);
                ctx.lineWidth = 1.5;
                ctx.strokeStyle = innerRim;
                ctx.stroke();
            }
        }

        // Low front apron riser (z = 0..6, below flippers and drain).
        this.drawExtrudedEdge(ctx, 0, pfH, pfW, pfH, 0, frontLipZ, innerColor, innerRim, 1.5);

        // Front outer cabinet wall.
        this.drawPoly(
            ctx,
            [
                proj(-margin, pfH + margin, botZ),
                proj(pfW + margin, pfH + margin, botZ),
                proj(pfW + margin, pfH + margin, frontLipZ),
                proj(-margin, pfH + margin, frontLipZ),
            ],
            '#1e293b',
            wallBorder,
            1.35,
            true,
        );

        // Side & low front cabinet bezels drawn above the floor plane.
        this.drawPoly(
            ctx,
            [
                proj(-margin, -margin, backRimZ),
                proj(0, 0, backRimZ),
                proj(0, pfH, frontLipZ),
                proj(-margin, pfH + margin, frontLipZ),
            ],
            '#243044',
            railBorder,
            1.35,
            true,
        );
        this.drawPoly(
            ctx,
            [
                proj(pfW + margin, -margin, backRimZ),
                proj(pfW + margin, pfH + margin, frontLipZ),
                proj(pfW, pfH, frontLipZ),
                proj(pfW, 0, backRimZ),
            ],
            '#243044',
            railBorder,
            1.35,
            true,
        );
        this.drawPoly(
            ctx,
            [
                proj(0, pfH, frontLipZ),
                proj(pfW, pfH, frontLipZ),
                proj(pfW + margin, pfH + margin, frontLipZ),
                proj(-margin, pfH + margin, frontLipZ),
            ],
            '#2a374f',
            railBorder,
            1.35,
            true,
        );
    }

    drawCabinetHeadStatic(ctx, table, pfW, proj, cam) {
        if ((this.pose.pitchDeg ?? 48) < 12) {
            return;
        }
        const m = getCabinetHeadMetrics(pfW);
        const wallBorder = 'rgba(148, 163, 184, 0.2)';
        const railBorder = 'rgba(203, 213, 225, 0.26)';
        const theme = table.theme || {};
        const bgRgba = parseColor(theme.backgroundColor || '#0E1220');
        const primaryRgba = parseColor(theme.primaryColor || '#EB4B69');
        const accentRgba = parseColor(theme.accentColor || '#FFCD41');

        // Side outer walls when orbited past head side edges.
        if (cam.eye.x < m.x0) {
            this.drawPoly(
                ctx,
                [
                    proj(m.x0, m.yBack, m.zBot),
                    proj(m.x0, m.yFront, m.zBot),
                    proj(m.x0, m.yFront, m.zTop),
                    proj(m.x0, m.yBack, m.zTop),
                ],
                '#131c2e',
                wallBorder,
                1.25,
                true,
            );
        }
        if (cam.eye.x > m.x1) {
            this.drawPoly(
                ctx,
                [
                    proj(m.x1, m.yFront, m.zBot),
                    proj(m.x1, m.yBack, m.zBot),
                    proj(m.x1, m.yBack, m.zTop),
                    proj(m.x1, m.yFront, m.zTop),
                ],
                '#131c2e',
                wallBorder,
                1.25,
                true,
            );
        }

        // Top cap of head.
        this.drawPoly(
            ctx,
            [
                proj(m.x0, m.yBack, m.zTop),
                proj(m.x1, m.yBack, m.zTop),
                proj(m.x1, m.yFront, m.zTop),
                proj(m.x0, m.yFront, m.zTop),
            ],
            '#1e293b',
            railBorder,
            1.25,
            true,
        );

        // Front housing face.
        this.drawPoly(
            ctx,
            [
                proj(m.x0, m.yFront, m.zBot),
                proj(m.x1, m.yFront, m.zBot),
                proj(m.x1, m.yFront, m.zTop),
                proj(m.x0, m.yFront, m.zTop),
            ],
            '#182235',
            railBorder,
            1.4,
            true,
        );

        // Upper backglass artwork & title panel.
        const bgTL = proj(m.bgX0, m.yFront + 0.2, m.bgZ1);
        const bgTR = proj(m.bgX1, m.yFront + 0.2, m.bgZ1);
        const bgBR = proj(m.bgX1, m.yFront + 0.2, m.bgZ0);
        const bgBL = proj(m.bgX0, m.yFront + 0.2, m.bgZ0);
        if (bgTL.visible && bgTR.visible && bgBR.visible && bgBL.visible) {
            const bgGrad = ctx.createLinearGradient(bgTL.x, bgTL.y, bgBR.x, bgBR.y);
            bgGrad.addColorStop(0, rgbaCss(bgRgba, 1.35, 1));
            bgGrad.addColorStop(0.5, rgbaCss(primaryRgba, 0.72, 1));
            bgGrad.addColorStop(1, rgbaCss(bgRgba, 1.15, 1));
            ctx.beginPath();
            ctx.moveTo(bgTL.x, bgTL.y);
            ctx.lineTo(bgTR.x, bgTR.y);
            ctx.lineTo(bgBR.x, bgBR.y);
            ctx.lineTo(bgBL.x, bgBL.y);
            ctx.closePath();
            ctx.fillStyle = bgGrad;
            ctx.fill();
            ctx.lineWidth = 1.6;
            ctx.strokeStyle = rgbaCss(accentRgba, 1.05, 0.72);
            ctx.stroke();

            const localW = 440;
            const localH = 108;
            ctx.save();
            if (applyQuadAffineTransform(ctx, bgTL, bgTR, bgBL, localW, localH)) {
                // Arcade sunburst rays & horizon grid strictly inside panel bounds.
                ctx.strokeStyle = rgbaCss(accentRgba, 1.1, 0.16);
                ctx.lineWidth = 1.2;
                ctx.beginPath();
                const cx = localW * 0.5;
                const hy = localH - 8;
                for (let r = -3; r <= 3; r += 1) {
                    ctx.moveTo(cx, hy);
                    ctx.lineTo(clamp(cx + r * 72, 6, localW - 6), 6);
                }
                for (let y = 18; y <= localH - 12; y += 18) {
                    ctx.moveTo(6, y);
                    ctx.lineTo(localW - 6, y);
                }
                ctx.stroke();

                // Crisp table title centered on backglass.
                const title = (table.name || 'PINBALL').toUpperCase();
                let fontSize = 28;
                ctx.font = `900 ${fontSize}px system-ui, sans-serif`;
                while (fontSize > 14 && ctx.measureText(title).width > localW - 32) {
                    fontSize -= 2;
                    ctx.font = `900 ${fontSize}px system-ui, sans-serif`;
                }
                ctx.textAlign = 'center';
                ctx.textBaseline = 'middle';
                ctx.fillStyle = 'rgba(0, 0, 0, 0.55)';
                ctx.fillText(title, cx + 2, localH * 0.44 + 2);
                ctx.lineWidth = 3;
                ctx.strokeStyle = rgbaCss(primaryRgba, 1.15, 0.85);
                ctx.strokeText(title, cx, localH * 0.44);
                ctx.fillStyle = '#ffffff';
                ctx.fillText(title, cx, localH * 0.44);

                const subtitle = `${(table.author || 'PCK ARCADE').toUpperCase()}`;
                ctx.font = '700 10px system-ui, sans-serif';
                ctx.fillStyle = rgbaCss(accentRgba, 1.15, 0.92);
                ctx.fillText(subtitle, cx, localH * 0.76);
            }
            ctx.restore();
        }

        // Lower speaker & DMD panel housing.
        const spX0 = m.x0 + 10;
        const spX1 = m.x1 - 10;
        const spZ0 = m.zBot + 3;
        const spZ1 = m.zBot + m.speakerH;
        this.drawPoly(
            ctx,
            [
                proj(spX0, m.yFront + 0.15, spZ0),
                proj(spX1, m.yFront + 0.15, spZ0),
                proj(spX1, m.yFront + 0.15, spZ1),
                proj(spX0, m.yFront + 0.15, spZ1),
            ],
            '#0f172a',
            'rgba(148, 163, 184, 0.24)',
            1.2,
            true,
        );

        // Left & right vertical XZ speaker grilles.
        const spZCenter = m.zBot + m.speakerH * 0.5;
        const drawSpeakerGrille = (cx) => {
            const pts = [];
            const r = 20;
            for (let s = 0; s < 16; s += 1) {
                const a = (Math.PI * 2 * s) / 16;
                pts.push(proj(cx + Math.cos(a) * r, m.yFront + 0.25, spZCenter + Math.sin(a) * r));
            }
            this.drawPoly(ctx, pts, '#060a13', 'rgba(148, 163, 184, 0.32)', 1.2);
            const innerPts = [];
            for (let s = 0; s < 12; s += 1) {
                const a = (Math.PI * 2 * s) / 12;
                innerPts.push(proj(cx + Math.cos(a) * (r * 0.52), m.yFront + 0.3, spZCenter + Math.sin(a) * (r * 0.52)));
            }
            this.drawPoly(ctx, innerPts, '#111827', 'rgba(203, 213, 225, 0.18)', 0.9);
        };
        drawSpeakerGrille(m.x0 + 50);
        drawSpeakerGrille(m.x1 - 50);

        // Recessed DMD outer bezel + dark glass backdrop.
        this.drawPoly(
            ctx,
            [
                proj(m.dmdX0 - 4, m.yFront + 0.2, m.dmdZ0 - 3),
                proj(m.dmdX1 + 4, m.yFront + 0.2, m.dmdZ0 - 3),
                proj(m.dmdX1 + 4, m.yFront + 0.2, m.dmdZ1 + 3),
                proj(m.dmdX0 - 4, m.yFront + 0.2, m.dmdZ1 + 3),
            ],
            '#1e293b',
            'rgba(203, 213, 225, 0.3)',
            1.1,
        );
        this.drawPoly(
            ctx,
            [
                proj(m.dmdX0, m.yFront + 0.35, m.dmdZ0),
                proj(m.dmdX1, m.yFront + 0.35, m.dmdZ0),
                proj(m.dmdX1, m.yFront + 0.35, m.dmdZ1),
                proj(m.dmdX0, m.yFront + 0.35, m.dmdZ1),
            ],
            '#060911',
            'rgba(251, 191, 36, 0.22)',
            1.0,
        );
    }

    drawPlayfieldFloor(ctx, table, pfW, pfH, proj) {
        const theme = table.theme || {};
        const bgRgba = parseColor(theme.backgroundColor || '#0E1220');
        const primaryRgba = parseColor(theme.primaryColor || '#EB4B69');

        const c0 = proj(0, 0, 0);
        const c1 = proj(pfW, 0, 0);
        const c2 = proj(pfW, pfH, 0);
        const c3 = proj(0, pfH, 0);
        if (!c0.visible || !c1.visible || !c2.visible || !c3.visible) {
            return;
        }

        const traceFloorQuad = () => {
            ctx.beginPath();
            ctx.moveTo(c0.x, c0.y);
            ctx.lineTo(c1.x, c1.y);
            ctx.lineTo(c2.x, c2.y);
            ctx.lineTo(c3.x, c3.y);
            ctx.closePath();
        };

        // Direct polygon fills avoid 1-bit stencil aliasing from ctx.clip() on angled borders.
        const center = proj(pfW * 0.5, pfH * 0.45, 0);
        const span = Math.max(200, Math.hypot(c2.x - c0.x, c2.y - c0.y) * 0.65);
        const grad = ctx.createRadialGradient(center.x, center.y, 10, center.x, center.y, span);
        grad.addColorStop(0, rgbaCss(primaryRgba, 0.35, 0.25));
        grad.addColorStop(0.45, rgbaCss(bgRgba, 1.05, 1));
        grad.addColorStop(1, rgbaCss(bgRgba, 0.68, 1));

        traceFloorQuad();
        ctx.fillStyle = rgbaCss(bgRgba, 1, 1);
        ctx.fill();
        ctx.fillStyle = grad;
        ctx.fill();

        const bgImage = this.resolveImage(theme.backgroundAssetKey);
        if (bgImage) {
            const minX = Math.min(c0.x, c1.x, c2.x, c3.x);
            const minY = Math.min(c0.y, c1.y, c2.y, c3.y);
            const maxX = Math.max(c0.x, c1.x, c2.x, c3.x);
            const maxY = Math.max(c0.y, c1.y, c2.y, c3.y);
            ctx.save();
            traceFloorQuad();
            ctx.clip();
            ctx.globalAlpha = 0.28;
            ctx.drawImage(bgImage, minX, minY, maxX - minX, maxY - minY);
            ctx.restore();
        }

        // Smooth anti-aliased playfield floor edge stroke.
        traceFloorQuad();
        ctx.lineWidth = 1.25;
        ctx.lineJoin = 'round';
        ctx.strokeStyle = rgbaCss(bgRgba, 1.15, 0.75);
        ctx.stroke();

        // Perspective playfield grid lines (strictly inside [0, pfW] x [0, pfH]).
        ctx.strokeStyle = 'rgba(255, 255, 255, 0.045)';
        ctx.lineWidth = 1;
        ctx.beginPath();
        for (let x = 40; x < pfW; x += 40) {
            const a = proj(x, 0, 0);
            const b = proj(x, pfH, 0);
            ctx.moveTo(a.x, a.y);
            ctx.lineTo(b.x, b.y);
        }
        for (let y = 40; y < pfH; y += 40) {
            const a = proj(0, y, 0);
            const b = proj(pfW, y, 0);
            ctx.moveTo(a.x, a.y);
            ctx.lineTo(b.x, b.y);
        }
        ctx.stroke();

        // Shooter lane surface tint.
        if (table.plunger?.laneRect) {
            const lr = table.plunger.laneRect;
            const lx0 = clamp(lr.min.x, 0, pfW);
            const ly0 = clamp(lr.min.y, 0, pfH);
            const lx1 = clamp(lr.max.x, 0, pfW);
            const ly1 = clamp(lr.max.y, 0, pfH);
            this.drawPoly(
                ctx,
                [
                    proj(lx0, ly0, 0.2),
                    proj(lx1, ly0, 0.2),
                    proj(lx1, ly1, 0.2),
                    proj(lx0, ly1, 0.2),
                ],
                'rgba(255, 255, 255, 0.04)',
                null,
                0,
            );
        }

        // Drain zone warning pit.
        if (table.drain?.rect) {
            const dr = table.drain.rect;
            const dx0 = clamp(dr.min.x, 0, pfW);
            const dy0 = clamp(dr.min.y, 0, pfH);
            const dx1 = clamp(dr.max.x, 0, pfW);
            const dy1 = clamp(dr.max.y, 0, pfH);
            this.drawPoly(
                ctx,
                [
                    proj(dx0, dy0, 0.3),
                    proj(dx1, dy0, 0.3),
                    proj(dx1, dy1, 0.3),
                    proj(dx0, dy1, 0.3),
                ],
                'rgba(239, 68, 68, 0.22)',
                'rgba(248, 113, 113, 0.35)',
                1.25,
            );
        }
    }

    drawCircleFlat(ctx, cx, cy, z, r, proj, fillStyle, strokeStyle = null, lineWidth = 1.5, segments = 16) {
        const pts = [];
        for (let i = 0; i < segments; i += 1) {
            const a = (Math.PI * 2 * i) / segments;
            pts.push(proj(cx + Math.cos(a) * r, cy + Math.sin(a) * r, z));
        }
        this.drawPoly(ctx, pts, fillStyle, strokeStyle, lineWidth);
    }

    drawStaticLower3D(ctx, table, proj, cam) {
        this._proj = proj;
        const items = [];
        const railRgba = parseColor(table.theme?.railColor || '#B4C8E1');
        const depthToCam = (x, y, z) => (x - cam.eye.x) ** 2 + (y - cam.eye.y) ** 2 + (z - cam.eye.z) ** 2;

        // Arc walls.
        for (const arc of table.arcWalls || []) {
            const z0 = arc.z ?? 0;
            const z1 = z0 + (arc.height ?? 28);
            const segs = 24;
            for (let i = 0; i < segs; i += 1) {
                const a0 = arc.startAngle + ((arc.endAngle - arc.startAngle) * i) / segs;
                const a1 = arc.startAngle + ((arc.endAngle - arc.startAngle) * (i + 1)) / segs;
                const x0 = arc.center.x + Math.cos(a0) * arc.radius;
                const y0 = arc.center.y + Math.sin(a0) * arc.radius;
                const x1 = arc.center.x + Math.cos(a1) * arc.radius;
                const y1 = arc.center.y + Math.sin(a1) * arc.radius;
                items.push({
                    distSq: depthToCam((x0 + x1) * 0.5, (y0 + y1) * 0.5, (z0 + z1) * 0.5),
                    draw: () =>
                        this.drawExtrudedEdge(
                            ctx,
                            x0,
                            y0,
                            x1,
                            y1,
                            z0,
                            z1,
                            rgbaCss(railRgba, 0.5, 0.85),
                            rgbaCss(railRgba, 1.12, 0.96),
                            2.4,
                        ),
                });
            }
        }

        // One-way gates.
        for (const gate of table.oneWayGates || []) {
            const z0 = gate.z ?? 0;
            const z1 = z0 + (gate.height ?? 28);
            items.push({
                distSq: depthToCam((gate.start.x + gate.end.x) * 0.5, (gate.start.y + gate.end.y) * 0.5, (z0 + z1) * 0.5),
                draw: () => {
                    this.drawExtrudedEdge(
                        ctx,
                        gate.start.x,
                        gate.start.y,
                        gate.end.x,
                        gate.end.y,
                        z0,
                        z1,
                        'rgba(148, 197, 255, 0.16)',
                        'rgba(148, 197, 255, 0.85)',
                        1.8,
                    );
                },
            });
        }

        items.sort((a, b) => b.distSq - a.distSq);
        for (const item of items) {
            item.draw();
        }
    }

    drawExtrudedPolygonItem(ctx, vertsXY, z0, z1, topFill, sideRgba, rimStroke, proj, cam, activeEdgeOverride = null) {
        if (vertsXY.length < 3) {
            return;
        }
        const sideFaces = [];
        for (let i = 0; i < vertsXY.length; i += 1) {
            const a = vertsXY[i];
            const b = vertsXY[(i + 1) % vertsXY.length];
            const mid = vec3((a.x + b.x) * 0.5, (a.y + b.y) * 0.5, (z0 + z1) * 0.5);
            const distSq = (mid.x - cam.eye.x) ** 2 + (mid.y - cam.eye.y) ** 2 + (mid.z - cam.eye.z) ** 2;
            const shade = 0.58 + 0.18 * Math.max(-1, Math.min(1, (b.y - a.y) / (Math.hypot(b.x - a.x, b.y - a.y) || 1)));
            sideFaces.push({ i, a, b, distSq, shade });
        }
        sideFaces.sort((u, v) => v.distSq - u.distSq);
        for (const f of sideFaces) {
            const isActive = activeEdgeOverride && f.i === activeEdgeOverride.edgeIndex;
            const faceFill = isActive && activeEdgeOverride.sideFill
                ? activeEdgeOverride.sideFill
                : rgbaCss(sideRgba, f.shade, sideRgba[3]);
            this.drawPoly(
                ctx,
                [proj(f.a.x, f.a.y, z0), proj(f.b.x, f.b.y, z0), proj(f.b.x, f.b.y, z1), proj(f.a.x, f.a.y, z1)],
                faceFill,
                null,
                0,
            );
        }
        const topPts = vertsXY.map((v) => proj(v.x, v.y, z1));
        this.drawPoly(ctx, topPts, topFill, rimStroke, 1.8);
        if (activeEdgeOverride && activeEdgeOverride.topStroke) {
            const idx = activeEdgeOverride.edgeIndex % vertsXY.length;
            const ep0 = vertsXY[idx];
            const ep1 = vertsXY[(idx + 1) % vertsXY.length];
            const p0 = proj(ep0.x, ep0.y, z1 + 0.5);
            const p1 = proj(ep1.x, ep1.y, z1 + 0.5);
            if (p0.visible && p1.visible) {
                ctx.beginPath();
                ctx.moveTo(p0.x, p0.y);
                ctx.lineTo(p1.x, p1.y);
                ctx.lineWidth = activeEdgeOverride.topStrokeWidth ?? 3.0;
                ctx.lineCap = 'round';
                ctx.strokeStyle = activeEdgeOverride.topStroke;
                ctx.stroke();
            }
        }
    }

    buildDynamicFrame(table, snapshot, proj, cam) {
        const flushItems = [];
        const lower3dItems = [];
        const groundShadowItems = [];
        const lowerBallItems = [];
        const elevatedShadowItems = [];
        const elevatedBallItems = [];
        const bloomItems = [];
        const entriesMap = new Map();

        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const railRgba = parseColor(table.theme?.railColor || '#B4C8E1');
        const primaryRgba = parseColor(table.theme?.primaryColor || '#EB4B69');
        const accentRgba = parseColor(table.theme?.accentColor || '#FFCD41');
        const depthToCam = (x, y, z) => (x - cam.eye.x) ** 2 + (y - cam.eye.y) ** 2 + (z - cam.eye.z) ** 2;

        const projBoxBounds = (minX, minY, maxX, maxY, z0, z1, pad = 4) =>
            rectFromPoints(
                [
                    proj(minX, minY, z0),
                    proj(maxX, minY, z0),
                    proj(maxX, maxY, z0),
                    proj(minX, maxY, z0),
                    proj(minX, minY, z1),
                    proj(maxX, minY, z1),
                    proj(maxX, maxY, z1),
                    proj(minX, maxY, z1),
                ],
                pad,
            );

        // 1. Deck lamps + additive lamp blooms.
        const lamps = snapshot?.lamps?.length ? snapshot.lamps : table.lamps || [];
        for (let i = 0; i < lamps.length; i += 1) {
            const lamp = lamps[i];
            const intensity = clamp(lamp.intensity ?? 0, 0, 1);
            const r = lamp.radius || 8;
            const z = lamp.z ?? 0.5;
            const col = lamp.color || '#FFCD41';
            const discBounds = projBoxBounds(
                lamp.position.x - r,
                lamp.position.y - r,
                lamp.position.x + r,
                lamp.position.y + r,
                z,
                z,
                3,
            );
            let combinedBounds = discBounds;

            flushItems.push({
                bounds: discBounds,
                draw: (ctx) =>
                    this.drawCircleFlat(
                        ctx,
                        lamp.position.x,
                        lamp.position.y,
                        z,
                        r,
                        proj,
                        toCssColor(col, 0.16 + 0.84 * intensity),
                        toCssColor(col, 0.65),
                        1.2,
                    ),
            });

            if (intensity > 0.05) {
                const bloomR = r * (1.8 + intensity * 1.4);
                const bz = lamp.z ?? 1;
                const c = proj(lamp.position.x, lamp.position.y, bz);
                const edge = proj(lamp.position.x + bloomR, lamp.position.y, bz);
                if (c.visible) {
                    const pxR = Math.max(4, Math.hypot(edge.x - c.x, edge.y - c.y));
                    const bloomBounds = {
                        x: c.x - pxR - 2,
                        y: c.y - pxR - 2,
                        w: pxR * 2 + 4,
                        h: pxR * 2 + 4,
                    };
                    combinedBounds = rectUnion(combinedBounds, bloomBounds);
                    bloomItems.push({
                        bounds: bloomBounds,
                        draw: (ctx) => {
                            const rgba = parseColor(col);
                            const grad = ctx.createRadialGradient(c.x, c.y, 0, c.x, c.y, pxR);
                            grad.addColorStop(0, rgbaCss(rgba, 1.1, 0.52 * intensity));
                            grad.addColorStop(1, rgbaCss(rgba, 1, 0));
                            ctx.fillStyle = grad;
                            ctx.beginPath();
                            ctx.arc(c.x, c.y, pxR, 0, Math.PI * 2);
                            ctx.fill();
                        },
                    });
                }
            }

            entriesMap.set(`lamp:${lamp.id ?? i}`, {
                sig: `${lamp.position.x},${lamp.position.y},${intensity}`,
                bounds: combinedBounds,
            });
        }

        // 2. Rollovers.
        const rollDefs = table.rollovers || [];
        const rollDyn = snapshot?.rollovers || [];
        for (let i = 0; i < rollDefs.length; i += 1) {
            const def = rollDefs[i];
            const state = rollDyn[i] || {};
            const occupied = Boolean(state.occupied);
            const active = occupied || (state.flashIntensity || 0) > 0;
            const flash = clamp(state.flashIntensity || (occupied ? 0.75 : 0), 0, 1);
            const z = (def.z ?? 0) + 0.6;
            const bounds = projBoxBounds(
                def.position.x - def.radius,
                def.position.y - def.radius,
                def.position.x + def.radius,
                def.position.y + def.radius,
                z,
                z + 1,
                3,
            );
            entriesMap.set(`rollover:${def.id ?? i}`, {
                sig: `${occupied ? 1 : 0},${flash}`,
                bounds,
            });
            flushItems.push({
                bounds,
                draw: (ctx) => {
                    this.drawCircleFlat(
                        ctx,
                        def.position.x,
                        def.position.y,
                        z,
                        def.radius,
                        proj,
                        active ? toCssColor(accent, 0.38 + 0.42 * flash) : 'rgba(255, 255, 255, 0.08)',
                        active ? accent : 'rgba(255, 255, 255, 0.35)',
                        1.4,
                    );
                    const w0 = proj(def.position.x, def.position.y - def.radius * 0.65, z + 1);
                    const w1 = proj(def.position.x, def.position.y + def.radius * 0.65, z + 1);
                    if (w0.visible && w1.visible) {
                        ctx.beginPath();
                        ctx.moveTo(w0.x, w0.y);
                        ctx.lineTo(w1.x, w1.y);
                        ctx.lineWidth = 2;
                        ctx.strokeStyle = active ? '#ffffff' : 'rgba(255, 255, 255, 0.6)';
                        ctx.stroke();
                    }
                },
            });
        }

        // 3. Saucers.
        const saucerDefs = table.saucers || [];
        const saucerDyn = snapshot?.saucers || [];
        for (let i = 0; i < saucerDefs.length; i += 1) {
            const def = saucerDefs[i];
            const state = saucerDyn[i] || {};
            const flash = clamp(state.flashIntensity || 0, 0, 1);
            const hasBall = Boolean(state.hasBall);
            const z = (def.z ?? 0) + 0.8;
            const bounds = projBoxBounds(
                def.position.x - def.radius,
                def.position.y - def.radius,
                def.position.x + def.radius,
                def.position.y + def.radius,
                z,
                z + 1.2,
                4,
            );
            entriesMap.set(`saucer:${def.id ?? i}`, {
                sig: `${hasBall ? 1 : 0},${flash}`,
                bounds,
            });
            flushItems.push({
                bounds,
                draw: (ctx) => {
                    this.drawCircleFlat(
                        ctx,
                        def.position.x,
                        def.position.y,
                        z,
                        def.radius,
                        proj,
                        'rgba(10, 14, 24, 0.92)',
                        hasBall || flash > 0.1 ? '#ffffff' : accent,
                        2.2,
                    );
                    this.drawCircleFlat(
                        ctx,
                        def.position.x,
                        def.position.y,
                        z + 1.2,
                        def.radius * 0.56,
                        proj,
                        null,
                        toCssColor(accent, 0.55),
                        1.2,
                    );
                },
            });
        }

        // 4. Slingshots.
        const slingDefs = table.slingshots || [];
        const slingDyn = snapshot?.slingshots || [];
        for (let i = 0; i < slingDefs.length; i += 1) {
            const def = slingDefs[i];
            const flash = clamp(slingDyn[i]?.flashIntensity || 0, 0, 1);
            const z0 = def.z ?? 0;
            const z1 = z0 + (def.height ?? 24);
            const cx = (def.a.x + def.b.x + def.c.x) / 3;
            const cy = (def.a.y + def.b.y + def.c.y) / 3;
            const verts = [def.a, def.b, def.c];
            const eIdx = (def.activeEdge ?? 0) % 3;
            const bounds = rectFromPoints(
                verts.flatMap((v) => [proj(v.x, v.y, z0), proj(v.x, v.y, z1 + 1)]),
                5,
            );
            entriesMap.set(`slingshot:${def.id ?? i}`, { sig: `${flash}`, bounds });

            lower3dItems.push({
                bounds,
                distSq: depthToCam(cx, cy, (z0 + z1) * 0.5),
                closestPointXY: (px, py) => closestPointOnTriangleXY(px, py, def.a, def.b, def.c),
                draw: (ctx) => {
                    this._proj = proj;
                    this.drawExtrudedPolygonItem(
                        ctx,
                        verts,
                        z0,
                        z1,
                        rgbaCss(primaryRgba, 0.7 + flash * 0.6, 0.85),
                        primaryRgba,
                        rgbaCss(railRgba, 1.0, 0.9),
                        proj,
                        cam,
                        {
                            edgeIndex: eIdx,
                            sideFill: flash > 0.1 ? 'rgba(255,255,255,0.75)' : rgbaCss(accentRgba, 0.95, 0.85),
                            topStroke: flash > 0.1 ? '#ffffff' : rgbaCss(accentRgba, 1.1, 1),
                            topStrokeWidth: 3.0,
                        },
                    );
                },
            });
        }

        // 4b. Static polyline walls (in dynamic lower3dItems so balls occlude cleanly behind/in front of walls).
        for (const wall of table.walls || []) {
            const pts = wall.polyline || [];
            if (pts.length < 2) {
                continue;
            }
            const z0 = wall.z ?? 0;
            const z1 = z0 + (wall.height ?? 28);
            const colRgba = wall.color ? parseColor(wall.color) : railRgba;
            const count = wall.closed ? pts.length : pts.length - 1;
            for (let i = 0; i < count; i += 1) {
                const a = pts[i];
                const b = pts[(i + 1) % pts.length];
                const trap = buildFlipperFeedTrapezoid(a, b, table.flippers);
                if (trap) {
                    const verts = trap.verts;
                    const cx = (verts[0].x + verts[1].x + verts[2].x + verts[3].x) * 0.25;
                    const cy = (verts[0].y + verts[1].y + verts[2].y + verts[3].y) * 0.25;
                    const bounds = rectFromPoints(
                        verts.flatMap((v) => [proj(v.x, v.y, z0), proj(v.x, v.y, z1)]),
                        5,
                    );
                    lower3dItems.push({
                        bounds,
                        distSq: depthToCam(cx, cy, (z0 + z1) * 0.5),
                        closestPointXY: (px, py) => closestPointOnPolygonXY(px, py, verts),
                        draw: (ctx) => {
                            this._proj = proj;
                            this.drawExtrudedPolygonItem(
                                ctx,
                                verts,
                                z0,
                                z1,
                                rgbaCss(colRgba, 1.05, 0.96),
                                colRgba,
                                rgbaCss(colRgba, 1.2, 0.98),
                                proj,
                                cam,
                            );
                        },
                    });
                    continue;
                }
                const bounds = rectFromPoints(
                    [proj(a.x, a.y, z0), proj(b.x, b.y, z0), proj(a.x, a.y, z1), proj(b.x, b.y, z1)],
                    5,
                );
                lower3dItems.push({
                    bounds,
                    distSq: depthToCam((a.x + b.x) * 0.5, (a.y + b.y) * 0.5, (z0 + z1) * 0.5),
                    closestPointXY: (px, py) => closestPointOnSegmentXY(px, py, a.x, a.y, b.x, b.y),
                    draw: (ctx) => {
                        this._proj = proj;
                        this.drawExtrudedEdge(
                            ctx,
                            a.x,
                            a.y,
                            b.x,
                            b.y,
                            z0,
                            z1,
                            rgbaCss(colRgba, 0.5, 0.88),
                            rgbaCss(colRgba, 1.15, 0.98),
                            2.4,
                        );
                    },
                });
            }
        }

        // 5. Standup & drop targets.
        const targetDefs = table.targets || [];
        const targetDyn = snapshot?.targets || [];
        for (let i = 0; i < targetDefs.length; i += 1) {
            const def = targetDefs[i];
            const state = targetDyn[i] || {};
            const dropped = Boolean(state.dropped);
            const flash = clamp(state.flashIntensity || 0, 0, 1);
            const isDrop = String(state.kind || def.kind || '').toLowerCase() === 'drop';
            const z0 = def.z ?? 0;
            const h = dropped ? 2.5 : (def.height ?? 24);
            const z1 = z0 + h;
            const baseCol = flash > 0.1 ? [255, 255, 255, 1] : isDrop ? [76, 224, 179, 1] : primaryRgba;
            const bounds = rectFromPoints(
                [
                    proj(def.start.x, def.start.y, z0),
                    proj(def.end.x, def.end.y, z0),
                    proj(def.start.x, def.start.y, z1),
                    proj(def.end.x, def.end.y, z1),
                ],
                5,
            );
            entriesMap.set(`target:${def.id ?? i}`, { sig: `${dropped ? 1 : 0},${flash}`, bounds });

            lower3dItems.push({
                bounds,
                distSq: depthToCam((def.start.x + def.end.x) * 0.5, (def.start.y + def.end.y) * 0.5, (z0 + z1) * 0.5),
                closestPointXY: (px, py) =>
                    closestPointOnSegmentXY(px, py, def.start.x, def.start.y, def.end.x, def.end.y),
                draw: (ctx) => {
                    this._proj = proj;
                    this.drawExtrudedEdge(
                        ctx,
                        def.start.x,
                        def.start.y,
                        def.end.x,
                        def.end.y,
                        z0,
                        z1,
                        rgbaCss(baseCol, dropped ? 0.35 : 0.68, dropped ? 0.45 : 0.92),
                        rgbaCss(baseCol, dropped ? 0.55 : 1.15, dropped ? 0.55 : 1),
                        dropped ? 1.6 : 3.0,
                    );
                },
            });
        }

        // 6. Spinners.
        const spinDefs = table.spinners || [];
        const spinDyn = snapshot?.spinners || [];
        for (let i = 0; i < spinDefs.length; i += 1) {
            const def = spinDefs[i];
            const state = spinDyn[i] || {};
            const z0 = def.z ?? 0;
            const z1 = z0 + (def.height ?? 28);
            const halfW = (def.width || 24) * 0.5;
            const cosA = Math.cos(def.angleRad || 0);
            const sinA = Math.sin(def.angleRad || 0);
            const nx = -sinA;
            const ny = cosA;
            const spinAngle = state.spinAngleRad || 0;
            const bladeHalfH = 8;
            const dz = Math.cos(spinAngle) * bladeHalfH;
            const dxy = Math.sin(spinAngle) * bladeHalfH;
            const zMid = z0 + (z1 - z0) * 0.65;

            const pL0 = proj(def.center.x - cosA * halfW - nx * dxy, def.center.y - sinA * halfW - ny * dxy, zMid - dz);
            const pR0 = proj(def.center.x + cosA * halfW - nx * dxy, def.center.y + sinA * halfW - ny * dxy, zMid - dz);
            const pR1 = proj(def.center.x + cosA * halfW + nx * dxy, def.center.y + sinA * halfW + ny * dxy, zMid + dz);
            const pL1 = proj(def.center.x - cosA * halfW + nx * dxy, def.center.y - sinA * halfW + ny * dxy, zMid + dz);
            const bounds = rectFromPoints(
                [
                    proj(def.center.x - cosA * halfW, def.center.y - sinA * halfW, z0),
                    proj(def.center.x - cosA * halfW, def.center.y - sinA * halfW, z1),
                    proj(def.center.x + cosA * halfW, def.center.y + sinA * halfW, z0),
                    proj(def.center.x + cosA * halfW, def.center.y + sinA * halfW, z1),
                    pL0,
                    pR0,
                    pR1,
                    pL1,
                ],
                5,
            );
            entriesMap.set(`spinner:${def.id ?? i}`, { sig: `${spinAngle}`, bounds });

            lower3dItems.push({
                bounds,
                distSq: depthToCam(def.center.x, def.center.y, zMid),
                closestPointXY: (px, py) =>
                    closestPointOnSegmentXY(
                        px,
                        py,
                        def.center.x - cosA * halfW,
                        def.center.y - sinA * halfW,
                        def.center.x + cosA * halfW,
                        def.center.y + sinA * halfW,
                    ),
                draw: (ctx) => {
                    for (const s of [-1, 1]) {
                        const px = def.center.x + cosA * halfW * s;
                        const py = def.center.y + sinA * halfW * s;
                        const b = proj(px, py, z0);
                        const t = proj(px, py, z1);
                        if (b.visible && t.visible) {
                            ctx.beginPath();
                            ctx.moveTo(b.x, b.y);
                            ctx.lineTo(t.x, t.y);
                            ctx.lineWidth = 2.5;
                            ctx.strokeStyle = '#cbd5e1';
                            ctx.stroke();
                        }
                    }
                    this.drawPoly(
                        ctx,
                        [pL0, pR0, pR1, pL1],
                        Math.abs(Math.sin(spinAngle)) > 0.8 ? 'rgba(255,255,255,0.9)' : 'rgba(148, 197, 255, 0.82)',
                        '#e2e8f0',
                        1.2,
                    );
                },
            });
        }

        // 7. Plunger.
        if (table.plunger) {
            const dyn = snapshot?.plungers?.[0];
            const def = table.plunger;
            const pos = dyn?.position || def.position;
            const w = dyn?.width || def.width || 24;
            const h = dyn?.height || def.height || 40;
            const pull = clamp(dyn?.pullRatio || 0, 0, 1);
            const pfH = table.playfield?.height || 800;
            const laneMaxY = def.laneRect?.max?.y ?? Math.min(pfH - 6, pos.y + h * 0.5 + (def.maxPullDistance || 50));
            const bottomBaseY = Math.min(laneMaxY, pfH - 4);
            const headH = Math.min(14, h * 0.4);
            const restTopY = pos.y - h * 0.5;
            const maxVisualTravel = Math.max(0, bottomBaseY - restTopY - headH - 8);
            const topY = restTopY + pull * Math.min(def.maxPullDistance || 50, maxVisualTravel);
            const z0 = def.z ?? 0;
            const z1 = z0 + (def.zHeight ?? 20);
            const headVerts = [
                { x: pos.x - w * 0.5, y: topY },
                { x: pos.x + w * 0.5, y: topY },
                { x: pos.x + w * 0.5, y: topY + headH },
                { x: pos.x - w * 0.5, y: topY + headH },
            ];
            const bounds = projBoxBounds(pos.x - w * 0.5, restTopY - 5, pos.x + w * 0.5, bottomBaseY + 2, z0, z1, 5);
            entriesMap.set('plunger:0', { sig: `${pos.x},${pos.y},${pull}`, bounds });

            lower3dItems.push({
                bounds,
                distSq: depthToCam(pos.x, pos.y, (z0 + z1) * 0.5),
                closestPointXY: (px, py) =>
                    closestPointOnRectXY(px, py, pos.x - w * 0.5, topY, pos.x + w * 0.5, bottomBaseY),
                draw: (ctx) => {
                    ctx.beginPath();
                    const coils = 7;
                    const springTop = topY + headH;
                    const springSpan = Math.max(6, bottomBaseY - springTop);
                    for (let c = 0; c <= coils; c += 1) {
                        const t = c / coils;
                        const sy = springTop + springSpan * t;
                        const sx = pos.x + (c % 2 === 0 ? -w * 0.25 : w * 0.25);
                        const pt = proj(sx, sy, (z0 + z1) * 0.5);
                        if (c === 0) {
                            const s0 = proj(pos.x, springTop, (z0 + z1) * 0.5);
                            ctx.moveTo(s0.x, s0.y);
                        } else {
                            ctx.lineTo(pt.x, pt.y);
                        }
                    }
                    ctx.lineWidth = 2;
                    ctx.strokeStyle = '#94a3b8';
                    ctx.stroke();

                    this.drawExtrudedPolygonItem(
                        ctx,
                        headVerts,
                        z0,
                        z1,
                        '#e2e8f0',
                        [100, 116, 139, 1],
                        rgbaCss(primaryRgba, 1.1, 1),
                        proj,
                        cam,
                    );
                },
            });
        }

        // 8. Pop bumpers (3D cylinders + additive flash bloom).
        const bumperDefs = table.bumpers || [];
        const bumperDyn = snapshot?.bumpers || [];
        for (let i = 0; i < bumperDefs.length; i += 1) {
            const def = bumperDefs[i];
            const state = bumperDyn[i] || {};
            const flash = clamp(state.flashIntensity || 0, 0, 1);
            const r = def.radius * (1 + flash * 0.1);
            const z0 = def.z ?? 0;
            const z1 = z0 + (def.height ?? 26);
            const cylBounds = projBoxBounds(
                def.position.x - r,
                def.position.y - r,
                def.position.x + r,
                def.position.y + r,
                z0,
                z1 + 0.5,
                5,
            );
            let combinedBounds = cylBounds;

            lower3dItems.push({
                bounds: cylBounds,
                distSq: depthToCam(def.position.x, def.position.y, (z0 + z1) * 0.5),
                closestPointXY: () => ({ x: def.position.x, y: def.position.y }),
                draw: (ctx) => {
                    const segs = 18;
                    const sideVerts = [];
                    for (let s = 0; s < segs; s += 1) {
                        const a = (Math.PI * 2 * s) / segs;
                        sideVerts.push({
                            x: def.position.x + Math.cos(a) * r,
                            y: def.position.y + Math.sin(a) * r,
                        });
                    }
                    this.drawExtrudedPolygonItem(
                        ctx,
                        sideVerts,
                        z0,
                        z1,
                        flash > 0.25 ? '#ffffff' : rgbaCss(primaryRgba, 1.05, 1),
                        primaryRgba,
                        rgbaCss(accentRgba, 1.1, 1),
                        proj,
                        cam,
                    );
                    this.drawCircleFlat(
                        ctx,
                        def.position.x,
                        def.position.y,
                        z1 + 0.5,
                        r * 0.52,
                        proj,
                        '#141b2d',
                        '#ffffff',
                        1.6,
                    );
                },
            });

            if (flash > 0.04) {
                const c = proj(def.position.x, def.position.y, z1);
                const edge = proj(def.position.x + def.radius * 1.9, def.position.y, z1);
                if (c.visible) {
                    const pxR = Math.max(6, Math.hypot(edge.x - c.x, edge.y - c.y));
                    const bloomBounds = {
                        x: c.x - pxR - 2,
                        y: c.y - pxR - 2,
                        w: pxR * 2 + 4,
                        h: pxR * 2 + 4,
                    };
                    combinedBounds = rectUnion(combinedBounds, bloomBounds);
                    bloomItems.push({
                        bounds: bloomBounds,
                        draw: (ctx) => {
                            const grad = ctx.createRadialGradient(c.x, c.y, 0, c.x, c.y, pxR);
                            grad.addColorStop(0, rgbaCss(accentRgba, 1.2, 0.6 * flash));
                            grad.addColorStop(1, rgbaCss(accentRgba, 1, 0));
                            ctx.fillStyle = grad;
                            ctx.beginPath();
                            ctx.arc(c.x, c.y, pxR, 0, Math.PI * 2);
                            ctx.fill();
                        },
                    });
                }
            }

            entriesMap.set(`bumper:${def.id ?? i}`, { sig: `${flash}`, bounds: combinedBounds });
        }

        // 9. Flippers (tapered 3D extruded capsules).
        const flippers = snapshot?.flippers?.length ? snapshot.flippers : table.flippers || [];
        for (let i = 0; i < flippers.length; i += 1) {
            const f = flippers[i];
            const def = table.flippers?.[i] || {};
            const angle = f.currentAngleRad ?? f.restAngleRad ?? 0;
            const len = f.length || 50;
            const rBase = f.baseRadius || 9;
            const rTip = f.tipRadius || 5;
            const z0 = f.z ?? def.z ?? 0;
            const z1 = z0 + (f.height ?? def.height ?? 22);
            const midX = f.pivot.x + Math.cos(angle) * len * 0.5;
            const midY = f.pivot.y + Math.sin(angle) * len * 0.5;
            const perim = buildCapsulePerimeter(f.pivot.x, f.pivot.y, angle, len, rBase, rTip, 7);
            const bounds = rectFromPoints(
                perim.flatMap((v) => [proj(v.x, v.y, z0), proj(v.x, v.y, z1 + 0.4)]),
                5,
            );
            entriesMap.set(`flipper:${f.id ?? i}`, {
                sig: `${f.pivot.x},${f.pivot.y},${angle}`,
                bounds,
            });

            const tipX = f.pivot.x + Math.cos(angle) * len;
            const tipY = f.pivot.y + Math.sin(angle) * len;

            lower3dItems.push({
                bounds,
                distSq: depthToCam(midX, midY, (z0 + z1) * 0.5),
                closestPointXY: (px, py) => closestPointOnSegmentXY(px, py, f.pivot.x, f.pivot.y, tipX, tipY),
                draw: (ctx) => {
                    this.drawExtrudedPolygonItem(
                        ctx,
                        perim,
                        z0,
                        z1,
                        '#f8fafc',
                        [148, 163, 184, 1],
                        rgbaCss(accentRgba, 1.05, 1),
                        proj,
                        cam,
                    );
                    this.drawCircleFlat(
                        ctx,
                        f.pivot.x,
                        f.pivot.y,
                        z1 + 0.4,
                        rBase * 0.42,
                        proj,
                        rgbaCss(railRgba, 1, 1),
                        null,
                        0,
                        10,
                    );
                },
            });
        }

        lower3dItems.sort((a, b) => b.distSq - a.distSq);

        // 10. Balls (spheres + motion trails + ground/elevated shadows).
        const defaultR = table.playfield?.ballRadius || 10;
        const balls = snapshot?.balls || [];
        for (let i = 0; i < balls.length; i += 1) {
            const ball = balls[i];
            const x = ball.position?.x ?? 0;
            const y = ball.position?.y ?? 0;
            const z = Math.max(0, ball.position?.z ?? 0);
            const r = ball.radius || defaultR;
            const vx = ball.velocity?.x || 0;
            const vy = ball.velocity?.y || 0;
            const vz = ball.velocity?.vz || 0;
            const speed = Math.hypot(vx, vy, vz);
            const cz = z + r;

            // Ground shadow.
            const sx = x + z * 0.24;
            const sy = y + z * 0.18;
            const rx = r * (1 + z * 0.012);
            const ry = rx * 0.72;
            const gAlpha = clamp(0.45 - z * 0.0045, 0.12, 0.45);
            const gCenter = proj(sx, sy, 0.4);
            const gEdgeX = proj(sx + rx, sy, 0.4);
            const gEdgeY = proj(sx, sy + ry, 0.4);
            let groundShadowBounds = null;
            if (gCenter.visible) {
                const pxR = Math.max(2, Math.hypot(gEdgeX.x - gCenter.x, gEdgeX.y - gCenter.y));
                const pxRy = Math.max(1.5, Math.hypot(gEdgeY.x - gCenter.x, gEdgeY.y - gCenter.y));
                groundShadowBounds = {
                    x: gCenter.x - pxR - 4,
                    y: gCenter.y - pxRy - 4,
                    w: pxR * 2 + 8,
                    h: pxRy * 2 + 8,
                };
                groundShadowItems.push({
                    bounds: groundShadowBounds,
                    draw: (ctx) => {
                        ctx.save();
                        ctx.fillStyle = `rgba(0, 0, 0, ${gAlpha})`;
                        ctx.beginPath();
                        ctx.ellipse(gCenter.x, gCenter.y, pxR, pxRy, 0, 0, Math.PI * 2);
                        ctx.fill();
                        ctx.restore();
                    },
                });
            }

            // Elevated shadow (when z >= 20).
            let elevShadowBounds = null;
            if (z >= 20) {
                const ec = proj(x + 2, y + 2, Math.max(0.5, z - 1));
                const eEdge = proj(x + r * 0.9, y + 2, Math.max(0.5, z - 1));
                if (ec.visible) {
                    const pxR = Math.max(2, Math.hypot(eEdge.x - ec.x, eEdge.y - ec.y));
                    elevShadowBounds = {
                        x: ec.x - pxR - 4,
                        y: ec.y - pxR * 0.75 - 4,
                        w: pxR * 2 + 8,
                        h: pxR * 1.5 + 8,
                    };
                    elevatedShadowItems.push({
                        bounds: elevShadowBounds,
                        draw: (ctx) => {
                            ctx.save();
                            ctx.fillStyle = 'rgba(0, 0, 0, 0.3)';
                            ctx.beginPath();
                            ctx.ellipse(ec.x, ec.y, pxR, pxR * 0.75, 0, 0, Math.PI * 2);
                            ctx.fill();
                            ctx.restore();
                        },
                    });
                }
            }

            // Ball sphere & motion trail.
            let ballBounds = null;
            const bCenter = proj(x, y, cz);
            if (bCenter.visible) {
                const rightPt = proj(x + r, y, cz);
                const sr = Math.max(3, Math.hypot(rightPt.x - bCenter.x, rightPt.y - bCenter.y));
                ballBounds = {
                    x: bCenter.x - sr - 4,
                    y: bCenter.y - sr - 4,
                    w: sr * 2 + 8,
                    h: sr * 2 + 8,
                };
                let tail = null;
                if (speed > 260) {
                    const scaleBack = Math.min(26, speed * 0.018) / speed;
                    const candidateTail = proj(
                        x - vx * scaleBack,
                        y - vy * scaleBack,
                        Math.max(r, cz - vz * scaleBack),
                    );
                    if (candidateTail.visible) {
                        tail = candidateTail;
                        ballBounds = rectUnion(ballBounds, rectFromPoints([bCenter, tail], sr + 4));
                    }
                }
                const targetList = z >= 20 ? elevatedBallItems : lowerBallItems;
                targetList.push({
                    isBall: true,
                    bx: x,
                    by: y,
                    bounds: ballBounds,
                    distSq: depthToCam(x, y, cz),
                    draw: (ctx) => {
                        ctx.save();
                        if (tail) {
                            const tGrad = ctx.createLinearGradient(bCenter.x, bCenter.y, tail.x, tail.y);
                            tGrad.addColorStop(0, 'rgba(226, 232, 240, 0.36)');
                            tGrad.addColorStop(1, 'rgba(226, 232, 240, 0)');
                            ctx.strokeStyle = tGrad;
                            ctx.lineWidth = sr * 1.3;
                            ctx.lineCap = 'round';
                            ctx.beginPath();
                            ctx.moveTo(bCenter.x, bCenter.y);
                            ctx.lineTo(tail.x, tail.y);
                            ctx.stroke();
                        }
                        const grad = ctx.createRadialGradient(
                            bCenter.x - sr * 0.32,
                            bCenter.y - sr * 0.32,
                            sr * 0.1,
                            bCenter.x,
                            bCenter.y,
                            sr,
                        );
                        grad.addColorStop(0, '#FFFFFF');
                        grad.addColorStop(0.32, '#E2E8F0');
                        grad.addColorStop(0.75, '#64748B');
                        grad.addColorStop(1, '#1E293B');
                        ctx.fillStyle = grad;
                        ctx.beginPath();
                        ctx.arc(bCenter.x, bCenter.y, sr, 0, Math.PI * 2);
                        ctx.fill();
                        ctx.restore();
                    },
                });
            }

            const combinedBounds = rectUnion(rectUnion(groundShadowBounds, ballBounds), elevShadowBounds);
            entriesMap.set(`ball:${ball.id ?? i}`, {
                sig: `${x},${y},${z},${r},${vx},${vy},${vz}`,
                bounds: combinedBounds,
            });
        }

        lowerBallItems.sort((a, b) => b.distSq - a.distSq);
        elevatedBallItems.sort((a, b) => b.distSq - a.distSq);

        // Interleave lower balls with 3D lower solids using closest-point camera-side occlusion.
        const lower3dCombined = [...lower3dItems];
        for (const ball of lowerBallItems) {
            let earliestFrontIdx = -1;
            let latestBehindIdx = -1;
            let distIdx = lower3dCombined.length;
            let foundDistIdx = false;

            for (let idx = 0; idx < lower3dCombined.length; idx += 1) {
                const solid = lower3dCombined[idx];
                if (!foundDistIdx && solid.distSq < ball.distSq) {
                    distIdx = idx;
                    foundDistIdx = true;
                }
                if (solid.isBall) {
                    if (!ball.bounds || !solid.bounds || rectsIntersect(ball.bounds, solid.bounds, 4)) {
                        latestBehindIdx = idx;
                    }
                    continue;
                }
                if (!solid.closestPointXY) {
                    continue;
                }
                if (ball.bounds && solid.bounds && !rectsIntersect(ball.bounds, solid.bounds, 4)) {
                    continue;
                }
                const q = solid.closestPointXY(ball.bx, ball.by);
                let vx = cam.eye.x - q.x;
                let vy = cam.eye.y - q.y;
                if (Math.hypot(vx, vy) < 1e-4) {
                    vx = 0;
                    vy = 1;
                }
                const signedNear = (ball.bx - q.x) * vx + (ball.by - q.y) * vy;
                if (signedNear <= 0) {
                    if (earliestFrontIdx === -1) {
                        earliestFrontIdx = idx;
                    }
                } else {
                    latestBehindIdx = idx;
                }
            }

            const baseIdx = Math.max(distIdx, latestBehindIdx + 1);
            const insertIdx = earliestFrontIdx !== -1 ? Math.min(earliestFrontIdx, baseIdx) : baseIdx;
            lower3dCombined.splice(insertIdx, 0, ball);
        }

        // 0. Live backbox DMD readout (active when head is visible at pitchDeg >= 12).
        let dmdItem = null;
        if ((this.pose.pitchDeg ?? 48) >= 12) {
            const pfW = Math.max(1, table.playfield?.width || 400);
            const m = getCabinetHeadMetrics(pfW);
            const dmdY = m.yFront + 0.5;
            const dmdTL = proj(m.dmdX0, dmdY, m.dmdZ1);
            const dmdTR = proj(m.dmdX1, dmdY, m.dmdZ1);
            const dmdBR = proj(m.dmdX1, dmdY, m.dmdZ0);
            const dmdBL = proj(m.dmdX0, dmdY, m.dmdZ0);
            const dmdBounds = rectFromPoints([dmdTL, dmdTR, dmdBR, dmdBL], 4);
            const hud = snapshot?.hud || {};
            const score = Math.max(0, Math.floor(hud.score ?? 0));
            const highScore = Math.max(0, Math.floor(hud.highScore ?? 0));
            const ballNumber = hud.ballNumber ?? 1;
            const totalBalls = hud.totalBalls ?? 3;
            const multiplier = hud.multiplier ?? 1;
            const comboCount = hud.comboCount ?? 0;
            const phase = hud.phase ?? '';
            const ballSaveActive = Boolean(hud.ballSaveActive);
            const tiltedHud = Boolean(hud.tilted);
            const statusBanner = hud.statusBanner ?? '';
            const sig = `${score}|${highScore}|${ballNumber}|${totalBalls}|${multiplier}|${comboCount}|${phase}|${ballSaveActive ? 1 : 0}|${tiltedHud ? 1 : 0}|${statusBanner}`;
            entriesMap.set('head:dmd', { sig, bounds: dmdBounds });

            if (dmdTL.visible && dmdTR.visible && dmdBR.visible && dmdBL.visible) {
                dmdItem = {
                    bounds: dmdBounds,
                    draw: (ctx) => {
                        this.drawPoly(
                            ctx,
                            [dmdTL, dmdTR, dmdBR, dmdBL],
                            '#060911',
                            'rgba(251, 191, 36, 0.28)',
                            1.0,
                        );
                        const dmdW = 272;
                        const dmdH = 48;
                        ctx.save();
                        if (applyQuadAffineTransform(ctx, dmdTL, dmdTR, dmdBL, dmdW, dmdH)) {
                            // Dot-matrix scanlines strictly inside DMD interior.
                            ctx.strokeStyle = 'rgba(251, 191, 36, 0.06)';
                            ctx.lineWidth = 0.7;
                            ctx.beginPath();
                            for (let y = 6; y <= dmdH - 6; y += 4) {
                                ctx.moveTo(4, y);
                                ctx.lineTo(dmdW - 4, y);
                            }
                            ctx.stroke();

                            // Main amber/gold score digits.
                            const scoreText = score.toLocaleString('en-US');
                            ctx.textAlign = 'center';
                            ctx.textBaseline = 'middle';
                            ctx.font = '700 22px monospace';
                            ctx.fillStyle = 'rgba(245, 158, 11, 0.35)';
                            ctx.fillText(scoreText, dmdW * 0.5 + 1, 20 + 1);
                            ctx.fillStyle = tiltedHud ? '#f87171' : '#fbbf24';
                            ctx.fillText(scoreText, dmdW * 0.5, 20);

                            // Bottom ball/multiplier + status line.
                            const rightStatus = tiltedHud
                                ? 'TILT!'
                                : statusBanner
                                  ? String(statusBanner).toUpperCase()
                                  : phase === 'GameOver'
                                    ? 'GAME OVER'
                                    : ballSaveActive
                                      ? 'BALL SAVE'
                                      : comboCount > 1
                                        ? `COMBO x${comboCount}`
                                        : phase === 'ReadyToLaunch'
                                          ? 'PRESS START'
                                          : `HIGH ${highScore.toLocaleString('en-US')}`;

                            ctx.font = '600 9px monospace';
                            ctx.fillStyle = '#fde68a';
                            ctx.textAlign = 'left';
                            ctx.fillText(`BALL ${ballNumber}/${totalBalls}  x${multiplier}`, 10, 39);
                            ctx.textAlign = 'right';
                            ctx.fillStyle = tiltedHud ? '#fca5a5' : '#fcd34d';
                            ctx.fillText(rightStatus, dmdW - 10, 39);
                        }
                        ctx.restore();
                    },
                };
            }
        }

        return {
            dmdItem,
            flushItems,
            lower3dCombined,
            groundShadowItems,
            elevatedShadowItems,
            elevatedBallItems,
            bloomItems,
            entriesMap,
        };
    }

    buildElevatedItems(table, proj, cam) {
        const elevatedDrawables = [];
        const depthToCam = (x, y, z) => (x - cam.eye.x) ** 2 + (y - cam.eye.y) ** 2 + (z - cam.eye.z) ** 2;

        // Upper playfields.
        for (const up of table.upperPlayfields || []) {
            const min = up.bounds?.min || { x: 0, y: 0 };
            const max = up.bounds?.max || { x: 0, y: 0 };
            const zTop = up.z ?? 40;
            const zBot = Math.max(0, zTop - (up.thickness ?? 6));
            const alpha = clamp(up.opacity ?? 0.35, 0.08, 0.95);
            const col = parseColor(up.color || '#1e293b');
            const verts = [
                { x: min.x, y: min.y },
                { x: max.x, y: min.y },
                { x: max.x, y: max.y },
                { x: min.x, y: max.y },
            ];
            const bounds = rectFromPoints(
                verts.flatMap((v) => [proj(v.x, v.y, 0), proj(v.x, v.y, zTop)]),
                5,
            );
            elevatedDrawables.push({
                bounds,
                zSort: zTop,
                distSq: depthToCam((min.x + max.x) * 0.5, (min.y + max.y) * 0.5, zTop),
                draw: (ctx) => {
                    for (const v of verts) {
                        const p0 = proj(v.x, v.y, 0);
                        const p1 = proj(v.x, v.y, zBot);
                        if (p0.visible && p1.visible) {
                            ctx.beginPath();
                            ctx.moveTo(p0.x, p0.y);
                            ctx.lineTo(p1.x, p1.y);
                            ctx.lineWidth = 2;
                            ctx.strokeStyle = 'rgba(148, 163, 184, 0.35)';
                            ctx.stroke();
                        }
                    }
                    this.drawExtrudedPolygonItem(
                        ctx,
                        verts,
                        zBot,
                        zTop,
                        rgbaCss(col, 1.1, alpha),
                        [col[0], col[1], col[2], alpha * 0.9],
                        'rgba(226, 232, 240, 0.45)',
                        proj,
                        cam,
                    );
                },
            });
        }

        // Elevated ramps.
        for (const ramp of table.ramps || []) {
            const pts = ramp.points || [];
            if (pts.length < 2) {
                continue;
            }
            const halfW = (ramp.width ?? 34) * 0.5;
            const wallH = ramp.wallHeight ?? 18;
            const rampRgba = parseColor(ramp.color || '#38bdf8');
            const deckAlpha = ramp.transparent !== false ? 0.32 : 0.85;

            const leftPts = [];
            const rightPts = [];
            for (let i = 0; i < pts.length; i += 1) {
                let tx = 0;
                let ty = 0;
                if (i > 0) {
                    const dx = pts[i].x - pts[i - 1].x;
                    const dy = pts[i].y - pts[i - 1].y;
                    const len = Math.hypot(dx, dy) || 1;
                    tx += dx / len;
                    ty += dy / len;
                }
                if (i + 1 < pts.length) {
                    const dx = pts[i + 1].x - pts[i].x;
                    const dy = pts[i + 1].y - pts[i].y;
                    const len = Math.hypot(dx, dy) || 1;
                    tx += dx / len;
                    ty += dy / len;
                }
                const tLen = Math.hypot(tx, ty) || 1;
                const nx = -ty / tLen;
                const ny = tx / tLen;
                const z = pts[i].z ?? 0;
                leftPts.push({ x: pts[i].x - nx * halfW, y: pts[i].y - ny * halfW, z });
                rightPts.push({ x: pts[i].x + nx * halfW, y: pts[i].y + ny * halfW, z });

                if (z > 6 && (i === pts.length - 1 || i % 2 === 1)) {
                    for (const sidePt of [leftPts[i], rightPts[i]]) {
                        const b = proj(sidePt.x, sidePt.y, 0);
                        const t = proj(sidePt.x, sidePt.y, z);
                        elevatedDrawables.push({
                            bounds: rectFromPoints([b, t], 4),
                            zSort: z * 0.5,
                            distSq: depthToCam(sidePt.x, sidePt.y, z * 0.5),
                            draw: (ctx) => {
                                if (b.visible && t.visible) {
                                    ctx.beginPath();
                                    ctx.moveTo(b.x, b.y);
                                    ctx.lineTo(t.x, t.y);
                                    ctx.lineWidth = 2;
                                    ctx.strokeStyle = 'rgba(148, 163, 184, 0.42)';
                                    ctx.stroke();
                                }
                            },
                        });
                    }
                }
            }

            for (let i = 0; i + 1 < pts.length; i += 1) {
                const l0 = leftPts[i];
                const l1 = leftPts[i + 1];
                const r0 = rightPts[i];
                const r1 = rightPts[i + 1];
                const midZ = (pts[i].z + pts[i + 1].z) * 0.5;
                const midX = (pts[i].x + pts[i + 1].x) * 0.5;
                const midY = (pts[i].y + pts[i + 1].y) * 0.5;

                const segBounds = rectFromPoints(
                    [
                        proj(l0.x, l0.y, 0.3),
                        proj(r0.x, r0.y, 0.3),
                        proj(r1.x, r1.y, 0.3),
                        proj(l1.x, l1.y, 0.3),
                        proj(l0.x, l0.y, l0.z),
                        proj(r0.x, r0.y, r0.z),
                        proj(r1.x, r1.y, r1.z),
                        proj(l1.x, l1.y, l1.z),
                        proj(l0.x, l0.y, l0.z + wallH),
                        proj(r0.x, r0.y, r0.z + wallH),
                        proj(r1.x, r1.y, r1.z + wallH),
                        proj(l1.x, l1.y, l1.z + wallH),
                    ],
                    5,
                );

                elevatedDrawables.push({
                    bounds: segBounds,
                    zSort: midZ,
                    distSq: depthToCam(midX, midY, midZ),
                    draw: (ctx) => {
                        if (midZ > 4) {
                            this.drawPoly(
                                ctx,
                                [proj(l0.x, l0.y, 0.3), proj(r0.x, r0.y, 0.3), proj(r1.x, r1.y, 0.3), proj(l1.x, l1.y, 0.3)],
                                'rgba(0, 0, 0, 0.16)',
                                null,
                                0,
                            );
                        }
                        this.drawPoly(
                            ctx,
                            [
                                proj(l0.x, l0.y, l0.z),
                                proj(r0.x, r0.y, r0.z),
                                proj(r1.x, r1.y, r1.z),
                                proj(l1.x, l1.y, l1.z),
                            ],
                            rgbaCss(rampRgba, 0.9, deckAlpha),
                            rgbaCss(rampRgba, 1.15, 0.35),
                            1,
                        );
                        const railSide = rgbaCss(rampRgba, 0.65, 0.45);
                        const railRim = rgbaCss(rampRgba, 1.25, 0.95);
                        this.drawSlopedRail(ctx, l0, l1, wallH, railSide, railRim, proj);
                        this.drawSlopedRail(ctx, r0, r1, wallH, railSide, railRim, proj);
                    },
                });
            }
        }

        elevatedDrawables.sort((a, b) => (a.zSort !== b.zSort ? a.zSort - b.zSort : b.distSq - a.distSq));
        return elevatedDrawables;
    }

    destroy() {
        this.imageCache.clear();
        this.staticCanvas = null;
        this.staticCtx = null;
        this.prevFrame = null;
        this.table = null;
        this.assets = { images: {} };
    }
}

export function createPinballRenderer25D(canvas) {
    return new PinballRenderer25D(canvas);
}
