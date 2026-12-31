// Pure 3D math and perspective camera projection utilities (no DOM dependencies).

const DEG_TO_RAD = Math.PI / 180;

export function vec3(x = 0, y = 0, z = 0) {
    return { x, y, z };
}

export function vec3Add(a, b) {
    return { x: a.x + b.x, y: a.y + b.y, z: a.z + b.z };
}

export function vec3Sub(a, b) {
    return { x: a.x - b.x, y: a.y - b.y, z: a.z - b.z };
}

export function vec3Scale(v, s) {
    return { x: v.x * s, y: v.y * s, z: v.z * s };
}

export function vec3Dot(a, b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

export function vec3Cross(a, b) {
    return {
        x: a.y * b.z - a.z * b.y,
        y: a.z * b.x - a.x * b.z,
        z: a.x * b.y - a.y * b.x,
    };
}

export function vec3Length(v) {
    return Math.hypot(v.x, v.y, v.z);
}

export function vec3Normalize(v) {
    const len = vec3Length(v);
    if (len <= 1e-12) {
        return { x: 0, y: 0, z: 0 };
    }
    return { x: v.x / len, y: v.y / len, z: v.z / len };
}

// Column-major 4x4 matrices (m[col * 4 + row]).
export function mat4Identity() {
    const m = new Float64Array(16);
    m[0] = 1;
    m[5] = 1;
    m[10] = 1;
    m[15] = 1;
    return m;
}

export function mat4Multiply(a, b) {
    const out = new Float64Array(16);
    for (let col = 0; col < 4; col += 1) {
        const b0 = b[col * 4];
        const b1 = b[col * 4 + 1];
        const b2 = b[col * 4 + 2];
        const b3 = b[col * 4 + 3];
        out[col * 4] = a[0] * b0 + a[4] * b1 + a[8] * b2 + a[12] * b3;
        out[col * 4 + 1] = a[1] * b0 + a[5] * b1 + a[9] * b2 + a[13] * b3;
        out[col * 4 + 2] = a[2] * b0 + a[6] * b1 + a[10] * b2 + a[14] * b3;
        out[col * 4 + 3] = a[3] * b0 + a[7] * b1 + a[11] * b2 + a[15] * b3;
    }
    return out;
}

export function mat4Perspective(fovRad, aspect, near, far) {
    const out = new Float64Array(16);
    const f = 1 / Math.tan(fovRad * 0.5);
    const nf = 1 / (near - far);
    out[0] = f / Math.max(1e-6, aspect);
    out[5] = f;
    out[10] = (far + near) * nf;
    out[11] = -1;
    out[14] = 2 * far * near * nf;
    return out;
}

export function mat4Ortho(left, right, bottom, top, near, far) {
    const out = new Float64Array(16);
    const rl = 1 / (right - left);
    const tb = 1 / (top - bottom);
    const fn = 1 / (far - near);
    out[0] = 2 * rl;
    out[5] = 2 * tb;
    out[10] = -2 * fn;
    out[12] = -(right + left) * rl;
    out[13] = -(top + bottom) * tb;
    out[14] = -(far + near) * fn;
    out[15] = 1;
    return out;
}

export function mat4LookAt(eye, target, up) {
    const zAxis = vec3Normalize(vec3Sub(eye, target));
    const xAxis = vec3Normalize(vec3Cross(up, zAxis));
    const yAxis = vec3Cross(zAxis, xAxis);

    const out = new Float64Array(16);
    out[0] = xAxis.x;
    out[1] = yAxis.x;
    out[2] = zAxis.x;
    out[3] = 0;

    out[4] = xAxis.y;
    out[5] = yAxis.y;
    out[6] = zAxis.y;
    out[7] = 0;

    out[8] = xAxis.z;
    out[9] = yAxis.z;
    out[10] = zAxis.z;
    out[11] = 0;

    out[12] = -vec3Dot(xAxis, eye);
    out[13] = -vec3Dot(yAxis, eye);
    out[14] = -vec3Dot(zAxis, eye);
    out[15] = 1;
    return out;
}

export function mat4Invert(m) {
    const a00 = m[0], a01 = m[1], a02 = m[2], a03 = m[3];
    const a10 = m[4], a11 = m[5], a12 = m[6], a13 = m[7];
    const a20 = m[8], a21 = m[9], a22 = m[10], a23 = m[11];
    const a30 = m[12], a31 = m[13], a32 = m[14], a33 = m[15];

    const b00 = a00 * a11 - a01 * a10;
    const b01 = a00 * a12 - a02 * a10;
    const b02 = a00 * a13 - a03 * a10;
    const b03 = a01 * a12 - a02 * a11;
    const b04 = a01 * a13 - a03 * a11;
    const b05 = a02 * a13 - a03 * a12;
    const b06 = a20 * a31 - a21 * a30;
    const b07 = a20 * a32 - a22 * a30;
    const b08 = a20 * a33 - a23 * a30;
    const b09 = a21 * a32 - a22 * a31;
    const b10 = a21 * a33 - a23 * a31;
    const b11 = a22 * a33 - a23 * a32;

    const det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
    if (!Number.isFinite(det) || Math.abs(det) <= 1e-12) {
        return null;
    }

    const invDet = 1 / det;
    const out = new Float64Array(16);
    out[0] = (a11 * b11 - a12 * b10 + a13 * b09) * invDet;
    out[1] = (a02 * b10 - a01 * b11 - a03 * b09) * invDet;
    out[2] = (a31 * b05 - a32 * b04 + a33 * b03) * invDet;
    out[3] = (a22 * b04 - a21 * b05 - a23 * b03) * invDet;

    out[4] = (a12 * b08 - a10 * b11 - a13 * b07) * invDet;
    out[5] = (a00 * b11 - a02 * b08 + a03 * b07) * invDet;
    out[6] = (a32 * b02 - a30 * b05 - a33 * b01) * invDet;
    out[7] = (a20 * b05 - a22 * b02 + a23 * b01) * invDet;

    out[8] = (a10 * b10 - a11 * b08 + a13 * b06) * invDet;
    out[9] = (a01 * b08 - a00 * b10 - a03 * b06) * invDet;
    out[10] = (a30 * b04 - a31 * b02 + a33 * b00) * invDet;
    out[11] = (a21 * b02 - a20 * b04 - a23 * b00) * invDet;

    out[12] = (a11 * b07 - a10 * b09 - a12 * b06) * invDet;
    out[13] = (a00 * b09 - a01 * b07 + a02 * b06) * invDet;
    out[14] = (a31 * b01 - a30 * b03 - a32 * b00) * invDet;
    out[15] = (a20 * b03 - a21 * b01 + a22 * b00) * invDet;
    return out;
}

function mulVec4(m, x, y, z, w) {
    return [
        m[0] * x + m[4] * y + m[8] * z + m[12] * w,
        m[1] * x + m[5] * y + m[9] * z + m[13] * w,
        m[2] * x + m[6] * y + m[10] * z + m[14] * w,
        m[3] * x + m[7] * y + m[11] * z + m[15] * w,
    ];
}

// Pinball playfield uses +X right, +Y down toward flippers, +Z up out of playfield.
// Mapping playfield (x, y, z) -> right-handed view space (x, -y, z) ensures left->right,
// top(y=0)->top, bottom(y=height)->bottom, and +Z rises upward on screen.
export function buildPinballCameraMatrices(pose, viewportWidth, viewportHeight) {
    const pitchRad = (pose.pitchDeg ?? 48) * DEG_TO_RAD;
    const yawRad = (pose.yawDeg ?? 0) * DEG_TO_RAD;
    const distance = Math.max(100, pose.distance ?? 920);
    const fovDeg = pose.fovDeg ?? 42;
    const targetX = pose.targetX ?? 200;
    const targetY = pose.targetY ?? 400;
    const targetZ = pose.targetZ ?? 0;

    const sinP = Math.sin(pitchRad);
    const cosP = Math.cos(pitchRad);
    const sinY = Math.sin(yawRad);
    const cosY = Math.cos(yawRad);

    const eye = {
        x: targetX + distance * sinP * sinY,
        y: targetY + distance * sinP * cosY,
        z: targetZ + distance * cosP,
    };

    const eyeGL = { x: eye.x, y: -eye.y, z: eye.z };
    const targetGL = { x: targetX, y: -targetY, z: targetZ };
    const upGL = {
        x: -cosP * sinY,
        y: cosP * cosY,
        z: sinP,
    };

    const viewGL = mat4LookAt(eyeGL, targetGL, upGL);
    const flipY = mat4Identity();
    flipY[5] = -1;
    const view = mat4Multiply(viewGL, flipY);

    const aspect = Math.max(1e-3, viewportWidth / Math.max(1, viewportHeight));
    const near = Math.max(10, distance * 0.05);
    const far = Math.max(near + 1000, distance * 4);
    const proj = mat4Perspective(fovDeg * DEG_TO_RAD, aspect, near, far);
    const viewProj = mat4Multiply(proj, view);
    const invViewProj = mat4Invert(viewProj);

    return { view, proj, viewProj, invViewProj, eye };
}

export function projectPointToScreen(p, viewProj, width, height) {
    const [cx, cy, cz, cw] = mulVec4(viewProj, p.x, p.y, p.z ?? 0, 1);
    if (!Number.isFinite(cw) || cw <= 1e-6) {
        return { x: 0, y: 0, depth: 1, w: cw, visible: false };
    }
    const ndcX = cx / cw;
    const ndcY = cy / cw;
    const ndcZ = cz / cw;
    return {
        x: (ndcX * 0.5 + 0.5) * width,
        y: (0.5 - ndcY * 0.5) * height,
        depth: ndcZ,
        w: cw,
        visible: ndcZ >= -1 && ndcZ <= 1,
    };
}

export function unprojectRayToPlaneZ(ndcX, ndcY, invViewProj, targetZ = 0) {
    if (!invViewProj) {
        return null;
    }
    const [nx, ny, nz, nw] = mulVec4(invViewProj, ndcX, ndcY, -1, 1);
    const [fx, fy, fz, fw] = mulVec4(invViewProj, ndcX, ndcY, 1, 1);
    if (Math.abs(nw) <= 1e-12 || Math.abs(fw) <= 1e-12) {
        return null;
    }
    const p0 = { x: nx / nw, y: ny / nw, z: nz / nw };
    const p1 = { x: fx / fw, y: fy / fw, z: fz / fw };
    const dir = vec3Sub(p1, p0);
    if (Math.abs(dir.z) <= 1e-8) {
        return null;
    }
    const t = (targetZ - p0.z) / dir.z;
    if (!Number.isFinite(t) || t < 0) {
        return null;
    }
    return {
        x: p0.x + dir.x * t,
        y: p0.y + dir.y * t,
        z: targetZ,
    };
}

export function fitPinballCameraPose(basePose, bounds, viewportWidth, viewportHeight, marginRatio = 0.05) {
    const pfW = Math.max(1, bounds?.width ?? 400);
    const pfH = Math.max(1, bounds?.height ?? 800);
    const pfDepth = Math.max(8, bounds?.depth ?? 32);
    const margin = bounds?.cabinetMargin ?? 18;
    const backRimZ = bounds?.backRimZ ?? 28;
    const frontLipZ = bounds?.frontLipZ ?? 6;
    const topZ = bounds?.topZ ?? 48;
    const headHeight = bounds?.headHeight ?? 0;
    const headDepth = bounds?.headDepth ?? 64;
    const headOverhang = bounds?.headOverhang ?? 14;

    const minDist = Math.max(420, Math.min(1800, basePose.distance ?? 920));
    const maxDist = 1800;
    const width = Math.max(1, viewportWidth);
    const height = Math.max(1, viewportHeight);
    const padX = width * marginRatio;
    const padY = height * marginRatio;

    const samplePoints = [
        vec3(-margin, -margin, -pfDepth),
        vec3(pfW + margin, -margin, -pfDepth),
        vec3(-margin, pfH + margin, -pfDepth),
        vec3(pfW + margin, pfH + margin, -pfDepth),
        vec3(-margin, -margin, backRimZ),
        vec3(pfW + margin, -margin, backRimZ),
        vec3(-margin, pfH + margin, frontLipZ),
        vec3(pfW + margin, pfH + margin, frontLipZ),
        vec3(0, 0, 0),
        vec3(pfW, 0, 0),
        vec3(0, pfH, 0),
        vec3(pfW, pfH, 0),
        vec3(pfW * 0.5, 0, topZ),
        vec3(pfW * 0.5, pfH, 0),
    ];

    if (headHeight > 0 && (basePose.pitchDeg ?? 48) >= 12) {
        const hx0 = -margin - headOverhang;
        const hx1 = pfW + margin + headOverhang;
        const hyFront = -margin;
        const hyBack = -margin - headDepth;
        const hzBot = backRimZ;
        const hzTop = backRimZ + headHeight;
        samplePoints.push(
            vec3(hx0, hyFront, hzBot),
            vec3(hx1, hyFront, hzBot),
            vec3(hx0, hyBack, hzBot),
            vec3(hx1, hyBack, hzBot),
            vec3(hx0, hyFront, hzTop),
            vec3(hx1, hyFront, hzTop),
            vec3(hx0, hyBack, hzTop),
            vec3(hx1, hyBack, hzTop),
        );
    }

    const fitsAt = (distance) => {
        const cam = buildPinballCameraMatrices({ ...basePose, distance }, width, height);
        for (const pt of samplePoints) {
            const screen = projectPointToScreen(pt, cam.viewProj, width, height);
            if (
                !screen.visible ||
                screen.x < padX ||
                screen.x > width - padX ||
                screen.y < padY ||
                screen.y > height - padY
            ) {
                return false;
            }
        }
        return true;
    };

    if (fitsAt(minDist)) {
        return { ...basePose, distance: minDist };
    }
    if (!fitsAt(maxDist)) {
        return { ...basePose, distance: maxDist };
    }

    let lo = minDist;
    let hi = maxDist;
    for (let i = 0; i < 20; i += 1) {
        const mid = (lo + hi) * 0.5;
        if (fitsAt(mid)) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    return { ...basePose, distance: Math.ceil(hi) };
}
