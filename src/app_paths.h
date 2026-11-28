#pragma once

#include <QStandardPaths>
#include <QString>

namespace AppPaths {

inline QString dataDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/carafe");
}

} // namespace AppPaths
