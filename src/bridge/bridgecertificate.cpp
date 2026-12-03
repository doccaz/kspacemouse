// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "bridgecertificate.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSslCertificate>

namespace {
const QString kAddress = QStringLiteral("127.51.68.120");
const int kRenewBeforeDays = 90;

QString opensslProgram()
{
    const QByteArray custom = qgetenv("KSPACEMOUSE_OPENSSL");
    return custom.isEmpty() ? QStringLiteral("openssl") : QString::fromLocal8Bit(custom);
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

/// Does the private key belong to the certificate? Compared by public key, which openssl derives from the private one.
bool keyMatches(const QSslCertificate &cert, const QString &keyPath)
{
    QProcess p;
    p.start(opensslProgram(), {QStringLiteral("pkey"), QStringLiteral("-in"), keyPath, QStringLiteral("-pubout")});
    if (!p.waitForFinished(10000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) return false;
    const QSslKey pub(p.readAllStandardOutput(), QSsl::Ec, QSsl::Pem, QSsl::PublicKey);
    return !pub.isNull() && pub.toDer() == cert.publicKey().toDer();
}

std::optional<BridgeCertificate> load(const QString &certPath, const QString &keyPath, const QDateTime &now)
{
    const QSslCertificate cert(readAll(certPath), QSsl::Pem);
    const QSslKey key(readAll(keyPath), QSsl::Ec, QSsl::Pem, QSsl::PrivateKey);
    if (cert.isNull() || key.isNull()) return std::nullopt;
    if (!cert.subjectAlternativeNames().values(QSsl::IpAddressEntry).contains(kAddress)) return std::nullopt;
    if (cert.effectiveDate() > now) return std::nullopt;                          // from the future
    if (cert.expiryDate() < now.addDays(kRenewBeforeDays)) return std::nullopt;   // expired or about to be
    if (!keyMatches(cert, keyPath)) return std::nullopt;
    return BridgeCertificate{cert, key, certPath, keyPath};
}

bool fail(QString *error, const QString &why)
{
    if (error) *error = why;
    return false;
}

bool generate(const QString &dir, const QString &certPath, const QString &keyPath, QString *error)
{
    const QString newCert = dir + QStringLiteral("/.cert.pem.new"), newKey = dir + QStringLiteral("/.key.pem.new");
    QFile::remove(newCert);
    QFile::remove(newKey);
    auto cleanup = [&] { QFile::remove(newCert); QFile::remove(newKey); };

    QProcess p;
    p.start(opensslProgram(),
            {QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"), QStringLiteral("ec"), QStringLiteral("-pkeyopt"),
             QStringLiteral("ec_paramgen_curve:prime256v1"), QStringLiteral("-nodes"), QStringLiteral("-keyout"), newKey, QStringLiteral("-out"), newCert,
             QStringLiteral("-days"), QStringLiteral("3650"), QStringLiteral("-subj"), QStringLiteral("/CN=%1/O=KSpaceMouse local bridge").arg(kAddress),
             QStringLiteral("-addext"), QStringLiteral("subjectAltName=IP:%1").arg(kAddress), QStringLiteral("-addext"),
             QStringLiteral("basicConstraints=critical,CA:FALSE"), QStringLiteral("-addext"), QStringLiteral("keyUsage=critical,digitalSignature"),
             QStringLiteral("-addext"), QStringLiteral("extendedKeyUsage=serverAuth")});
    if (!p.waitForStarted(5000)) {
        cleanup();
        return fail(error, QObject::tr("Cannot run openssl (%1): %2").arg(opensslProgram(), p.errorString()));
    }
    if (!p.waitForFinished(30000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        const QString detail = QString::fromLocal8Bit(p.readAllStandardError()).trimmed();
        cleanup();
        return fail(error, QObject::tr("openssl could not create the certificate: %1").arg(detail));
    }
    if (!QFile::setPermissions(newKey, QFile::ReadOwner | QFile::WriteOwner) || !QFile::setPermissions(newCert, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther)) {
        cleanup();
        return fail(error, QObject::tr("Cannot set permissions on the certificate files"));
    }
    // key first: a certificate must never exist without its key
    QFile::remove(keyPath);
    QFile::remove(certPath);
    if (!QFile::rename(newKey, keyPath) || !QFile::rename(newCert, certPath)) {
        cleanup();
        QFile::remove(keyPath);
        return fail(error, QObject::tr("Cannot store the certificate in %1").arg(dir));
    }
    return true;
}
} // namespace

std::optional<BridgeCertificate> BridgeCertificate::ensure(const QString &dir, QString *error, const QDateTime &now)
{
    if (!QDir().mkpath(dir)) {
        fail(error, QObject::tr("Cannot create %1").arg(dir));
        return std::nullopt;
    }
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); // 0700: the key lives here

    const QString certPath = dir + QStringLiteral("/cert.pem"), keyPath = dir + QStringLiteral("/key.pem");
    if (auto existing = load(certPath, keyPath, now)) return existing;
    if (!generate(dir, certPath, keyPath, error)) return std::nullopt;
    auto fresh = load(certPath, keyPath, QDateTime::currentDateTime());
    if (!fresh) {
        fail(error, QObject::tr("The new certificate could not be read back"));
        return std::nullopt;
    }
    return fresh;
}
