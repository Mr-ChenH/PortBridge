#pragma once
#include <QByteArray>
#include <QJsonObject>
namespace portbridge::openapi {
// Parses a single bounded JSON or YAML mapping without expanding YAML aliases.
QJsonObject structuredDocument(const QByteArray &bytes, QString *error);
} // namespace portbridge::openapi
