// SPDX-License-Identifier: GPL-2.0-or-later
// Small helpers shared by the dock's source files (dock*.cpp). Not part of
// any other part of the plugin.
#pragma once

#include "i18n.hpp"

#include "../core/quality.hpp"
#include "../core/status.hpp"

#include <QFrame>
#include <QLabel>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>

namespace blufox {

namespace dock {

inline bool running(OutputState s)
{
	return s == OutputState::Live || s == OutputState::Reconnecting;
}

inline bool active(OutputState s)
{
	return s != OutputState::Off && s != OutputState::Error;
}

inline QString qualityText(const VideoSettings &v)
{
	if (v.height <= 0)
		return QString();
	return QStringLiteral("%1p%2").arg(v.height).arg(v.fps > 0 ? QString::number(v.fps) : QString());
}

inline QString joinNames(const QStringList &names)
{
	if (names.size() <= 1)
		return names.join(QString());
	return T("Common.ListAnd").arg(names.mid(0, names.size() - 1).join(QStringLiteral(", ")), names.last());
}

inline QString countText(int n, const char *one, const char *many)
{
	return n == 1 ? T(one) : T(many).arg(n);
}

// A rounded card (QFrame#card) with a column inside.
inline QFrame *makeCard(QWidget *parent, QVBoxLayout **col, int padX = 12, int padY = 4)
{
	auto *card = new QFrame(parent);
	card->setObjectName(QStringLiteral("card"));
	auto *l = new QVBoxLayout(card);
	l->setContentsMargins(padX, padY, padX, padY);
	l->setSpacing(0);
	if (col)
		*col = l;
	return card;
}

// Scene names the dock looks for (matched without case).
inline QStringList startingSoonNames()
{
	return {QStringLiteral("Starting soon"), T("Scenes.StartingSoon")};
}

inline QStringList justChattingNames()
{
	return {QStringLiteral("Just chatting"), T("Scenes.JustChatting")};
}

} // namespace dock

} // namespace blufox
