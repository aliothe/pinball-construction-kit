// Pure zero-DOM dirty-rectangle geometry and merging utilities for Canvas renderers.

export function rectFromPoints(points, pad = 0) {
    if (!points || points.length === 0) {
        return null;
    }
    let minX = Infinity;
    let minY = Infinity;
    let maxX = -Infinity;
    let maxY = -Infinity;
    let count = 0;
    for (const pt of points) {
        if (!pt || pt.visible === false || !Number.isFinite(pt.x) || !Number.isFinite(pt.y)) {
            continue;
        }
        if (pt.x < minX) minX = pt.x;
        if (pt.y < minY) minY = pt.y;
        if (pt.x > maxX) maxX = pt.x;
        if (pt.y > maxY) maxY = pt.y;
        count += 1;
    }
    if (count === 0) {
        return null;
    }
    return {
        x: minX - pad,
        y: minY - pad,
        w: Math.max(0, maxX - minX + pad * 2),
        h: Math.max(0, maxY - minY + pad * 2),
    };
}

export function expandRect(rect, pad = 0) {
    if (!rect) {
        return null;
    }
    return {
        x: rect.x - pad,
        y: rect.y - pad,
        w: Math.max(0, rect.w + pad * 2),
        h: Math.max(0, rect.h + pad * 2),
    };
}

export function clampRect(rect, maxW, maxH) {
    if (!rect || maxW <= 0 || maxH <= 0) {
        return null;
    }
    const x0 = Math.max(0, rect.x);
    const y0 = Math.max(0, rect.y);
    const x1 = Math.min(maxW, rect.x + rect.w);
    const y1 = Math.min(maxH, rect.y + rect.h);
    if (x1 <= x0 || y1 <= y0) {
        return null;
    }
    return {
        x: x0,
        y: y0,
        w: x1 - x0,
        h: y1 - y0,
    };
}

export function alignRectToDevicePixels(rect, dpr = 1, maxW = Infinity, maxH = Infinity) {
    if (!rect || rect.w <= 0 || rect.h <= 0 || dpr <= 0 || maxW <= 0 || maxH <= 0) {
        return null;
    }
    const clamped = Number.isFinite(maxW) && Number.isFinite(maxH) ? clampRect(rect, maxW, maxH) : rect;
    if (!clamped) {
        return null;
    }
    const devW = Number.isFinite(maxW) ? Math.max(1, Math.round(maxW * dpr)) : Infinity;
    const devH = Number.isFinite(maxH) ? Math.max(1, Math.round(maxH * dpr)) : Infinity;
    const dx0 = Math.max(0, Math.floor(clamped.x * dpr));
    const dy0 = Math.max(0, Math.floor(clamped.y * dpr));
    const dx1 = Math.min(devW, Math.ceil((clamped.x + clamped.w) * dpr));
    const dy1 = Math.min(devH, Math.ceil((clamped.y + clamped.h) * dpr));
    if (dx1 <= dx0 || dy1 <= dy0) {
        return null;
    }
    return {
        x: dx0 / dpr,
        y: dy0 / dpr,
        w: (dx1 - dx0) / dpr,
        h: (dy1 - dy0) / dpr,
    };
}

export function rectsIntersect(a, b, gap = 0) {
    if (!a || !b) {
        return false;
    }
    return !(
        a.x + a.w + gap <= b.x ||
        b.x + b.w + gap <= a.x ||
        a.y + a.h + gap <= b.y ||
        b.y + b.h + gap <= a.y
    );
}

export function rectUnion(a, b) {
    if (!a) {
        return b ? { x: b.x, y: b.y, w: b.w, h: b.h } : null;
    }
    if (!b) {
        return { x: a.x, y: a.y, w: a.w, h: a.h };
    }
    const x0 = Math.min(a.x, b.x);
    const y0 = Math.min(a.y, b.y);
    const x1 = Math.max(a.x + a.w, b.x + b.w);
    const y1 = Math.max(a.y + a.h, b.y + b.h);
    return {
        x: x0,
        y: y0,
        w: x1 - x0,
        h: y1 - y0,
    };
}

export function rectArea(r) {
    if (!r || r.w <= 0 || r.h <= 0) {
        return 0;
    }
    return r.w * r.h;
}

export function mergeDirtyRects(
    rects,
    {
        maxRects = 12,
        mergeGap = 8,
        viewportWidth = 400,
        viewportHeight = 800,
        dpr = 1,
        fullRedrawThreshold = 0.65,
    } = {},
) {
    const viewW = Math.max(1, viewportWidth);
    const viewH = Math.max(1, viewportHeight);
    const working = [];

    for (const r of rects || []) {
        const aligned = alignRectToDevicePixels(r, dpr, viewW, viewH);
        if (aligned) {
            working.push(aligned);
        }
    }

    if (working.length === 0) {
        return { fullRedraw: false, rects: [], areaRatio: 0 };
    }

    // Greedily merge any overlapping or nearby rectangles within mergeGap.
    let changed = true;
    while (changed) {
        changed = false;
        for (let i = 0; i < working.length; i += 1) {
            for (let j = i + 1; j < working.length; j += 1) {
                if (rectsIntersect(working[i], working[j], mergeGap)) {
                    const merged = alignRectToDevicePixels(rectUnion(working[i], working[j]), dpr, viewW, viewH);
                    working[i] = merged;
                    working.splice(j, 1);
                    changed = true;
                    break;
                }
            }
            if (changed) {
                break;
            }
        }
    }

    // Cap rectangle count by merging the pair with smallest area growth.
    const cap = Math.max(1, maxRects);
    while (working.length > cap) {
        let bestI = 0;
        let bestJ = 1;
        let bestCost = Infinity;
        for (let i = 0; i < working.length; i += 1) {
            for (let j = i + 1; j < working.length; j += 1) {
                const u = rectUnion(working[i], working[j]);
                const cost = rectArea(u) - rectArea(working[i]) - rectArea(working[j]);
                if (cost < bestCost) {
                    bestCost = cost;
                    bestI = i;
                    bestJ = j;
                }
            }
        }
        working[bestI] = alignRectToDevicePixels(rectUnion(working[bestI], working[bestJ]), dpr, viewW, viewH);
        working.splice(bestJ, 1);
    }

    let totalArea = 0;
    for (const r of working) {
        totalArea += rectArea(r);
    }
    const areaRatio = Math.min(1, totalArea / (viewW * viewH));
    if (areaRatio > fullRedrawThreshold) {
        return {
            fullRedraw: true,
            rects: [{ x: 0, y: 0, w: viewW, h: viewH }],
            areaRatio,
        };
    }

    return {
        fullRedraw: false,
        rects: working,
        areaRatio,
    };
}
