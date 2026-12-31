// Responsive HiDPI Canvas 2D renderer for Pinball Construction Kit tables and snapshots.

import { mergeDirtyRects, rectsIntersect } from './dirty-rects.js';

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

function toCssColor(color, alphaOverride = null) {
    if (!color) {
        return alphaOverride == null ? '#ffffff' : `rgba(255, 255, 255, ${alphaOverride})`;
    }
    if (typeof color === 'string') {
        if (alphaOverride == null) {
            return color;
        }
        if (color.startsWith('#') && (color.length === 7 || color.length === 9)) {
            const r = Number.parseInt(color.slice(1, 3), 16);
            const g = Number.parseInt(color.slice(3, 5), 16);
            const b = Number.parseInt(color.slice(5, 7), 16);
            return `rgba(${r}, ${g}, ${b}, ${alphaOverride})`;
        }
        return color;
    }
    const r = color.r ?? 255;
    const g = color.g ?? 255;
    const b = color.b ?? 255;
    const a = alphaOverride != null ? alphaOverride : (color.a ?? 255) / 255;
    return `rgba(${r}, ${g}, ${b}, ${a})`;
}

function clamp(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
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
            return [a, bTop, bBot, aOuter];
        }
    }
    return null;
}

export class PinballRenderer {
    constructor(canvas) {
        if (!canvas) {
            throw new Error('PinballRenderer requires a canvas element.');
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
    }

    getRenderStats() {
        return { ...this.renderStats };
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
        const dpr = typeof window !== 'undefined' ? Math.min(window.devicePixelRatio || 1, 3) : 1;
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

    bakeStaticLayer(table, pfW, pfH, scale, originX, originY) {
        if (!this.ensureStaticCache()) {
            return false;
        }
        const sCtx = this.staticCtx;
        sCtx.save();
        sCtx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
        sCtx.fillStyle = '#070911';
        sCtx.fillRect(0, 0, this.cssWidth, this.cssHeight);

        sCtx.translate(originX, originY);
        sCtx.scale(scale, scale);
        sCtx.beginPath();
        sCtx.rect(0, 0, pfW, pfH);
        sCtx.clip();

        this.drawBackdrop(sCtx, table, pfW, pfH);
        this.drawStaticGeometry(sCtx, table);
        sCtx.restore();

        this.staticDirty = false;
        this.renderStats.staticBakes += 1;
        return true;
    }

    buildDynamicEntries(table, snapshot, pfW, pfH, scale, originX, originY) {
        const entries = [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');
        const rail = toCssColor(table.theme?.railColor || '#B4C8E1');

        const toScreenRect = (minX, minY, maxX, maxY, padPx = 3) => {
            const x0 = clamp(minX, 0, pfW);
            const y0 = clamp(minY, 0, pfH);
            const x1 = clamp(maxX, 0, pfW);
            const y1 = clamp(maxY, 0, pfH);
            if (x1 <= x0 || y1 <= y0) {
                return null;
            }
            return {
                x: originX + x0 * scale - padPx,
                y: originY + y0 * scale - padPx,
                w: (x1 - x0) * scale + padPx * 2,
                h: (y1 - y0) * scale + padPx * 2,
            };
        };

        // 1. Lamps.
        const lamps = snapshot?.lamps?.length ? snapshot.lamps : table.lamps || [];
        for (let i = 0; i < lamps.length; i += 1) {
            const lamp = lamps[i];
            const intensity = clamp(lamp.intensity ?? 0, 0, 1);
            const r = lamp.radius || 8;
            const glowR = intensity > 0.02 ? r * (1.8 + intensity * 1.4) : r;
            const lx = lamp.position.x;
            const ly = lamp.position.y;
            entries.push({
                key: `lamp:${lamp.id ?? i}`,
                sig: `${lx},${ly},${intensity}`,
                bounds: toScreenRect(lx - glowR, ly - glowR, lx + glowR, ly + glowR, 3),
                draw: (ctx) => this.drawLampItem(ctx, lamp),
            });
        }

        // 2. Rollovers.
        const rollDefs = table.rollovers || [];
        const rollDyn = snapshot?.rollovers || [];
        for (let i = 0; i < rollDefs.length; i += 1) {
            const def = rollDefs[i];
            const state = rollDyn[i] || {};
            const flash = clamp(state.flashIntensity || (state.occupied ? 0.75 : 0), 0, 1);
            const occupied = Boolean(state.occupied);
            entries.push({
                key: `rollover:${def.id ?? i}`,
                sig: `${occupied ? 1 : 0},${flash}`,
                bounds: toScreenRect(
                    def.position.x - def.radius,
                    def.position.y - def.radius,
                    def.position.x + def.radius,
                    def.position.y + def.radius,
                    3,
                ),
                draw: (ctx) => this.drawRolloverItem(ctx, def, state, accent),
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
            const maxR = flash > 0.02 || hasBall ? def.radius * 2.0 : def.radius;
            entries.push({
                key: `saucer:${def.id ?? i}`,
                sig: `${hasBall ? 1 : 0},${flash}`,
                bounds: toScreenRect(
                    def.position.x - maxR,
                    def.position.y - maxR,
                    def.position.x + maxR,
                    def.position.y + maxR,
                    4,
                ),
                draw: (ctx) => this.drawSaucerItem(ctx, def, state, accent),
            });
        }

        // 4. Slingshots.
        const slingDefs = table.slingshots || [];
        const slingDyn = snapshot?.slingshots || [];
        for (let i = 0; i < slingDefs.length; i += 1) {
            const def = slingDefs[i];
            const state = slingDyn[i] || {};
            const flash = clamp(state.flashIntensity || 0, 0, 1);
            const minX = Math.min(def.a.x, def.b.x, def.c.x);
            const maxX = Math.max(def.a.x, def.b.x, def.c.x);
            const minY = Math.min(def.a.y, def.b.y, def.c.y);
            const maxY = Math.max(def.a.y, def.b.y, def.c.y);
            entries.push({
                key: `slingshot:${def.id ?? i}`,
                sig: `${flash}`,
                bounds: toScreenRect(minX, minY, maxX, maxY, 6),
                draw: (ctx) => this.drawSlingshotItem(ctx, def, state, primary, accent, rail),
            });
        }

        // 5. Targets.
        const targetDefs = table.targets || [];
        const targetDyn = snapshot?.targets || [];
        for (let i = 0; i < targetDefs.length; i += 1) {
            const def = targetDefs[i];
            const state = targetDyn[i] || {};
            const dropped = Boolean(state.dropped);
            const flash = clamp(state.flashIntensity || 0, 0, 1);
            const minX = Math.min(def.start.x, def.end.x);
            const maxX = Math.max(def.start.x, def.end.x);
            const minY = Math.min(def.start.y, def.end.y);
            const maxY = Math.max(def.start.y, def.end.y);
            entries.push({
                key: `target:${def.id ?? i}`,
                sig: `${dropped ? 1 : 0},${flash}`,
                bounds: toScreenRect(minX, minY, maxX, maxY, 5),
                draw: (ctx) => this.drawTargetItem(ctx, def, state, primary, accent),
            });
        }

        // 6. Spinners.
        const spinDefs = table.spinners || [];
        const spinDyn = snapshot?.spinners || [];
        for (let i = 0; i < spinDefs.length; i += 1) {
            const def = spinDefs[i];
            const state = spinDyn[i] || {};
            const spinAngle = state.spinAngleRad || 0;
            const halfW = (def.width || 24) * 0.5;
            const cosA = Math.cos(def.angleRad || 0);
            const sinA = Math.sin(def.angleRad || 0);
            const dx = Math.abs(cosA * halfW);
            const dy = Math.abs(sinA * halfW);
            entries.push({
                key: `spinner:${def.id ?? i}`,
                sig: `${spinAngle}`,
                bounds: toScreenRect(def.center.x - dx, def.center.y - dy, def.center.x + dx, def.center.y + dy, 6),
                draw: (ctx) => this.drawSpinnerItem(ctx, def, state),
            });
        }

        // 7. Plunger.
        if (table.plunger) {
            const dyn = snapshot?.plungers?.[0];
            const def = table.plunger;
            const geom = this.computePlungerGeometry(table, def, dyn);
            entries.push({
                key: 'plunger:0',
                sig: `${geom.pos.x},${geom.pos.y},${geom.pull}`,
                bounds: toScreenRect(
                    geom.pos.x - geom.w * 0.5,
                    geom.restTopY - 5,
                    geom.pos.x + geom.w * 0.5,
                    geom.bottomBaseY + 2,
                    4,
                ),
                draw: (ctx) => this.drawPlungerItem(ctx, table, def, dyn),
            });
        }

        // 8. Bumpers.
        const bumperDefs = table.bumpers || [];
        const bumperDyn = snapshot?.bumpers || [];
        for (let i = 0; i < bumperDefs.length; i += 1) {
            const def = bumperDefs[i];
            const state = bumperDyn[i] || {};
            const flash = clamp(state.flashIntensity || 0, 0, 1);
            const r = def.radius * (1 + flash * 0.12);
            const maxR = flash > 0.02 ? r * 1.9 : r;
            entries.push({
                key: `bumper:${def.id ?? i}`,
                sig: `${flash}`,
                bounds: toScreenRect(
                    def.position.x - maxR,
                    def.position.y - maxR,
                    def.position.x + maxR,
                    def.position.y + maxR,
                    4,
                ),
                draw: (ctx) => this.drawBumperItem(ctx, def, state, primary, accent),
            });
        }

        // 9. Flippers.
        const flippers = snapshot?.flippers?.length ? snapshot.flippers : table.flippers || [];
        for (let i = 0; i < flippers.length; i += 1) {
            const f = flippers[i];
            const angle = f.currentAngleRad ?? f.restAngleRad ?? 0;
            const len = f.length || 50;
            const rBase = f.baseRadius || 9;
            const rTip = f.tipRadius || 5;
            const tipX = f.pivot.x + Math.cos(angle) * len;
            const tipY = f.pivot.y + Math.sin(angle) * len;
            const padR = Math.max(rBase, rTip) + 2;
            const minX = Math.min(f.pivot.x, tipX) - padR;
            const maxX = Math.max(f.pivot.x, tipX) + padR;
            const minY = Math.min(f.pivot.y, tipY) - padR;
            const maxY = Math.max(f.pivot.y, tipY) + padR;
            entries.push({
                key: `flipper:${f.id ?? i}`,
                sig: `${f.pivot.x},${f.pivot.y},${angle}`,
                bounds: toScreenRect(minX, minY, maxX, maxY, 3),
                draw: (ctx) => this.drawFlipperItem(ctx, f, accent, rail),
            });
        }

        // 10. Balls.
        const balls = snapshot?.balls || [];
        for (let i = 0; i < balls.length; i += 1) {
            const ball = balls[i];
            const x = ball.position?.x ?? 0;
            const y = ball.position?.y ?? 0;
            const r = ball.radius || table.playfield.ballRadius || 10;
            const vx = ball.velocity?.x || 0;
            const vy = ball.velocity?.y || 0;
            const speed = Math.hypot(vx, vy);
            let minX = x - r;
            let maxX = x + r;
            let minY = y - r;
            let maxY = y + r;
            if (speed > 260) {
                const trailLen = Math.min(24, speed * 0.018);
                const tx = x - (vx / speed) * trailLen;
                const ty = y - (vy / speed) * trailLen;
                const tr = r * 0.7;
                minX = Math.min(minX, tx - tr);
                maxX = Math.max(maxX, tx + tr);
                minY = Math.min(minY, ty - tr);
                maxY = Math.max(maxY, ty + tr);
            }
            entries.push({
                key: `ball:${ball.id ?? i}`,
                sig: `${x},${y},${r},${vx},${vy}`,
                bounds: toScreenRect(minX, minY, maxX, maxY, 3),
                draw: (ctx) => this.drawBallItem(ctx, table, ball),
            });
        }

        return entries;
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
            ctx.fillStyle = '#070911';
            ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
            ctx.fillStyle = '#9aa8c7';
            ctx.font = '600 16px system-ui, sans-serif';
            ctx.textAlign = 'center';
            ctx.fillText('No table loaded', this.cssWidth * 0.5, this.cssHeight * 0.5);
            ctx.restore();
            return;
        }

        const pfW = Math.max(1, table.playfield.width);
        const pfH = Math.max(1, table.playfield.height);
        const pad = 12;
        const availW = Math.max(1, this.cssWidth - pad * 2);
        const availH = Math.max(1, this.cssHeight - pad * 2);
        const scale = Math.min(availW / pfW, availH / pfH);
        const originX = (this.cssWidth - pfW * scale) * 0.5;
        const originY = (this.cssHeight - pfH * scale) * 0.5;

        const isShaking = this.shakeTimer > 0 && this.shakeIntensity > 0;
        const tilted = Boolean(hud?.tilted);
        const entries = this.buildDynamicEntries(table, snapshot, pfW, pfH, scale, originX, originY);
        const currMap = new Map();
        for (const e of entries) {
            currMap.set(e.key, { sig: e.sig, bounds: e.bounds });
        }

        // Bake static cache if dirty (must happen before checking cache availability).
        const didRebake = this.staticDirty || !this.staticCanvas;
        let cacheReady = Boolean(this.staticCanvas && !this.staticDirty);
        if (didRebake) {
            cacheReady = this.bakeStaticLayer(table, pfW, pfH, scale, originX, originY);
        }

        const tiltedChanged = !this.prevFrame || this.prevFrame.tilted !== tilted;
        const forceFullRedraw =
            !cacheReady ||
            didRebake ||
            !this.prevFrame ||
            isShaking ||
            this.wasShaking ||
            tiltedChanged ||
            this.prevFrame.scale !== scale ||
            this.prevFrame.originX !== originX ||
            this.prevFrame.originY !== originY;

        let dirtyRects = [];
        if (!forceFullRedraw) {
            const prevMap = this.prevFrame.entriesMap;
            for (const entry of entries) {
                const prev = prevMap.get(entry.key);
                if (!prev) {
                    if (entry.bounds) dirtyRects.push(entry.bounds);
                } else if (prev.sig !== entry.sig) {
                    if (prev.bounds) dirtyRects.push(prev.bounds);
                    if (entry.bounds) dirtyRects.push(entry.bounds);
                }
            }
            for (const [key, prev] of prevMap.entries()) {
                if (!currMap.has(key) && prev.bounds) {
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
            this.prevFrame = { scale, originX, originY, tilted, entriesMap: currMap };
            this.wasShaking = isShaking;
            return;
        }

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

            if (cacheReady) {
                if (shakeX !== 0 || shakeY !== 0) {
                    ctx.fillStyle = '#070911';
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
                ctx.translate(originX + shakeX, originY + shakeY);
                ctx.scale(scale, scale);
                ctx.beginPath();
                ctx.rect(0, 0, pfW, pfH);
                ctx.clip();
            } else {
                ctx.fillStyle = '#070911';
                ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);
                ctx.translate(originX + shakeX, originY + shakeY);
                ctx.scale(scale, scale);
                ctx.beginPath();
                ctx.rect(0, 0, pfW, pfH);
                ctx.clip();
                this.drawBackdrop(ctx, table, pfW, pfH);
                this.drawStaticGeometry(ctx, table);
            }

            for (const entry of entries) {
                entry.draw(ctx);
            }

            if (tilted) {
                ctx.fillStyle = 'rgba(220, 38, 38, 0.14)';
                ctx.fillRect(0, 0, pfW, pfH);
            }
            ctx.restore();

            this.renderStats.fullRedraws += 1;
            this.renderStats.lastDirtyRectCount = 1;
            this.renderStats.lastDirtyAreaRatio = 1;
        } else {
            for (const r of merged.rects) {
                ctx.save();
                ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
                ctx.beginPath();
                ctx.rect(r.x, r.y, r.w, r.h);
                ctx.clip();

                const sx = Math.round(r.x * this.dpr);
                const sy = Math.round(r.y * this.dpr);
                const sw = Math.round(r.w * this.dpr);
                const sh = Math.round(r.h * this.dpr);
                ctx.drawImage(this.staticCanvas, sx, sy, sw, sh, r.x, r.y, r.w, r.h);

                ctx.translate(originX, originY);
                ctx.scale(scale, scale);
                ctx.beginPath();
                ctx.rect(0, 0, pfW, pfH);
                ctx.clip();

                for (const entry of entries) {
                    if (!entry.bounds || rectsIntersect(entry.bounds, r)) {
                        entry.draw(ctx);
                    }
                }
                if (tilted) {
                    ctx.fillStyle = 'rgba(220, 38, 38, 0.14)';
                    ctx.fillRect(0, 0, pfW, pfH);
                }
                ctx.restore();
            }

            this.renderStats.partialRedraws += 1;
            this.renderStats.lastDirtyRectCount = merged.rects.length;
            this.renderStats.lastDirtyAreaRatio = merged.areaRatio;
        }

        this.prevFrame = { scale, originX, originY, tilted, entriesMap: currMap };
        this.wasShaking = isShaking;
    }

    drawBackdrop(ctx, table, pfW, pfH) {
        const theme = table.theme || {};
        const bgColor = toCssColor(theme.backgroundColor || '#0E1220');
        const primary = toCssColor(theme.primaryColor || '#EB4B69', 0.1);
        const bgImage = this.resolveImage(theme.backgroundAssetKey);

        ctx.fillStyle = bgColor;
        ctx.fillRect(0, 0, pfW, pfH);

        if (bgImage) {
            ctx.save();
            ctx.globalAlpha = 0.45;
            ctx.drawImage(bgImage, 0, 0, pfW, pfH);
            ctx.restore();
        } else {
            const grad = ctx.createRadialGradient(pfW * 0.45, pfH * 0.35, 20, pfW * 0.5, pfH * 0.5, pfH * 0.7);
            grad.addColorStop(0, primary);
            grad.addColorStop(1, 'rgba(0, 0, 0, 0.35)');
            ctx.fillStyle = grad;
            ctx.fillRect(0, 0, pfW, pfH);

            // Subtle playfield grid.
            ctx.strokeStyle = 'rgba(255, 255, 255, 0.035)';
            ctx.lineWidth = 1;
            ctx.beginPath();
            for (let x = 40; x < pfW; x += 40) {
                ctx.moveTo(x, 0);
                ctx.lineTo(x, pfH);
            }
            for (let y = 40; y < pfH; y += 40) {
                ctx.moveTo(0, y);
                ctx.lineTo(pfW, y);
            }
            ctx.stroke();
        }

        // Shooter lane shading.
        if (table.plunger?.laneRect) {
            const lr = table.plunger.laneRect;
            ctx.fillStyle = 'rgba(255, 255, 255, 0.03)';
            ctx.fillRect(lr.min.x, lr.min.y, lr.max.x - lr.min.x, lr.max.y - lr.min.y);
        }

        // Drain trough indicator.
        if (table.drain?.rect) {
            const dr = table.drain.rect;
            const dGrad = ctx.createLinearGradient(0, dr.min.y, 0, dr.max.y);
            dGrad.addColorStop(0, 'rgba(239, 68, 68, 0.05)');
            dGrad.addColorStop(1, 'rgba(239, 68, 68, 0.25)');
            ctx.fillStyle = dGrad;
            ctx.fillRect(dr.min.x, dr.min.y, dr.max.x - dr.min.x, dr.max.y - dr.min.y);
        }
    }

    drawLampItem(ctx, lamp) {
        const intensity = clamp(lamp.intensity ?? 0, 0, 1);
        const r = lamp.radius || 8;
        const glowR = r * (1.8 + intensity * 1.4);
        const color = lamp.color || '#FFCD41';
        if (intensity > 0.02) {
            const grad = ctx.createRadialGradient(
                lamp.position.x,
                lamp.position.y,
                0,
                lamp.position.x,
                lamp.position.y,
                glowR
            );
            grad.addColorStop(0, toCssColor(color, 0.65 * intensity));
            grad.addColorStop(1, toCssColor(color, 0));
            ctx.fillStyle = grad;
            ctx.beginPath();
            ctx.arc(lamp.position.x, lamp.position.y, glowR, 0, Math.PI * 2);
            ctx.fill();
        }

        ctx.beginPath();
        ctx.arc(lamp.position.x, lamp.position.y, r, 0, Math.PI * 2);
        ctx.fillStyle = toCssColor(color, 0.14 + 0.86 * intensity);
        ctx.fill();
        ctx.lineWidth = 1.25;
        ctx.strokeStyle = toCssColor(color, 0.55);
        ctx.stroke();
    }

    drawLamps(ctx, table, snapshot) {
        const lamps = snapshot?.lamps?.length ? snapshot.lamps : table.lamps || [];
        for (const lamp of lamps) {
            this.drawLampItem(ctx, lamp);
        }
    }

    drawRolloverItem(ctx, def, state, accent) {
        const active = state.occupied || (state.flashIntensity || 0) > 0;
        const flash = clamp(state.flashIntensity || (state.occupied ? 0.75 : 0), 0, 1);
        ctx.save();
        ctx.beginPath();
        ctx.arc(def.position.x, def.position.y, def.radius, 0, Math.PI * 2);
        ctx.fillStyle = active ? toCssColor(accent, 0.35 + 0.45 * flash) : 'rgba(255, 255, 255, 0.08)';
        ctx.fill();
        ctx.lineWidth = 1.5;
        ctx.strokeStyle = active ? accent : 'rgba(255, 255, 255, 0.35)';
        ctx.stroke();

        // Inner rollover wire line.
        ctx.beginPath();
        ctx.moveTo(def.position.x, def.position.y - def.radius * 0.65);
        ctx.lineTo(def.position.x, def.position.y + def.radius * 0.65);
        ctx.lineWidth = 2;
        ctx.strokeStyle = active ? '#ffffff' : 'rgba(255, 255, 255, 0.55)';
        ctx.stroke();
        ctx.restore();
    }

    drawRollovers(ctx, table, snapshot) {
        const defs = table.rollovers || [];
        const dyn = snapshot?.rollovers || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        for (let i = 0; i < defs.length; i += 1) {
            this.drawRolloverItem(ctx, defs[i], dyn[i] || {}, accent);
        }
    }

    drawSaucerItem(ctx, def, state, accent) {
        const flash = clamp(state.flashIntensity || 0, 0, 1);

        ctx.save();
        if (flash > 0.02 || state.hasBall) {
            const glow = ctx.createRadialGradient(
                def.position.x,
                def.position.y,
                def.radius * 0.3,
                def.position.x,
                def.position.y,
                def.radius * 2.0
            );
            glow.addColorStop(0, toCssColor(accent, 0.55));
            glow.addColorStop(1, toCssColor(accent, 0));
            ctx.fillStyle = glow;
            ctx.beginPath();
            ctx.arc(def.position.x, def.position.y, def.radius * 2.0, 0, Math.PI * 2);
            ctx.fill();
        }

        ctx.beginPath();
        ctx.arc(def.position.x, def.position.y, def.radius, 0, Math.PI * 2);
        ctx.fillStyle = 'rgba(12, 16, 28, 0.9)';
        ctx.fill();
        ctx.lineWidth = 2.5;
        ctx.strokeStyle = state.hasBall || flash > 0 ? '#ffffff' : accent;
        ctx.stroke();

        ctx.beginPath();
        ctx.arc(def.position.x, def.position.y, def.radius * 0.55, 0, Math.PI * 2);
        ctx.strokeStyle = toCssColor(accent, 0.45);
        ctx.lineWidth = 1.25;
        ctx.stroke();
        ctx.restore();
    }

    drawSaucers(ctx, table, snapshot) {
        const defs = table.saucers || [];
        const dyn = snapshot?.saucers || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        for (let i = 0; i < defs.length; i += 1) {
            this.drawSaucerItem(ctx, defs[i], dyn[i] || {}, accent);
        }
    }

    drawStaticGeometry(ctx, table) {
        const railColor = toCssColor(table.theme?.railColor || '#B4C8E1');

        // Polyline walls (rendering flipper-feeding inlanes as tapered solid guide rails).
        ctx.lineCap = 'round';
        ctx.lineJoin = 'round';
        for (const wall of table.walls || []) {
            if (!wall.polyline || wall.polyline.length < 2) {
                continue;
            }
            const strokeCol = toCssColor(wall.color || railColor);
            const pts = wall.polyline;
            const count = wall.closed ? pts.length : pts.length - 1;
            for (let i = 0; i < count; i += 1) {
                const a = pts[i];
                const b = pts[(i + 1) % pts.length];
                const trap = buildFlipperFeedTrapezoid(a, b, table.flippers);
                if (trap) {
                    ctx.beginPath();
                    ctx.moveTo(trap[0].x, trap[0].y);
                    ctx.lineTo(trap[1].x, trap[1].y);
                    ctx.lineTo(trap[2].x, trap[2].y);
                    ctx.lineTo(trap[3].x, trap[3].y);
                    ctx.closePath();
                    ctx.fillStyle = toCssColor(wall.color || railColor, 0.45);
                    ctx.fill();
                    ctx.lineWidth = 2.5;
                    ctx.strokeStyle = strokeCol;
                    ctx.stroke();
                } else {
                    ctx.beginPath();
                    ctx.moveTo(a.x, a.y);
                    ctx.lineTo(b.x, b.y);
                    ctx.lineWidth = 4;
                    ctx.strokeStyle = strokeCol;
                    ctx.stroke();
                }
            }
        }

        // Arc walls.
        for (const arc of table.arcWalls || []) {
            const ccw = arc.endAngle < arc.startAngle;
            ctx.beginPath();
            ctx.arc(arc.center.x, arc.center.y, arc.radius, arc.startAngle, arc.endAngle, ccw);
            ctx.lineWidth = 4;
            ctx.strokeStyle = railColor;
            ctx.stroke();
        }

        // One-way gates.
        for (const gate of table.oneWayGates || []) {
            ctx.save();
            ctx.setLineDash([5, 5]);
            ctx.beginPath();
            ctx.moveTo(gate.start.x, gate.start.y);
            ctx.lineTo(gate.end.x, gate.end.y);
            ctx.lineWidth = 2;
            ctx.strokeStyle = 'rgba(148, 197, 255, 0.7)';
            ctx.stroke();
            ctx.setLineDash([]);

            const midX = (gate.start.x + gate.end.x) * 0.5;
            const midY = (gate.start.y + gate.end.y) * 0.5;
            const dir = gate.allowedDirection || { x: -1, y: 0 };
            const len = Math.hypot(dir.x, dir.y) || 1;
            const nx = dir.x / len;
            const ny = dir.y / len;
            ctx.beginPath();
            ctx.moveTo(midX - nx * 6, midY - ny * 6);
            ctx.lineTo(midX + nx * 8, midY + ny * 8);
            ctx.lineWidth = 2;
            ctx.strokeStyle = 'rgba(148, 197, 255, 0.85)';
            ctx.stroke();
            ctx.restore();
        }
    }

    drawSlingshotItem(ctx, def, state, primary, accent, railColor) {
        const flash = clamp(state.flashIntensity || 0, 0, 1);
        const verts = [def.a, def.b, def.c];
        const eIdx = (def.activeEdge ?? 0) % 3;
        const p0 = verts[eIdx];
        const p1 = verts[(eIdx + 1) % 3];

        ctx.save();
        ctx.beginPath();
        ctx.moveTo(def.a.x, def.a.y);
        ctx.lineTo(def.b.x, def.b.y);
        ctx.lineTo(def.c.x, def.c.y);
        ctx.closePath();
        ctx.fillStyle = toCssColor(primary, 0.22 + 0.45 * flash);
        ctx.fill();
        ctx.lineWidth = 2.5;
        ctx.strokeStyle = railColor;
        ctx.stroke();

        // Active kicker band.
        ctx.beginPath();
        ctx.moveTo(p0.x, p0.y);
        ctx.lineTo(p1.x, p1.y);
        ctx.lineWidth = 4 + flash * 2;
        ctx.strokeStyle = flash > 0.1 ? '#ffffff' : accent;
        ctx.stroke();
        ctx.restore();
    }

    drawSlingshots(ctx, table, snapshot) {
        const defs = table.slingshots || [];
        const dyn = snapshot?.slingshots || [];
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const rail = toCssColor(table.theme?.railColor || '#B4C8E1');

        for (let i = 0; i < defs.length; i += 1) {
            this.drawSlingshotItem(ctx, defs[i], dyn[i] || {}, primary, accent, rail);
        }
    }

    drawTargetItem(ctx, def, state, primary, accent) {
        const dropped = Boolean(state.dropped);
        const flash = clamp(state.flashIntensity || 0, 0, 1);

        ctx.save();
        ctx.beginPath();
        ctx.moveTo(def.start.x, def.start.y);
        ctx.lineTo(def.end.x, def.end.y);
        const isDrop = String(state.kind || def.kind || '').toLowerCase() === 'drop';
        if (dropped) {
            ctx.setLineDash([3, 3]);
            ctx.lineWidth = 2;
            ctx.strokeStyle = 'rgba(255, 255, 255, 0.2)';
        } else {
            ctx.lineWidth = isDrop ? 5 : 4;
            ctx.strokeStyle = flash > 0.1 ? '#ffffff' : isDrop ? '#4CE0B3' : primary || accent;
        }
        ctx.stroke();
        ctx.restore();
    }

    drawTargets(ctx, table, snapshot) {
        const defs = table.targets || [];
        const dyn = snapshot?.targets || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');

        for (let i = 0; i < defs.length; i += 1) {
            this.drawTargetItem(ctx, defs[i], dyn[i] || {}, primary, accent);
        }
    }

    drawSpinnerItem(ctx, def, state) {
        const spinAngle = state.spinAngleRad || 0;
        const halfW = (def.width || 24) * 0.5;
        const cosA = Math.cos(def.angleRad || 0);
        const sinA = Math.sin(def.angleRad || 0);
        const thickness = 1.5 + Math.abs(Math.cos(spinAngle)) * 4.5;

        ctx.save();
        ctx.beginPath();
        ctx.moveTo(def.center.x - cosA * halfW, def.center.y - sinA * halfW);
        ctx.lineTo(def.center.x + cosA * halfW, def.center.y + sinA * halfW);
        ctx.lineWidth = thickness;
        ctx.strokeStyle = Math.abs(Math.sin(spinAngle)) > 0.85 ? '#ffffff' : '#94C5FF';
        ctx.stroke();

        // Side posts.
        for (const s of [-1, 1]) {
            ctx.beginPath();
            ctx.arc(def.center.x + cosA * halfW * s, def.center.y + sinA * halfW * s, 2.5, 0, Math.PI * 2);
            ctx.fillStyle = '#E2E8F0';
            ctx.fill();
        }
        ctx.restore();
    }

    drawSpinners(ctx, table, snapshot) {
        const defs = table.spinners || [];
        const dyn = snapshot?.spinners || [];
        for (let i = 0; i < defs.length; i += 1) {
            this.drawSpinnerItem(ctx, defs[i], dyn[i] || {});
        }
    }

    computePlungerGeometry(table, def, dyn) {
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
        return { pos, w, h, pull, headH, restTopY, topY, bottomBaseY };
    }

    drawPlungerItem(ctx, table, def, dyn) {
        const { pos, w, headH, topY, bottomBaseY } = this.computePlungerGeometry(table, def, dyn);

        ctx.save();
        // Spring coils.
        ctx.beginPath();
        const coils = 7;
        const springTop = topY + headH;
        const springSpan = Math.max(6, bottomBaseY - springTop);
        for (let c = 0; c <= coils; c += 1) {
            const t = c / coils;
            const sy = springTop + springSpan * t;
            const sx = pos.x + (c % 2 === 0 ? -w * 0.28 : w * 0.28);
            if (c === 0) {
                ctx.moveTo(pos.x, springTop);
            } else {
                ctx.lineTo(sx, sy);
            }
        }
        ctx.lineWidth = 2;
        ctx.strokeStyle = '#94A3B8';
        ctx.stroke();

        // Plunger head.
        const headGrad = ctx.createLinearGradient(pos.x - w * 0.5, 0, pos.x + w * 0.5, 0);
        headGrad.addColorStop(0, '#64748B');
        headGrad.addColorStop(0.5, '#E2E8F0');
        headGrad.addColorStop(1, '#475569');
        ctx.fillStyle = headGrad;
        ctx.fillRect(pos.x - w * 0.5, topY, w, headH);

        ctx.fillStyle = toCssColor(table.theme?.primaryColor || '#EB4B69');
        ctx.fillRect(pos.x - w * 0.42, topY - 4, w * 0.84, 5);
        ctx.restore();
    }

    drawPlungers(ctx, table, snapshot) {
        const dyn = snapshot?.plungers?.[0];
        const def = table.plunger;
        if (!def) {
            return;
        }
        this.drawPlungerItem(ctx, table, def, dyn);
    }

    drawBumperItem(ctx, def, state, primary, accent) {
        const flash = clamp(state.flashIntensity || 0, 0, 1);
        const r = def.radius * (1 + flash * 0.12);

        ctx.save();
        if (flash > 0.02) {
            const glow = ctx.createRadialGradient(
                def.position.x,
                def.position.y,
                r * 0.4,
                def.position.x,
                def.position.y,
                r * 1.9
            );
            glow.addColorStop(0, toCssColor(accent, 0.75 * flash));
            glow.addColorStop(1, toCssColor(accent, 0));
            ctx.fillStyle = glow;
            ctx.beginPath();
            ctx.arc(def.position.x, def.position.y, r * 1.9, 0, Math.PI * 2);
            ctx.fill();
        }

        ctx.beginPath();
        ctx.arc(def.position.x, def.position.y, r, 0, Math.PI * 2);
        ctx.fillStyle = flash > 0.25 ? '#ffffff' : primary;
        ctx.fill();
        ctx.lineWidth = 3;
        ctx.strokeStyle = accent;
        ctx.stroke();

        ctx.beginPath();
        ctx.arc(def.position.x, def.position.y, r * 0.52, 0, Math.PI * 2);
        ctx.fillStyle = '#141B2D';
        ctx.fill();
        ctx.lineWidth = 2;
        ctx.strokeStyle = '#ffffff';
        ctx.stroke();
        ctx.restore();
    }

    drawBumpers(ctx, table, snapshot) {
        const defs = table.bumpers || [];
        const dyn = snapshot?.bumpers || [];
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');

        for (let i = 0; i < defs.length; i += 1) {
            this.drawBumperItem(ctx, defs[i], dyn[i] || {}, primary, accent);
        }
    }

    drawFlipperItem(ctx, f, accent, rail) {
        const angle = f.currentAngleRad ?? f.restAngleRad ?? 0;
        const len = f.length || 50;
        const rBase = f.baseRadius || 9;
        const rTip = f.tipRadius || 5;
        const tipX = f.pivot.x + Math.cos(angle) * len;
        const tipY = f.pivot.y + Math.sin(angle) * len;
        const perpX = -Math.sin(angle);
        const perpY = Math.cos(angle);

        ctx.save();
        ctx.beginPath();
        ctx.moveTo(f.pivot.x + perpX * rBase, f.pivot.y + perpY * rBase);
        ctx.lineTo(tipX + perpX * rTip, tipY + perpY * rTip);
        ctx.arc(tipX, tipY, rTip, angle + Math.PI * 0.5, angle - Math.PI * 0.5, true);
        ctx.lineTo(f.pivot.x - perpX * rBase, f.pivot.y - perpY * rBase);
        ctx.arc(f.pivot.x, f.pivot.y, rBase, angle - Math.PI * 0.5, angle + Math.PI * 0.5, true);
        ctx.closePath();

        ctx.fillStyle = '#F8FAFC';
        ctx.fill();
        ctx.lineWidth = 2.2;
        ctx.strokeStyle = accent;
        ctx.stroke();

        // Pivot pin.
        ctx.beginPath();
        ctx.arc(f.pivot.x, f.pivot.y, rBase * 0.45, 0, Math.PI * 2);
        ctx.fillStyle = rail;
        ctx.fill();
        ctx.restore();
    }

    drawFlippers(ctx, table, snapshot) {
        const flippers = snapshot?.flippers?.length ? snapshot.flippers : table.flippers || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const rail = toCssColor(table.theme?.railColor || '#B4C8E1');

        for (const f of flippers) {
            this.drawFlipperItem(ctx, f, accent, rail);
        }
    }

    drawBallItem(ctx, table, ball) {
        const { x, y } = ball.position;
        const r = ball.radius || table.playfield.ballRadius || 10;
        const speed = Math.hypot(ball.velocity?.x || 0, ball.velocity?.y || 0);

        ctx.save();
        // Subtle motion trail at high speed.
        if (speed > 260) {
            const vx = ball.velocity.x / speed;
            const vy = ball.velocity.y / speed;
            const trailLen = Math.min(24, speed * 0.018);
            const trailGrad = ctx.createLinearGradient(x, y, x - vx * trailLen, y - vy * trailLen);
            trailGrad.addColorStop(0, 'rgba(226, 232, 240, 0.35)');
            trailGrad.addColorStop(1, 'rgba(226, 232, 240, 0)');
            ctx.strokeStyle = trailGrad;
            ctx.lineWidth = r * 1.3;
            ctx.lineCap = 'round';
            ctx.beginPath();
            ctx.moveTo(x, y);
            ctx.lineTo(x - vx * trailLen, y - vy * trailLen);
            ctx.stroke();
        }

        // Metallic pinball gradient.
        const grad = ctx.createRadialGradient(x - r * 0.32, y - r * 0.32, r * 0.12, x, y, r);
        grad.addColorStop(0, '#FFFFFF');
        grad.addColorStop(0.35, '#CBD5E1');
        grad.addColorStop(0.8, '#64748B');
        grad.addColorStop(1, '#1E293B');
        ctx.fillStyle = grad;
        ctx.beginPath();
        ctx.arc(x, y, r, 0, Math.PI * 2);
        ctx.fill();
        ctx.restore();
    }

    drawBalls(ctx, table, snapshot) {
        const balls = snapshot?.balls || [];
        for (const ball of balls) {
            this.drawBallItem(ctx, table, ball);
        }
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

export function createPinballRenderer(canvas) {
    return new PinballRenderer(canvas);
}
