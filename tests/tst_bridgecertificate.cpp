// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "bridgecertificate.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSslCertificate>
#include <QTemporaryDir>
#include <QTest>

class TstBridgeCertificate : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void createsACertificateForTheBridgeAddress()
    {
        QTemporaryDir dir;
        QString err;
        const auto c = BridgeCertificate::ensure(dir.filePath(QStringLiteral("bridge")), &err);
        QVERIFY2(c, qPrintable(err));
        QVERIFY(!c->certificate.isNull());
        QVERIFY(!c->key.isNull());
        // It must name the address web apps connect to, in the field browsers actually check.
        const auto sans = c->certificate.subjectAlternativeNames();
        QVERIFY(sans.values(QSsl::IpAddressEntry).contains(QStringLiteral("127.51.68.120")));
        QVERIFY(c->certificate.expiryDate() > QDateTime::currentDateTime().addYears(5));
        QVERIFY(c->certificate.effectiveDate() <= QDateTime::currentDateTime());
        QVERIFY(!c->certificate.isBlacklisted());
        QCOMPARE(c->key.algorithm(), QSsl::Ec);
        QVERIFY(QFileInfo::exists(c->certPath));
    }

    void keepsThePrivateKeyPrivate()
    {
        QTemporaryDir dir;
        const auto c = BridgeCertificate::ensure(dir.filePath(QStringLiteral("bridge")));
        QVERIFY(c);
        const QFile::Permissions keyPerms = QFile::permissions(c->keyPath);
        QVERIFY(keyPerms & QFile::ReadOwner);
        QVERIFY(!(keyPerms & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther)));
        const QFile::Permissions dirPerms = QFileInfo(c->keyPath).dir().exists() ? QFile::permissions(QFileInfo(c->keyPath).absolutePath()) : QFile::Permissions();
        QVERIFY(!(dirPerms & (QFile::ReadGroup | QFile::ReadOther | QFile::ExeGroup | QFile::ExeOther)));
    }

    void reusesWhatIsAlreadyThere()
    {
        QTemporaryDir dir;
        const QString d = dir.filePath(QStringLiteral("bridge"));
        const auto a = BridgeCertificate::ensure(d);
        const auto b = BridgeCertificate::ensure(d);
        QVERIFY(a && b);
        QCOMPARE(a->certificate.serialNumber(), b->certificate.serialNumber());
        QCOMPARE(a->certificate.toPem(), b->certificate.toPem());
    }

    void makesANewOneWhenTheKeyIsGone()
    {
        QTemporaryDir dir;
        const QString d = dir.filePath(QStringLiteral("bridge"));
        const auto a = BridgeCertificate::ensure(d);
        QVERIFY(a);
        QVERIFY(QFile::remove(a->keyPath));
        const auto b = BridgeCertificate::ensure(d);
        QVERIFY(b);
        QVERIFY(a->certificate.toPem() != b->certificate.toPem());
        QVERIFY(QFileInfo::exists(b->keyPath));
    }

    void makesANewOneWhenTheFilesAreGarbage()
    {
        QTemporaryDir dir;
        const QString d = dir.filePath(QStringLiteral("bridge"));
        const auto a = BridgeCertificate::ensure(d);
        QVERIFY(a);
        QFile f(a->certPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("this is not a certificate");
        f.close();
        const auto b = BridgeCertificate::ensure(d);
        QVERIFY(b);
        QVERIFY(!b->certificate.isNull());
    }

    void makesANewOneWhenTheKeyDoesNotBelongToTheCertificate()
    {
        QTemporaryDir dirA, dirB;
        const auto a = BridgeCertificate::ensure(dirA.filePath(QStringLiteral("x")));
        const auto b = BridgeCertificate::ensure(dirB.filePath(QStringLiteral("x")));
        QVERIFY(a && b);
        // plant B's key next to A's certificate
        QVERIFY(QFile::remove(a->keyPath));
        QVERIFY(QFile::copy(b->keyPath, a->keyPath));
        const auto c = BridgeCertificate::ensure(dirA.filePath(QStringLiteral("x")));
        QVERIFY(c);
        QVERIFY(c->certificate.toPem() != a->certificate.toPem()); // replaced, not served with a mismatched key
    }

    void renewsAnExpiringCertificate()
    {
        QTemporaryDir dir;
        const QString d = dir.filePath(QStringLiteral("bridge"));
        const auto a = BridgeCertificate::ensure(d);
        QVERIFY(a);
        const QDateTime nearEnd = a->certificate.expiryDate().addDays(-30); // inside the renewal window
        const auto b = BridgeCertificate::ensure(d, nullptr, nearEnd);
        QVERIFY(b);
        QVERIFY(a->certificate.toPem() != b->certificate.toPem());
        const auto stillFine = BridgeCertificate::ensure(d, nullptr, a->certificate.effectiveDate().addYears(1));
        QVERIFY(stillFine);
    }

    void aCertificateFromTheFutureIsNotTrusted()
    {
        QTemporaryDir dir;
        const QString d = dir.filePath(QStringLiteral("bridge"));
        const auto a = BridgeCertificate::ensure(d);
        QVERIFY(a);
        // a clock far in the past: the certificate is "not yet valid", so make a fresh one rather than serve it
        const auto b = BridgeCertificate::ensure(d, nullptr, a->certificate.effectiveDate().addYears(-3));
        QVERIFY(b);
        QVERIFY(a->certificate.toPem() != b->certificate.toPem());
    }

    void failsCleanlyWhenOpensslIsMissing()
    {
        QTemporaryDir dir;
        qputenv("KSPACEMOUSE_OPENSSL", "/nonexistent/openssl");
        QString err;
        const auto c = BridgeCertificate::ensure(dir.filePath(QStringLiteral("bridge")), &err);
        qunsetenv("KSPACEMOUSE_OPENSSL");
        QVERIFY(!c);
        QVERIFY(!err.isEmpty());
        // and nothing half-written is left to be mistaken for a certificate later
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("bridge/cert.pem"))));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("bridge/key.pem"))));
    }

    void failsCleanlyWhenTheDirectoryCannotBeCreated()
    {
        QString err;
        const auto c = BridgeCertificate::ensure(QStringLiteral("/proc/nope/bridge"), &err);
        QVERIFY(!c);
        QVERIFY(!err.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstBridgeCertificate)
#include "tst_bridgecertificate.moc"
