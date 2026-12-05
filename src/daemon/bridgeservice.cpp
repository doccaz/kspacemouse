// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "bridgeservice.h"

#include "bridgecertificate.h"
#include "bridgecontroller.h"

#include <QDir>
#include <algorithm>
#include <cmath>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QLoggingCategory>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(bridgeLog, "kspacemouse.bridge")

namespace {
const int kMaxEntries = 32;
const int kMaxName = 64;

QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &x : v.toArray())
        if (x.isString()) out << x.toString();
    return out;
}
} // namespace

QString BridgeService::defaultSettingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kspacemouse/bridge.json");
}

QString BridgeService::defaultCertificateDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/kspacemouse/bridge");
}

QStringList BridgeService::defaultOrigins()
{
    return BridgeServerConfig().allowedOrigins;
}

QStringList BridgeService::defaultClients()
{
    return BridgeServerConfig().allowedClients;
}

ViewMath::Feel BridgeService::sanitizeFeel(const ViewMath::Feel &f)
{
    auto fix = [](double v) { return std::isfinite(v) ? std::clamp(v, minFeel(), maxFeel()) : 1.0; };
    return ViewMath::Feel{fix(f.pan), fix(f.turn), fix(f.zoom)};
}

namespace {
struct Suggestion {
    const char *application, *context, *category, *id;
    int button;
};
// Button one only: the second button keeps resetting the view, as the Windows driver keeps "Fit" on the SpaceMouse Wireless's.
const Suggestion kSuggestions[] = {
    {"Onshape", "Part Studio", "Part Studio", "newSketch", 0},
    {"Onshape", "Sketch", "Sketch", "DIMENSION", 0},
    {"Onshape", "Assembly", "Assembly", "insertPartOrAssembly", 0},
};

bool treeHasCommand(const QJsonObject &tree, const QString &category, const QString &id)
{
    for (const QJsonValue &cv : tree.value(QStringLiteral("categories")).toArray()) {
        if (cv.toObject().value(QStringLiteral("name")).toString() != category) continue;
        for (const QJsonValue &v : cv.toObject().value(QStringLiteral("commands")).toArray())
            if (v.toObject().value(QStringLiteral("id")).toString() == id) return true;
    }
    return false;
}
} // namespace

QStringList BridgeService::suggestedApplications()
{
    QStringList apps;
    for (const Suggestion &s : kSuggestions)
        if (!apps.contains(QString::fromLatin1(s.application))) apps << QString::fromLatin1(s.application);
    return apps;
}

bool BridgeService::applySuggestions(const QString &application)
{
    const QJsonObject tree = m_commandCache.value(application).toObject();
    bool changed = false;
    for (const Suggestion &s : kSuggestions) {
        if (application != QLatin1String(s.application)) continue;
        const QString category = QString::fromLatin1(s.category), id = QString::fromLatin1(s.id);
        if (!treeHasCommand(tree, category, id)) continue; // never suggest a command the page does not offer
        changed = m_buttons.set(application, QString::fromLatin1(s.context), s.button, CommandRef{category, id}) || changed;
    }
    return changed;
}

bool BridgeService::useSuggestedButtons(const QString &application)
{
    if (!applySuggestions(application)) return false;
    if (m_server) m_server->setButtonBindings(m_buttons);
    save();
    Q_EMIT changed();
    return true;
}

void BridgeService::seedSuggestions(const QString &application)
{
    if (!suggestedApplications().contains(application) || m_seeded.contains(application)) return;
    bool didSomething = false;
    if (m_buttons.hasApplication(application)) {
        didSomething = true; // the user already chose buttons for it: nothing to add, and nothing to add later
    } else if (applySuggestions(application)) {
        if (m_server) m_server->setButtonBindings(m_buttons);
        didSomething = true;
    }
    if (!didSomething) return; // its command list did not have what we would suggest: try again with a later one
    m_seeded << application;
    save();
    Q_EMIT changed();
}

QJsonObject BridgeService::sanitizeTreeJson(const QJsonObject &tree)
{
    QJsonArray cats;
    int total = 0;
    for (const QJsonValue &cv : tree.value(QStringLiteral("categories")).toArray()) {
        if (!cv.isObject() || cats.size() >= CommandTree::maxCategories()) continue;
        const QJsonObject c = cv.toObject();
        const QString name = c.value(QStringLiteral("name")).toString();
        if (name.isEmpty() || name.size() > 200) continue;
        QJsonArray cmds;
        for (const QJsonValue &v : c.value(QStringLiteral("commands")).toArray()) {
            if (!v.isObject() || total >= CommandTree::maxCommands()) continue;
            const QString id = v.toObject().value(QStringLiteral("id")).toString(), label = v.toObject().value(QStringLiteral("label")).toString();
            if (id.isEmpty() || label.isEmpty() || id.size() > 200 || label.size() > 200) continue;
            cmds.append(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("label"), label}});
            ++total;
        }
        cats.append(QJsonObject{{QStringLiteral("name"), name}, {QStringLiteral("commands"), cmds}});
    }
    if (cats.isEmpty()) return {};
    return QJsonObject{{QStringLiteral("activeSet"), tree.value(QStringLiteral("activeSet")).toString().left(200)}, {QStringLiteral("categories"), cats}};
}

void BridgeService::loadCommandCache()
{
    m_commandCache = {};
    QFile f(commandCachePath());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const QJsonObject all = doc.object();
    int apps = 0;
    for (auto it = all.begin(); it != all.end() && apps < kMaxEntries; ++it) {
        if (it.key().isEmpty() || it.key().size() > kMaxName || !it.value().isObject()) continue;
        const QJsonObject clean = sanitizeTreeJson(it.value().toObject());
        if (clean.isEmpty()) continue;
        m_commandCache.insert(it.key(), clean);
        ++apps;
    }
}

void BridgeService::saveCommandCache() const
{
    QDir().mkpath(QFileInfo(commandCachePath()).absolutePath());
    QSaveFile f(commandCachePath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(m_commandCache).toJson(QJsonDocument::Compact));
    f.commit();
}

void BridgeService::rememberCommands(const QString &application, const QJsonObject &tree)
{
    const QJsonObject clean = sanitizeTreeJson(tree);
    if (application.isEmpty() || application.size() > kMaxName || clean.isEmpty()) return;
    if (m_commandCache.value(application).toObject() != clean) {
        if (!m_commandCache.contains(application) && m_commandCache.size() >= kMaxEntries) return;
        m_commandCache.insert(application, clean);
        saveCommandCache();
        Q_EMIT changed();
    }
    seedSuggestions(application);
}

bool BridgeService::setButton(const QString &application, const QString &context, int button, const CommandRef &command)
{
    if (!m_buttons.set(application, context, button, command)) return false;
    if (m_server) m_server->setButtonBindings(m_buttons);
    save();
    Q_EMIT changed();
    return true;
}

bool BridgeService::clearButton(const QString &application, const QString &context, int button)
{
    if (!m_buttons.clear(application, context, button)) return false;
    if (m_server) m_server->setButtonBindings(m_buttons);
    save();
    Q_EMIT changed();
    return true;
}

QStringList BridgeService::sanitizeOrigins(const QStringList &origins)
{
    static const QRegularExpression valid(QStringLiteral("^https://([a-z0-9]([a-z0-9.-]*[a-z0-9])?)(:([0-9]{1,5}))?$"));
    QStringList out;
    for (const QString &raw : origins) {
        const QString o = raw.trimmed().toLower();
        const auto m = valid.match(o);
        if (!m.hasMatch() || o.size() > 253) continue;
        if (!m.captured(4).isEmpty()) {
            const int port = m.captured(4).toInt();
            if (port < 1 || port > 65535) continue;
        }
        if (!out.contains(o)) out << o;
        if (out.size() == kMaxEntries) break;
    }
    return out;
}

QStringList BridgeService::sanitizeClients(const QStringList &names)
{
    QStringList out;
    for (const QString &raw : names) {
        const QString n = raw.trimmed();
        if (n.isEmpty() || n.size() > kMaxName) continue;
        if (!out.contains(n)) out << n;
        if (out.size() == kMaxEntries) break;
    }
    return out;
}

BridgeService::BridgeService(DaemonCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_settingsPath(defaultSettingsPath()), m_certDir(defaultCertificateDir()), m_origins(defaultOrigins()), m_clients(defaultClients())
{
    m_retry.setInterval(30000);
    m_retry.setSingleShot(false);
    connect(&m_retry, &QTimer::timeout, this, [this] {
        if (m_enabled && m_state == State::Failed) startServer();
    });
    connect(core, &DaemonCore::motion, this, [this](int x, int y, int z, int rx, int ry, int rz, int) {
        if (m_server) m_server->motion(BridgeController::fromDevice(x, y, z, rx, ry, rz));
    });
    connect(core, &DaemonCore::button, this, [this](int n, bool pressed) {
        if (m_server) m_server->button(n, pressed);
    });
}

BridgeService::~BridgeService()
{
    stopServer();
}

QString BridgeService::stateName() const
{
    switch (m_state) {
    case State::Off: return QStringLiteral("off");
    case State::Listening: return QStringLiteral("listening");
    case State::Failed: return QStringLiteral("failed");
    }
    return QStringLiteral("off");
}

QString BridgeService::url() const
{
    return QStringLiteral("https://%1:%2").arg(m_address.toString()).arg(port());
}

void BridgeService::load()
{
    m_enabled = false;
    m_origins = defaultOrigins();
    m_clients = defaultClients();
    m_feel = ViewMath::Feel{};
    m_response = ViewMath::InputResponse{};
    m_buttons = ButtonBindings();
    m_seeded.clear();
    loadCommandCache();
    QFile f(m_settingsPath);
    if (f.exists()) {
        QJsonParseError err;
        const QJsonDocument doc = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll(), &err) : QJsonDocument();
        if (!doc.isObject()) {
            qWarning("bridge: %s is not usable, using defaults", qPrintable(m_settingsPath));
        } else {
            const QJsonObject o = doc.object();
            m_enabled = o.value(QStringLiteral("enabled")).toBool(false);
            if (o.value(QStringLiteral("allowedOrigins")).isArray()) m_origins = sanitizeOrigins(strings(o.value(QStringLiteral("allowedOrigins"))));
            if (o.value(QStringLiteral("allowedClients")).isArray()) m_clients = sanitizeClients(strings(o.value(QStringLiteral("allowedClients"))));
            const QJsonObject feel = o.value(QStringLiteral("feel")).toObject();
            auto num = [&](const char *key) { const QJsonValue v = feel.value(QLatin1String(key)); return v.isDouble() ? v.toDouble() : 1.0; };
            m_feel = sanitizeFeel(ViewMath::Feel{num("pan"), num("turn"), num("zoom")});
            const QJsonObject resp = o.value(QStringLiteral("response")).toObject();
            const QJsonValue dz = resp.value(QStringLiteral("deadZone")), cv = resp.value(QStringLiteral("curve"));
            m_response = ViewMath::sanitizeResponse(ViewMath::InputResponse{dz.isDouble() ? dz.toDouble() : 0.0, cv.isDouble() ? cv.toDouble() : 1.0});
            m_buttons = ButtonBindings::fromJson(o.value(QStringLiteral("buttons")).toObject());
            for (const QString &app : strings(o.value(QStringLiteral("seededDefaults")))) if (!app.isEmpty() && app.size() <= kMaxName && !m_seeded.contains(app) && m_seeded.size() < kMaxEntries) m_seeded << app;
        }
    }
    if (m_enabled) startServer();
    Q_EMIT changed();
}

void BridgeService::save() const
{
    QDir().mkpath(QFileInfo(m_settingsPath).absolutePath());
    QSaveFile f(m_settingsPath);
    if (!f.open(QIODevice::WriteOnly)) {
        qWarning("bridge: cannot save %s: %s", qPrintable(m_settingsPath), qPrintable(f.errorString()));
        return;
    }
    const QJsonObject o{{QStringLiteral("version"), 1},
                        {QStringLiteral("enabled"), m_enabled},
                        {QStringLiteral("allowedOrigins"), QJsonArray::fromStringList(m_origins)},
                        {QStringLiteral("allowedClients"), QJsonArray::fromStringList(m_clients)},
                        {QStringLiteral("buttons"), m_buttons.toJson()},
                        {QStringLiteral("seededDefaults"), QJsonArray::fromStringList(m_seeded)},
                        {QStringLiteral("feel"), QJsonObject{{QStringLiteral("pan"), m_feel.pan}, {QStringLiteral("turn"), m_feel.turn}, {QStringLiteral("zoom"), m_feel.zoom}}},
                        {QStringLiteral("response"), QJsonObject{{QStringLiteral("deadZone"), m_response.deadZone}, {QStringLiteral("curve"), m_response.curve}}}};
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!f.commit()) qWarning("bridge: cannot save %s: %s", qPrintable(m_settingsPath), qPrintable(f.errorString()));
}

void BridgeService::setEnabled(bool on)
{
    if (on == m_enabled && (on == (m_state != State::Off))) return;
    m_enabled = on;
    save();
    if (on) {
        startServer();
    } else {
        m_retry.stop();
        stopServer();
        m_error.clear();
        m_state = State::Off;
        Q_EMIT changed();
    }
}

void BridgeService::fail(const QString &why)
{
    m_server.reset();
    m_state = State::Failed;
    m_error = why;
    if (m_enabled) m_retry.start();
    Q_EMIT changed();
}

void BridgeService::stopServer()
{
    m_server.reset();
}

void BridgeService::startServer()
{
    m_server.reset();
    QString err;
    const auto cert = BridgeCertificate::ensure(m_certDir, &err);
    if (!cert) return fail(err);

    BridgeServerConfig cfg;
    cfg.address = m_address;
    cfg.port = m_port;
    cfg.certificate = cert->certificate;
    cfg.key = cert->key;
    cfg.allowedOrigins = m_origins;
    cfg.allowedClients = m_clients;
    cfg.feel = m_feel;
    cfg.response = response();
    cfg.buttons = m_buttons;
    auto server = std::make_unique<BridgeServer>(cfg);
    if (!server->start(&err)) return fail(err);
    connect(server.get(), &BridgeServer::clientsChanged, this, &BridgeService::changed);
    connect(server.get(), &BridgeServer::commandsChanged, this, [this](const QString &app, const QJsonObject &tree) { rememberCommands(app, tree); });
    connect(server.get(), &BridgeServer::frameFinished, this, [](int ms, int events, bool ok) {
        qCDebug(bridgeLog, "frame %d ms, stood for %d puck report(s)%s", ms, events, ok ? "" : " (failed)");
    });
    connect(server.get(), &BridgeServer::clientRefused, this, [](const QString &name) {
        qInfo("bridge: a page called \"%s\" asked for the 3D mouse but is not on the list of allowed apps", qPrintable(name));
    });
    m_server = std::move(server);
    m_retry.stop();
    m_error.clear();
    m_state = State::Listening;
    Q_EMIT changed();
}

void BridgeService::setAllowedOrigins(const QStringList &origins)
{
    m_origins = sanitizeOrigins(origins);
    if (m_server) m_server->setAllowedOrigins(m_origins);
    save();
    Q_EMIT changed();
}

void BridgeService::setAllowedClients(const QStringList &names)
{
    m_clients = sanitizeClients(names);
    if (m_server) m_server->setAllowedClients(m_clients);
    save();
    Q_EMIT changed();
}

void BridgeService::setFeel(const ViewMath::Feel &feel)
{
    const ViewMath::Feel f = sanitizeFeel(feel);
    if (f.pan == m_feel.pan && f.turn == m_feel.turn && f.zoom == m_feel.zoom) return;
    m_feel = f;
    if (m_server) m_server->setFeel(f);
    save();
    Q_EMIT changed();
}

void BridgeService::setBaseResponse(const ViewMath::InputResponse &r)
{
    const ViewMath::InputResponse v = ViewMath::sanitizeResponse(r);
    if (v == m_response) return;
    m_response = v;
    if (m_server) m_server->setResponse(response());
    save();
    Q_EMIT changed();
}

ViewMath::InputResponse BridgeService::response() const
{
    return ViewMath::sanitizeResponse(ViewMath::InputResponse{m_dzOverride.value_or(m_response.deadZone), m_curveOverride.value_or(m_response.curve)});
}

void BridgeService::setResponseOverride(std::optional<double> deadZone, std::optional<double> curve)
{
    if (deadZone == m_dzOverride && curve == m_curveOverride) return;
    m_dzOverride = deadZone;
    m_curveOverride = curve;
    if (m_server) m_server->setResponse(response());
}

void BridgeService::setActiveProfile(const Profile *profile)
{
    if (profile) setResponseOverride(profile->bridge.deadZone, profile->bridge.curve);
    else setResponseOverride(std::nullopt, std::nullopt);
}

void BridgeService::followProfiles(ProfileEngine *engine)
{
    if (!engine) return;
    auto update = [this, engine] { setActiveProfile(engine->activeProfile()); };
    connect(engine, &ProfileEngine::activeProfileChanged, this, update);
    connect(engine, &ProfileEngine::profilesChanged, this, update);
    update();
}

void BridgeService::resetAllowed()
{
    m_origins = defaultOrigins();
    m_clients = defaultClients();
    if (m_server) {
        m_server->setAllowedOrigins(m_origins);
        m_server->setAllowedClients(m_clients);
    }
    save();
    Q_EMIT changed();
}
