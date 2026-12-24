// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QFile>

namespace Mobile
{
// Keep an unreadable session for inspection and free its path for new saves.
inline bool setAsideSession(const QString &path)
{
    const auto backup = path + QStringLiteral(".bad");
    return (!QFile::exists(backup) || QFile::remove(backup)) && QFile::rename(path, backup);
}
}
