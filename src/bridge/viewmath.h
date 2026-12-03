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
