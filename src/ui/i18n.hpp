// SPDX-License-Identifier: GPL-2.0-or-later
// Every visible string goes through OBS's locale system (data/locale/*.ini).
#pragma once

#include <obs-module.h>

#include <QString>

namespace blufox {

inline QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

inline QString T(const QString &key)
{
	return T(key.toUtf8().constData());
}

} // namespace blufox
