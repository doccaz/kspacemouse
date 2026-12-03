// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QDateTime>
#include <QSslCertificate>
#include <QSslKey>
#include <QString>
#include <optional>

/// The certificate the bridge serves: self-signed, for the address web apps connect to (127.51.68.120), kept in the
/// user's own data directory. Browsers need to be told once to accept it.
struct BridgeCertificate {
    QSslCertificate certificate;
    QSslKey key;
    QString certPath, keyPath;

    /// Load the certificate in \a dir, or make a new one when it is missing, unreadable, not for this key, not yet valid
    /// or close to expiring. \a now exists for tests. On failure returns nullopt and puts the reason in \a error.
    static std::optional<BridgeCertificate> ensure(const QString &dir, QString *error = nullptr, const QDateTime &now = QDateTime::currentDateTime());
};
