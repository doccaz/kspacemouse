// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "radialspec.h"

#include <QCoreApplication>
#include <QJsonObject>

namespace RadialSpec {

static QString tr(const char *s) { return QCoreApplication::translate("RadialSpec", s); }

static QVariantMap specOf(const RadialSlot &slot)
{
    QVariantMap m{{QStringLiteral("label"), slot.label},
                  {QStringLiteral("mode"), QStringLiteral("nothing")},
                  {QStringLiteral("text"), QString()},
                  {QStringLiteral("mouse"), QStringLiteral("left")},
                  {QStringLiteral("direction"), QStringLiteral("down")},
                  {QStringLiteral("notches"), 1}};
    if (!slot.action) return m;
    const Action &a = *slot.action;
    const QJsonObject json = a.toJson();
    switch (a.type) {
    case Action::Keys:
        m[QStringLiteral("mode")] = QStringLiteral("keys");
        m[QStringLiteral("text")] = a.keyText();
        break;
    case Action::Click:
        m[QStringLiteral("mode")] = QStringLiteral("click");
        m[QStringLiteral("mouse")] = json.value(QStringLiteral("button")).toString();
        break;
    case Action::Scroll:
        m[QStringLiteral("mode")] = QStringLiteral("scroll");
        m[QStringLiteral("direction")] = json.value(QStringLiteral("direction")).toString();
        m[QStringLiteral("notches")] = a.notches;
        break;
    case Action::Run:
        m[QStringLiteral("mode")] = QStringLiteral("run");
        m[QStringLiteral("text")] = a.commandText();
        break;
    case Action::Macro:
        m[QStringLiteral("mode")] = QStringLiteral("macro");
        m[QStringLiteral("text")] = a.macroText();
        break;
    case Action::Radial: break; // never inside a slice
    }
    return m;
}

QVariantList slotSpecs(const Action &radial)
{
    QVariantList out;
    if (radial.type != Action::Radial) return out;
    const int n = radial.radialSlotCount();
    for (int i = 0; i < n; ++i) out.append(specOf(i < int(radial.slots.size()) ? radial.slots[size_t(i)] : RadialSlot()));
    return out;
}

QVariantMap describe(const Action &radial)
{
    if (radial.type != Action::Radial) return {};
    return {{QStringLiteral("slotCount"), radial.radialSlotCount()}, {QStringLiteral("flick"), radial.flick}, {QStringLiteral("slots"), slotSpecs(radial)}};
}

std::optional<Action> build(const QVariantList &specs, int slotCount, bool flick, QString *problem)
{
    auto fail = [problem](const QString &why) {
        if (problem) *problem = why;
        return std::optional<Action>();
    };
    if (slotCount != 4 && slotCount != 8) return fail(tr("A radial menu has 4 or 8 slices"));
    Action radial;
    radial.type = Action::Radial;
    radial.flick = flick;
    int used = 0;
    for (int i = 0; i < slotCount && i < specs.size(); ++i) {
        const QVariantMap s = specs.at(i).toMap();
        RadialSlot slot;
        slot.label = s.value(QStringLiteral("label")).toString().trimmed();
        if (slot.label.size() > Action::maxLabel()) return fail(tr("Slice %1: the name is longer than %2 characters").arg(i + 1).arg(Action::maxLabel()));
        const QString mode = s.value(QStringLiteral("mode")).toString();
        const QString text = s.value(QStringLiteral("text")).toString();
        std::optional<Action> a;
        QString why;
        if (mode == QLatin1String("keys")) {
            a = Action::fromKeyText(text, false);
            if (!a) why = Action::keyTextProblem(text);
        } else if (mode == QLatin1String("run")) {
            a = Action::fromCommandText(text);
            if (!a) why = Action::commandTextProblem(text);
        } else if (mode == QLatin1String("macro")) {
            a = Action::fromMacroText(text);
            if (!a) why = Action::macroTextProblem(text);
        } else if (mode == QLatin1String("click")) {
            a = Action::fromJson({{QStringLiteral("type"), QStringLiteral("click")}, {QStringLiteral("button"), s.value(QStringLiteral("mouse")).toString()}});
            if (!a) why = tr("Unknown mouse button");
        } else if (mode == QLatin1String("scroll")) {
            a = Action::fromJson({{QStringLiteral("type"), QStringLiteral("scroll")},
                                  {QStringLiteral("direction"), s.value(QStringLiteral("direction")).toString()},
                                  {QStringLiteral("notches"), s.value(QStringLiteral("notches")).toInt()}});
            if (!a) why = tr("Scroll by 1 to %1 notches").arg(Action::maxNotches());
        } else if (mode != QLatin1String("nothing") && !mode.isEmpty()) {
            why = tr("Unknown kind of action");
        }
        if (!why.isEmpty()) return fail(tr("Slice %1: %2").arg(i + 1).arg(why));
        if (a) {
            slot.action = std::make_shared<const Action>(*a);
            ++used;
        }
        radial.slots.push_back(slot);
    }
    // only as many slots as needed: trailing empty ones carry nothing (the slice count is the editor's 4 or 8)
    while (radial.slots.size() > 1 && !radial.slots.back().action && radial.slots.back().label.isEmpty()) radial.slots.pop_back();
    if (slotCount == 8) while (radial.slots.size() < 5) radial.slots.push_back(RadialSlot());
    if (used == 0) return fail(tr("Give at least one slice something to do"));
    if (!radial.isValid()) return fail(tr("This menu cannot be saved"));
    if (problem) problem->clear();
    return radial;
}

} // namespace RadialSpec
