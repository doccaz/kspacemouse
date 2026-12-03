// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "commandtree.h"

#include <QJsonArray>

namespace {
const int kMaxText = 200;
const int kMaxDescription = 400;
const int kMaxDepth = 8;

enum NodeType { CategoryNode = 0, GroupNode = 1, CommandNode = 2 };

/// Collect the commands among \a nodes and their descendants (groups may nest).
void collect(const QJsonArray &nodes, Category &into, int depth, int &total)
{
    if (depth > kMaxDepth) return;
    for (const QJsonValue &v : nodes) {
        if (!v.isObject()) continue;
        const QJsonObject n = v.toObject();
        if (!n.value(QStringLiteral("type")).isDouble()) continue;
        const int type = n.value(QStringLiteral("type")).toInt(-1);
        if (type == CommandNode) {
            const QString id = n.value(QStringLiteral("id")).toString(), label = n.value(QStringLiteral("label")).toString();
            if (id.isEmpty() || label.isEmpty() || id.size() > kMaxText || label.size() > kMaxText) continue;
            if (total >= CommandTree::maxCommands()) return;
            const QString prefix = into.name + QLatin1Char('-');
            const QString base = id.startsWith(prefix) && id.size() > prefix.size() ? id.mid(prefix.size()) : id;
            bool dup = false;
            for (const Command &c : std::as_const(into.commands)) dup = dup || c.id == id || c.baseId == base;
            if (dup) continue;
            into.commands.append({id, base, label, n.value(QStringLiteral("description")).toString().left(kMaxDescription)});
            ++total;
        } else if (type == GroupNode) {
            collect(n.value(QStringLiteral("nodes")).toArray(), into, depth + 1, total);
        }
    }
}
} // namespace

bool CommandTree::apply(const QJsonObject &commands)
{
    bool changed = false;

    const QJsonValue set = commands.value(QStringLiteral("activeSet"));
    if (set.isString() && set.toString() != m_activeSet) {
        m_activeSet = set.toString();
        changed = true;
    }

    const QJsonValue tree = commands.value(QStringLiteral("tree"));
    if (tree.isObject() && tree.toObject().value(QStringLiteral("nodes")).isArray()) {
        QList<Category> cats;
        int total = 0;
        for (const QJsonValue &v : tree.toObject().value(QStringLiteral("nodes")).toArray()) {
            if (!v.isObject() || cats.size() >= maxCategories()) continue;
            const QJsonObject n = v.toObject();
            if (!n.value(QStringLiteral("type")).isDouble() || n.value(QStringLiteral("type")).toInt(-1) != CategoryNode) continue;
            const QString name = n.value(QStringLiteral("id")).toString();
            if (name.isEmpty() || name.size() > kMaxText) continue;
            Category c;
            c.name = name;
            collect(n.value(QStringLiteral("nodes")).toArray(), c, 0, total);
            cats.append(c);
        }
        // identical lists are not a change; broken input (no categories at all from a non-empty array) is left out above
        auto same = [&] {
            if (cats.size() != m_categories.size()) return false;
            for (int i = 0; i < cats.size(); ++i) {
                if (cats.at(i).name != m_categories.at(i).name || cats.at(i).commands.size() != m_categories.at(i).commands.size()) return false;
                for (int j = 0; j < cats.at(i).commands.size(); ++j)
                    if (cats.at(i).commands.at(j).id != m_categories.at(i).commands.at(j).id || cats.at(i).commands.at(j).label != m_categories.at(i).commands.at(j).label) return false;
            }
            return true;
        };
        const bool emptyArray = tree.toObject().value(QStringLiteral("nodes")).toArray().isEmpty();
        if ((!cats.isEmpty() || emptyArray) && !same()) {
            m_categories = cats;
            changed = true;
        }
    }
    return changed;
}

const Command *CommandTree::find(const QString &category, const QString &baseId) const
{
    if (baseId.isEmpty()) return nullptr;
    for (const Category &c : m_categories) {
        if (c.name != category) continue;
        for (const Command &cmd : c.commands)
            if (cmd.baseId == baseId) return &cmd;
    }
    return nullptr;
}

QJsonObject CommandTree::toJson() const
{
    QJsonArray cats;
    for (const Category &c : m_categories) {
        QJsonArray cmds;
        for (const Command &cmd : c.commands) cmds.append(QJsonObject{{QStringLiteral("id"), cmd.baseId}, {QStringLiteral("label"), cmd.label}});
        cats.append(QJsonObject{{QStringLiteral("name"), c.name}, {QStringLiteral("commands"), cmds}});
    }
    return QJsonObject{{QStringLiteral("activeSet"), m_activeSet}, {QStringLiteral("categories"), cats}};
}

bool ButtonBindings::valid(const QString &app, const QString &context, int button, const CommandRef &c)
{
    auto ok = [](const QString &s) { return !s.isEmpty() && s.size() <= kMaxText; };
    return ok(app) && ok(context) && ok(c.category) && ok(c.baseId) && button >= 0 && button < maxButtons();
}

int ButtonBindings::count() const
{
    int n = 0;
    for (const auto &app : m_map)
        for (const auto &ctx : app.second) n += int(ctx.second.size());
    return n;
}

bool ButtonBindings::set(const QString &app, const QString &context, int button, const CommandRef &command)
{
    if (!valid(app, context, button, command)) return false;
    const std::pair<QString, QString> value{command.category, command.baseId};
    auto &slot = m_map[app][context];
    const auto it = slot.find(button);
    if (it != slot.end()) {
        if (it->second == value) return false;
        it->second = value;
        return true;
    }
    if (count() >= maxBindings()) {
        // undo the empty shells created by operator[] above
        if (slot.empty()) m_map[app].erase(context);
        if (m_map[app].empty()) m_map.erase(app);
        return false;
    }
    slot.emplace(button, value);
    return true;
}

bool ButtonBindings::clear(const QString &app, const QString &context, int button)
{
    const auto a = m_map.find(app);
    if (a == m_map.end()) return false;
    const auto c = a->second.find(context);
    if (c == a->second.end()) return false;
    if (c->second.erase(button) == 0) return false;
    if (c->second.empty()) a->second.erase(c);
    if (a->second.empty()) m_map.erase(a);
    return true;
}

std::optional<CommandRef> ButtonBindings::get(const QString &app, const QString &context, int button) const
{
    const auto a = m_map.find(app);
    if (a == m_map.end()) return std::nullopt;
    const auto c = a->second.find(context);
    if (c == a->second.end()) return std::nullopt;
    const auto b = c->second.find(button);
    if (b == c->second.end()) return std::nullopt;
    return CommandRef{b->second.first, b->second.second};
}

QJsonObject ButtonBindings::toJson() const
{
    QJsonObject apps;
    for (const auto &app : m_map) {
        QJsonObject contexts;
        for (const auto &ctx : app.second) {
            QJsonObject buttons;
            for (const auto &b : ctx.second)
                buttons.insert(QString::number(b.first), QJsonObject{{QStringLiteral("category"), b.second.first}, {QStringLiteral("id"), b.second.second}});
            contexts.insert(ctx.first, buttons);
        }
        apps.insert(app.first, contexts);
    }
    return apps;
}

ButtonBindings ButtonBindings::fromJson(const QJsonObject &json)
{
    ButtonBindings out;
    for (auto a = json.begin(); a != json.end(); ++a) {
        if (!a.value().isObject()) continue;
        const QJsonObject contexts = a.value().toObject();
        for (auto c = contexts.begin(); c != contexts.end(); ++c) {
            if (!c.value().isObject()) continue;
            const QJsonObject buttons = c.value().toObject();
            for (auto b = buttons.begin(); b != buttons.end(); ++b) {
                bool isNumber = false;
                const int button = b.key().toInt(&isNumber);
                if (!isNumber || !b.value().isObject()) continue;
                const QJsonObject o = b.value().toObject();
                if (!o.value(QStringLiteral("category")).isString() || !o.value(QStringLiteral("id")).isString()) continue;
                out.set(a.key(), c.key(), button, CommandRef{o.value(QStringLiteral("category")).toString(), o.value(QStringLiteral("id")).toString()});
            }
        }
    }
    return out;
}
