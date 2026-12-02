#pragma once
#include <QJsonObject>
#include <QJsonValue>
#include <QPair>
#include <QString>
#include <QVector>

namespace portbridge::workflowDetail {

// Safe, deterministic, bounded expression evaluator for Workflow 2.0.
// Supports dotted paths, subscripting `a[i]`, arithmetic (+, -, *, /, %),
// bitwise (&, |, ^, ~, <<, >>), comparisons (==, !=, <, <=, >, >=),
// logical (&&, ||, !), ternary (?:), and built-in functions:
// hex, hexBytes, hexBytesLe, crc16, len, trim, upper, lower, slice, substr,
// int, float, str, bool, min, max, abs, round, exists, nowMs, isoTime, uuid, randomInt.
QJsonValue evaluateExpression(const QString& expr, const QJsonObject& vars, QString* error = nullptr);

bool isTruthValue(const QJsonValue& val);

// Parses multi-line `varName = expression` statements for the `transform` node.
bool parseTransformAssignments(const QString& script, QVector<QPair<QString, QString>>* out, QString* error = nullptr);

} // namespace portbridge::workflowDetail
