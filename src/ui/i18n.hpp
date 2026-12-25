// SPDX-License-Identifier: GPL-2.0-or-later
// Every visible string goes through OBS's locale system (data/locale/*.ini).
#pragma once

#include <obs-module.h>

#include <QString>
#include <QStringList>

namespace blufox {

inline QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

inline QString T(const QString &key)
{
	return T(key.toUtf8().constData());
}

// A key with values to fill in, "Action.Goal.Progress|41|50" -> "Goal: 41 / 50".
inline QString TK(const QString &keyWithArgs)
{
	const QStringList parts = keyWithArgs.split(QLatin1Char('|'));
	QString text = T(parts.front());
	for (qsizetype i = 1; i < parts.size(); ++i)
		text = text.arg(parts[i]);
	return text;
}

} // namespace blufox
