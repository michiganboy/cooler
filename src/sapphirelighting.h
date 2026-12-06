#pragma once

#include <QColor>
#include <QVariantList>

namespace SapphireLighting {
QVariantList discover();
QVariantMap apply(const QString &key, const QString &effect, const QColor &color);
}
