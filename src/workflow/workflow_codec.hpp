#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace portbridge::workflowDetail {

QString decodeGbkText(const QByteArray& bytes);
QString formatUpperHex(const QByteArray& bytes);
bool parseHexBytes(const QString& hexText, QByteArray* out, QString* error = nullptr);

// Verifies that `frame` ends with a valid checksum of `kind` (ModbusCRC16,
// CRC16CCITT, CRC32, XOR, Sum8). When `strippedPayload` is provided, writes
// the frame without trailing checksum bytes.
bool verifyFrameChecksum(const QByteArray& frame, const QString& kind, QByteArray* strippedPayload = nullptr, QString* error = nullptr);

// Validates `fields` schema for `binaryUnpack` node during static validation.
bool validateBinaryUnpackFields(const QJsonValue& fields, QString* error = nullptr);

// Resolves raw bytes from a runtime variable value (message object with
// bytesBase64 / hex, or raw hex string).
bool extractBytesFromValue(const QJsonValue& sourceVal, QByteArray* out, QString* error = nullptr);

// Unpacks structured fields from `bytes` according to `fields` specification.
bool unpackBinaryFields(const QByteArray& bytes, const QJsonValue& fields, QJsonObject* unpacked, QString* error = nullptr);

// Applies regular expression extraction against `text` and populates `extracted`.
bool extractRegexVariables(const QString& inputText, const QString& pattern, const QString& variablesCsv, const QString& valueType, QJsonObject* extracted, QJsonArray* allCaptures = nullptr, QString* error = nullptr);

} // namespace portbridge::workflowDetail
