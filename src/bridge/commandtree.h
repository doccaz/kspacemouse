// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <map>
#include <optional>

struct Command {
    QString id;      ///< what the page calls it right now (it may add a "<category>-" prefix when it re-sends its tree)
    QString baseId;  ///< the same without that prefix: stable, what button bindings remember
    QString label;
    QString description;
};

struct Category {
    QString name;
    QList<Command> commands;
};

/// The commands a web CAD program offers the 3D mouse, grouped into contexts (Onshape: Sketch, Part Studio, Assembly),
/// and which context is active. Pages send this in "commands" updates: {"activeSet": "...", "tree": {"nodes": [...]}}.
class CommandTree
{
public:
    static int maxCategories() { return 64; }
    static int maxCommands() { return 4096; }

    /// Take in one "commands" object: an "activeSet" alone only switches context; a "tree" replaces the lists. Anything
    /// malformed is ignored (a broken tree never wipes a good one). Returns whether anything changed.
    bool apply(const QJsonObject &commands);

    bool isEmpty() const { return m_categories.isEmpty(); }
    QString activeSet() const { return m_activeSet; }
    QList<Category> categories() const { return m_categories; }
    /// The command of \a category whose base id is \a baseId, if the current tree has it.
    const Command *find(const QString &category, const QString &baseId) const;
    /// For the settings UI: {"activeSet": ..., "categories": [{"name": ..., "commands": [{"id": <base id>, "label": ...}]}]}.
    QJsonObject toJson() const;

private:
    QList<Category> m_categories;
    QString m_activeSet;
};

/// A command named the way bindings remember it: its category and its base id (see Command::baseId).
struct CommandRef {
    QString category, baseId;
    bool operator==(const CommandRef &o) const { return category == o.category && baseId == o.baseId; }
};

/// Which command each device button runs, per application (the name a page announces) and context (its active set):
/// "Onshape" / "Part Studio" / button 0 -> Part Studio "extrude". Stored in bridge.json; everything read back is validated.
class ButtonBindings
{
public:
    static int maxButtons() { return 64; }
    static int maxBindings() { return 1024; }

    /// Returns whether anything changed (false for an invalid binding, one already there, or when the list is full).
    bool set(const QString &app, const QString &context, int button, const CommandRef &command);
    bool clear(const QString &app, const QString &context, int button);
    std::optional<CommandRef> get(const QString &app, const QString &context, int button) const;
    bool isEmpty() const { return m_map.empty(); }
    bool hasApplication(const QString &app) const { return m_map.find(app) != m_map.end(); }
    bool operator==(const ButtonBindings &o) const { return m_map == o.m_map; }

    /// {"app": {"context": {"0": {"category": ..., "id": ...}}}}
    QJsonObject toJson() const;
    /// Takes what is valid, skips the rest.
    static ButtonBindings fromJson(const QJsonObject &json);

private:
    static bool valid(const QString &app, const QString &context, int button, const CommandRef &c);
    int count() const;
    // app -> context -> button -> command
    std::map<QString, std::map<QString, std::map<int, std::pair<QString, QString>>>> m_map;
};
