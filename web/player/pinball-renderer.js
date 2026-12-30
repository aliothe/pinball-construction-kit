// Responsive HiDPI Canvas 2D renderer for Pinball Construction Kit tables and snapshots.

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
        this.resize();
    }

    setTable(tableDef, assets = {}) {
        this.table = tableDef || null;
        this.assets = assets || { images: {} };
        this.imageCache.clear();
        this.lastTiltWarnings = 0;
        this.lastTilted = false;
        this.shakeTimer = 0;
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
        if (this.canvas.width !== targetW || this.canvas.height !== targetH) {
            this.canvas.width = targetW;
            this.canvas.height = targetH;
        }
        this.cssWidth = width;
        this.cssHeight = height;
        this.dpr = dpr;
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
        img.src = entry;
        this.imageCache.set(key, img);
        return img.complete && img.naturalWidth > 0 ? img : null;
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

        ctx.save();
        ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
        ctx.fillStyle = '#070911';
        ctx.fillRect(0, 0, this.cssWidth, this.cssHeight);

        const table = this.table;
        if (!table || !table.playfield) {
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

        let shakeX = 0;
        let shakeY = 0;
        if (this.shakeTimer > 0 && this.shakeIntensity > 0) {
            const decay = this.shakeTimer / this.shakeDuration;
            const elapsed = snapshot?.elapsedSeconds || 0;
            shakeX = Math.sin(elapsed * 95) * this.shakeIntensity * decay;
            shakeY = Math.cos(elapsed * 123) * this.shakeIntensity * decay;
        }

        ctx.translate(originX + shakeX, originY + shakeY);
        ctx.scale(scale, scale);

        // Clip to playfield bounds.
        ctx.beginPath();
        ctx.rect(0, 0, pfW, pfH);
        ctx.clip();

        this.drawBackdrop(ctx, table, pfW, pfH);
        this.drawLamps(ctx, table, snapshot);
        this.drawRollovers(ctx, table, snapshot);
        this.drawSaucers(ctx, table, snapshot);
        this.drawStaticGeometry(ctx, table);
        this.drawSlingshots(ctx, table, snapshot);
        this.drawTargets(ctx, table, snapshot);
        this.drawSpinners(ctx, table, snapshot);
        this.drawPlungers(ctx, table, snapshot);
        this.drawBumpers(ctx, table, snapshot);
        this.drawFlippers(ctx, table, snapshot);
        this.drawBalls(ctx, table, snapshot);

        if (hud?.tilted) {
            ctx.fillStyle = 'rgba(220, 38, 38, 0.14)';
            ctx.fillRect(0, 0, pfW, pfH);
        }

        ctx.restore();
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

    drawLamps(ctx, table, snapshot) {
        const lamps = snapshot?.lamps?.length ? snapshot.lamps : table.lamps || [];
        for (const lamp of lamps) {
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
    }

    drawRollovers(ctx, table, snapshot) {
        const defs = table.rollovers || [];
        const dyn = snapshot?.rollovers || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        for (let i = 0; i < defs.length; i += 1) {
            const def = defs[i];
            const state = dyn[i] || {};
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
    }

    drawSaucers(ctx, table, snapshot) {
        const defs = table.saucers || [];
        const dyn = snapshot?.saucers || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        for (let i = 0; i < defs.length; i += 1) {
            const def = defs[i];
            const state = dyn[i] || {};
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
    }

    drawStaticGeometry(ctx, table) {
        const railColor = toCssColor(table.theme?.railColor || '#B4C8E1');

        // Polyline walls.
        ctx.lineCap = 'round';
        ctx.lineJoin = 'round';
        for (const wall of table.walls || []) {
            if (!wall.polyline || wall.polyline.length < 2) {
                continue;
            }
            ctx.beginPath();
            ctx.moveTo(wall.polyline[0].x, wall.polyline[0].y);
            for (let i = 1; i < wall.polyline.length; i += 1) {
                ctx.lineTo(wall.polyline[i].x, wall.polyline[i].y);
            }
            if (wall.closed) {
                ctx.closePath();
            }
            ctx.lineWidth = 4;
            ctx.strokeStyle = toCssColor(wall.color || railColor);
            ctx.stroke();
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

    drawSlingshots(ctx, table, snapshot) {
        const defs = table.slingshots || [];
        const dyn = snapshot?.slingshots || [];
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');

        for (let i = 0; i < defs.length; i += 1) {
            const def = defs[i];
            const flash = clamp(dyn[i]?.flashIntensity || 0, 0, 1);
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
            ctx.strokeStyle = toCssColor(table.theme?.railColor || '#B4C8E1');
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
    }

    drawTargets(ctx, table, snapshot) {
        const defs = table.targets || [];
        const dyn = snapshot?.targets || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');

        for (let i = 0; i < defs.length; i += 1) {
            const def = defs[i];
            const state = dyn[i] || {};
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
    }

    drawSpinners(ctx, table, snapshot) {
        const defs = table.spinners || [];
        const dyn = snapshot?.spinners || [];
        for (let i = 0; i < defs.length; i += 1) {
            const def = defs[i];
            const state = dyn[i] || {};
            const spinAngle = state.spinAngleRad || 0;
            const halfW = (def.width || 24) * 0.5;
            const cosA = Math.cos(def.angleRad || 0);
            const sinA = Math.sin(def.angleRad || 0);
            const nx = -sinA;
            const ny = cosA;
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
            void nx;
            void ny;
            ctx.restore();
        }
    }

    drawPlungers(ctx, table, snapshot) {
        const dyn = snapshot?.plungers?.[0];
        const def = table.plunger;
        if (!def) {
            return;
        }
        const pos = dyn?.position || def.position;
        const w = dyn?.width || def.width || 24;
        const h = dyn?.height || def.height || 40;
        const pull = clamp(dyn?.pullRatio || 0, 0, 1);
        const offsetY = pull * (def.maxPullDistance || 50);
        const topY = pos.y - h * 0.5 + offsetY;
        const bottomBaseY = pos.y + h * 0.5 + (def.maxPullDistance || 50);

        ctx.save();
        // Spring coils.
        ctx.beginPath();
        const coils = 7;
        const springTop = topY + h;
        const springSpan = Math.max(8, bottomBaseY - springTop);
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
        ctx.fillRect(pos.x - w * 0.5, topY, w, Math.min(14, h * 0.4));

        ctx.fillStyle = toCssColor(table.theme?.primaryColor || '#EB4B69');
        ctx.fillRect(pos.x - w * 0.42, topY - 4, w * 0.84, 5);
        ctx.restore();
    }

    drawBumpers(ctx, table, snapshot) {
        const defs = table.bumpers || [];
        const dyn = snapshot?.bumpers || [];
        const primary = toCssColor(table.theme?.primaryColor || '#EB4B69');
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');

        for (let i = 0; i < defs.length; i += 1) {
            const def = defs[i];
            const state = dyn[i] || {};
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
    }

    drawFlippers(ctx, table, snapshot) {
        const flippers = snapshot?.flippers?.length ? snapshot.flippers : table.flippers || [];
        const accent = toCssColor(table.theme?.accentColor || '#FFCD41');
        const rail = toCssColor(table.theme?.railColor || '#B4C8E1');

        for (const f of flippers) {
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
    }

    drawBalls(ctx, table, snapshot) {
        const balls = snapshot?.balls || [];
        for (const ball of balls) {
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
    }

    destroy() {
        this.imageCache.clear();
        this.table = null;
        this.assets = { images: {} };
    }
}

export function createPinballRenderer(canvas) {
    return new PinballRenderer(canvas);
}
