// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "viewmath.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ViewMath {

namespace {
using M3 = std::array<double, 9>; // row-major

M3 mul3(const M3 &a, const M3 &b)
{
    M3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[size_t(i * 3 + j)] += a[size_t(i * 3 + k)] * b[size_t(k * 3 + j)];
    return r;
}
M3 transpose3(const M3 &a)
{
    return {a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8]};
}
double det(const M3 &a)
{
    return a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
}
bool inverse3(const M3 &a, M3 &out)
{
    const double d = det(a);
    if (std::abs(d) < 1e-12) return false;
    const double i = 1.0 / d;
    out = {(a[4] * a[8] - a[5] * a[7]) * i, (a[2] * a[7] - a[1] * a[8]) * i, (a[1] * a[5] - a[2] * a[4]) * i,
           (a[5] * a[6] - a[3] * a[8]) * i, (a[0] * a[8] - a[2] * a[6]) * i, (a[2] * a[3] - a[0] * a[5]) * i,
           (a[3] * a[7] - a[4] * a[6]) * i, (a[1] * a[6] - a[0] * a[7]) * i, (a[0] * a[4] - a[1] * a[3]) * i};
    return true;
}

/// The nearest rotation (polar factor), by Newton iteration X <- (X + X^-T) / 2. Identity for a view that has collapsed.
M3 orthonormalise(M3 x)
{
    for (int it = 0; it < 40; ++it) {
        M3 inv;
        if (!inverse3(x, inv)) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
        const M3 invT = transpose3(inv);
        double change = 0;
        for (size_t i = 0; i < 9; ++i) {
            const double n = 0.5 * (x[i] + invT[i]);
            change = std::max(change, std::abs(n - x[i]));
            x[i] = n;
        }
        if (change < 1e-14) break;
    }
    return x;
}

/// Rotation by \a rx, \a ry, \a rz degrees about the fixed x, y, z axes, applied in that order: Rz * Ry * Rx.
M3 eulerXyz(double rx, double ry, double rz)
{
    const double d2r = M_PI / 180.0;
    const double ca = std::cos(rx * d2r), sa = std::sin(rx * d2r);
    const double cb = std::cos(ry * d2r), sb = std::sin(ry * d2r);
    const double cc = std::cos(rz * d2r), sc = std::sin(rz * d2r);
    const M3 X{1, 0, 0, 0, ca, -sa, 0, sa, ca};
    const M3 Y{cb, 0, sb, 0, 1, 0, -sb, 0, cb};
    const M3 Z{cc, -sc, 0, sc, cc, 0, 0, 0, 1};
    return mul3(Z, mul3(Y, X));
}

Mat4 mul4(const Mat4 &a, const Mat4 &b)
{
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r[size_t(i * 4 + j)] += a[size_t(i * 4 + k)] * b[size_t(k * 4 + j)];
    return r;
}
Mat4 translation(double x, double y, double z)
{
    Mat4 m = identity();
    m[12] = x; m[13] = y; m[14] = z;
    return m;
}
} // namespace

namespace {
/// Update steps are measured in 60ths of a second, which is what the reference's constants assume.
double framesFor(double dtSeconds)
{
    if (!(dtSeconds > 0)) return 1.0;
    return std::clamp(dtSeconds * 60.0, 0.05, 6.0);
}
} // namespace

InputResponse sanitizeResponse(const InputResponse &r)
{
    auto fix = [](double v, double lo, double hi, double none) { return std::isfinite(v) ? std::clamp(v, lo, hi) : none; };
    return InputResponse{fix(r.deadZone, 0.0, maxDeadZone(), 0.0), fix(r.curve, minCurve(), maxCurve(), 1.0)};
}

Motion applyResponse(const Motion &raw, const InputResponse &response)
{
    const double dz = std::isfinite(response.deadZone) && response.deadZone > 0 ? response.deadZone : 0.0;
    const double c = std::isfinite(response.curve) && response.curve > 0 ? response.curve : 1.0;
    constexpr double kRefMax = 200.0; // the driver's group maximum in practice
    auto band = [dz](double v) { return std::abs(v) <= dz ? 0.0 : v - std::copysign(dz, v); };
    auto group = [&](double &a, double &b, double &d) {
        a = band(a); b = band(b); d = band(d);
        if (c == 1.0) return;
        const double m = std::sqrt(a * a + b * b + d * d);
        if (m <= 0) return;
        const double k = std::pow(m / kRefMax, c - 1.0);
        a *= k; b *= k; d *= k;
    };
    Motion r = raw;
    group(r.x, r.y, r.z);
    group(r.pitch, r.yaw, r.roll);
    return r;
}

Motion shapeMotion(const Motion &raw, const Extents &e, double dtSeconds, const Feel &feel)
{
    const double f = framesFor(dtSeconds);
    // How big the model is compared with the reference's 2x2x2 box, by its diagonal (so a flat sheet still counts).
    const double diag = std::hypot(std::hypot(e[3] - e[0], e[4] - e[1]), e[5] - e[2]);
    double ratio = diag / (2.0 * std::sqrt(3.0));
    if (!std::isfinite(ratio) || diag < 1e-9) ratio = 1.0;
    ratio = std::clamp(ratio, 1e-4, 1e4);
    const double t = f * ratio * feel.pan, r = f * feel.turn;
    return Motion{raw.x * t, raw.y * t, raw.z * t, raw.pitch * r, raw.yaw * r, raw.roll * r};
}

double zoomAmount(double pushPull, double dtSeconds, const Feel &feel)
{
    return pushPull * framesFor(dtSeconds) * feel.zoom;
}

Extents zoomExtentsBy(const Extents &visible, double amount)
{
    // About 2x a second at full deflection (350) and 60 updates a second; the reference zoomed several times faster.
    const double s = std::max(0.05, 1.0 + amount * 0.0000375);
    Extents r = visible;
    for (double &v : r) v *= s;
    return r;
}

Mat4 identity()
{
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

Mat4 transposed(const Mat4 &m)
{
    Mat4 t;
    for (size_t r = 0; r < 4; ++r)
        for (size_t c = 0; c < 4; ++c) t[c * 4 + r] = m[r * 4 + c];
    return t;
}

Layout detectLayout(const Mat4 &v)
{
    const double eps = 1e-9;
    const bool inRow = std::abs(v[12]) > eps || std::abs(v[13]) > eps || std::abs(v[14]) > eps;
    const bool inColumn = std::abs(v[3]) > eps || std::abs(v[7]) > eps || std::abs(v[11]) > eps;
    if (inRow && !inColumn) return Layout::TranslationInRow;
    if (inColumn && !inRow) return Layout::TranslationInColumn;
    return Layout::Unknown;
}

Mat4 navigate(const Mat4 &view, const Motion &m, const Extents &e, Layout layout)
{
    if (layout == Layout::TranslationInColumn) return transposed(navigate(transposed(view), m, e));
    return navigate(view, m, e);
}

double det3(const Mat4 &m)
{
    return det({m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]});
}

Mat4 navigate(const Mat4 &view, const Motion &m, const Extents &e)
{
    // The camera's orientation in world space is the transpose of the view's rotation block.
    const M3 block{view[0], view[1], view[2], view[4], view[5], view[6], view[8], view[9], view[10]};
    const M3 cam = orthonormalise(transpose3(block));

    // The puck's rotation is in camera axes; carry it to world axes.
    const M3 delta = eulerXyz(m.pitch * 0.02, m.yaw * 0.02, -m.roll * 0.02);
    const M3 world = mul3(cam, mul3(delta, transpose3(cam)));
    Mat4 rot = identity();
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) rot[size_t(r * 4 + c)] = world[size_t(r * 3 + c)];

    // Rotate about the centre of the model, then slide the view.
    const double px = (e[0] + e[3]) * 0.5, py = (e[1] + e[4]) * 0.5, pz = (e[2] + e[5]) * 0.5;
    const Mat4 about = mul4(translation(-px, -py, -pz), mul4(rot, translation(px, py, pz)));
    const Mat4 slide = translation(-m.x * 0.0005, -m.z * 0.0005, m.y * 0.0005);
    return mul4(slide, mul4(view, about));
}

Extents zoomExtents(const Extents &visible, const Motion &m)
{
    const double s = 1.0 + m.y * 0.0002;
    Extents r = visible;
    for (double &v : r) v *= s;
    return r;
}

Extents framedExtents(const Extents &e)
{
    Extents r = e;
    for (double &v : r) v *= 1.2;
    return r;
}

static std::optional<std::vector<double>> numbers(const QJsonValue &v, int count)
{
    if (!v.isArray()) return std::nullopt;
    const QJsonArray a = v.toArray();
    if (a.size() != count) return std::nullopt;
    std::vector<double> out;
    for (const QJsonValue &x : a) {
        if (!x.isDouble()) return std::nullopt;
        out.push_back(x.toDouble());
    }
    return out;
}

std::optional<Mat4> matFromJson(const QJsonValue &v)
{
    const auto n = numbers(v, 16);
    if (!n) return std::nullopt;
    Mat4 m;
    for (size_t i = 0; i < 16; ++i) m[i] = (*n)[i];
    return m;
}
std::optional<Extents> extentsFromJson(const QJsonValue &v)
{
    const auto n = numbers(v, 6);
    if (!n) return std::nullopt;
    Extents e;
    for (size_t i = 0; i < 6; ++i) e[i] = (*n)[i];
    return e;
}
QJsonArray matToJson(const Mat4 &m)
{
    QJsonArray a;
    for (double d : m) a.append(d);
    return a;
}
QJsonArray extentsToJson(const Extents &e)
{
    QJsonArray a;
    for (double d : e) a.append(d);
    return a;
}

} // namespace ViewMath
