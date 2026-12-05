// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonArray>
#include <array>
#include <optional>

/// How a web CAD view moves when the puck does. The browser owns the camera: we read its 4x4 view matrix (16 numbers,
/// row-major, row-vector convention, translation in the last row), move it, and write it back.
namespace ViewMath {

using Mat4 = std::array<double, 16>;
using Extents = std::array<double, 6>; ///< min x,y,z then max x,y,z

/// Puck deflection in the web CAD's naming: x right, y push/pull (this one zooms an orthographic view), z lift (up/down),
/// pitch/yaw/roll about x/y/z. Raw values are about +-350. See BridgeController::fromDevice for the spacenavd mapping.
struct Motion {
    double x = 0, y = 0, z = 0, pitch = 0, yaw = 0, roll = 0;
};

/// Where a page keeps the translation among the 16 numbers. The two layouts are transposes of each other.
enum class Layout {
    Unknown,              ///< cannot tell (no translation, or translation in both): treated as TranslationInRow
    TranslationInRow,     ///< elements 12-14, as in the reference bridge and Onshape's client
    TranslationInColumn,  ///< elements 3, 7 and 11, as the DRIFT//LOCK game keeps its camera
};

/// The user's own speed adjustments (1 = as designed).
struct Feel {
    double pan = 1;  ///< sliding the view (and push/pull when the camera moves)
    double turn = 1; ///< tilting, twisting, rolling
    double zoom = 1; ///< zooming an orthographic view
};

/// How the raw deflection is shaped before anything else, as 3Dconnexion's own driver does it (decompiled): first a
/// subtractive dead zone on each axis (|v| <= deadZone gives 0, otherwise v moves toward zero by deadZone, so there is no
/// jump), then a power curve on the length of each 3-axis group. The default changes nothing.
struct InputResponse {
    double deadZone = 0; ///< raw units (the device reaches about +-350); 0 = none
    double curve = 1;    ///< 1 = linear; above 1 softens small deflections, below 1 sharpens them
    bool operator==(const InputResponse &o) const { return deadZone == o.deadZone && curve == o.curve; }
};
inline double maxDeadZone() { return 100; }
inline double minCurve() { return 0.5; }
inline double maxCurve() { return 3.0; }
/// Each value pulled into range; anything that is not a number means "none".
InputResponse sanitizeResponse(const InputResponse &r);
/// The dead zone, then the curve, on the translation (x, y, z) and rotation (pitch, yaw, roll) groups separately.
/// The curve works on the group's length with a reference maximum of 200 raw units, and keeps rising above it.
Motion applyResponse(const Motion &raw, const InputResponse &response);

/// Puck deflection turned into this frame's step. The reference maths moves a fixed amount per update, which only suits
/// models about two units across and a steady 60 updates a second; here translation follows the size of the model and
/// every step follows the time since the last one, so a small part or a slow page does not make the view leap.
/// \a dtSeconds is the time since the previous update (limited to a sane range).
Motion shapeMotion(const Motion &raw, const Extents &modelExtents, double dtSeconds, const Feel &feel);
/// How much an orthographic view should zoom this step, from the push/pull deflection (see zoomExtentsBy).
double zoomAmount(double pushPull, double dtSeconds, const Feel &feel);
/// Grow (positive) or shrink (negative) the visible extents by \a amount.
Extents zoomExtentsBy(const Extents &visible, double amount);

Mat4 identity();
Mat4 transposed(const Mat4 &m);
/// Look at where the translation sits. A camera exactly at the origin gives nothing away.
Layout detectLayout(const Mat4 &view);
double det3(const Mat4 &m); ///< determinant of the upper-left 3x3

/// The view after one frame of motion: translate in camera space, rotate about the middle of the model.
/// The camera's rotation is re-orthonormalised each frame so rounding errors never accumulate into skew.
Mat4 navigate(const Mat4 &view, const Motion &m, const Extents &modelExtents);
/// The same for a page that lays its matrix out as \a layout; the result is in that layout too.
Mat4 navigate(const Mat4 &view, const Motion &m, const Extents &modelExtents, Layout layout);

/// Orthographic views zoom by growing/shrinking the visible extents instead of moving the camera.
Extents zoomExtents(const Extents &visible, const Motion &m);
/// What a button press frames: the model box with some air around it.
Extents framedExtents(const Extents &modelExtents);

std::optional<Mat4> matFromJson(const QJsonValue &v);
std::optional<Extents> extentsFromJson(const QJsonValue &v);
QJsonArray matToJson(const Mat4 &m);
QJsonArray extentsToJson(const Extents &e);

} // namespace ViewMath
