#pragma once
#include <QByteArray>
#include <QImage>
#include <QVariantMap>

// Render an MVT tile, optionally cropped to one of its descendants.
QImage renderVectorTile(const QByteArray &data, int depth, int childX, int childY, int zoom);
QVariantMap inspectVectorTile(const QByteArray &data, double x, double y, double tolerance);
