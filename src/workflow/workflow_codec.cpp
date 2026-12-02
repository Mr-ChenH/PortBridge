#include "workflow_codec.hpp"
#include "workflow_private.hpp"
#include "portbridge/session_controller.hpp"
#include <QRegularExpression>
#include <QtEndian>
#include <cmath>
#include <cstring>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace portbridge::workflowDetail {

QString decodeGbkText(const QByteArray& bytes) {
    if (bytes.isEmpty()) return {};
#ifdef _WIN32
    const int needed = MultiByteToWideChar(936, 0, bytes.constData(), int(bytes.size()), nullptr, 0);
    if (needed <= 0) return QString::fromUtf8(bytes);
    QString out(needed, Qt::Uninitialized);
    MultiByteToWideChar(936, 0, bytes.constData(), int(bytes.size()), reinterpret_cast<LPWSTR>(out.data()), needed);
    return out;
#else
    return QString::fromUtf8(bytes);
#endif
}

QString formatUpperHex(const QByteArray& bytes) {
    if (bytes.isEmpty()) return {};
    return QString::fromLatin1(bytes.toHex(' ').toUpper());
}

bool parseHexBytes(const QString& hexText, QByteArray* out, QString* error) {
    if (error) error->clear();
    QString why;
    const auto decoded = encodePayload(hexText, true, QStringLiteral("UTF-8"), QStringLiteral("none"), &why);
    if (!why.isEmpty()) {
        if (error) *error = why;
        return false;
    }
    if (out) *out = decoded;
    return true;
}

bool verifyFrameChecksum(const QByteArray& frame, const QString& kind, QByteArray* strippedPayload, QString* error) {
    if (error) error->clear();
    if (kind.isEmpty() || kind == QStringLiteral("none")) {
        if (strippedPayload) *strippedPayload = frame;
        return true;
    }
    int crcBytes = 0;
    if (kind == QStringLiteral("ModbusCRC16") || kind == QStringLiteral("CRC16CCITT")) crcBytes = 2;
    else if (kind == QStringLiteral("CRC32")) crcBytes = 4;
    else if (kind == QStringLiteral("XOR") || kind == QStringLiteral("Sum8")) crcBytes = 1;
    else {
        if (error) *error = QStringLiteral("Unsupported checksum kind");
        return false;
    }
    if (frame.size() <= crcBytes) {
        if (error) *error = QStringLiteral("Frame too short for checksum verification");
        return false;
    }
    const QByteArray body = frame.left(frame.size() - crcBytes);
    QString why;
    const QByteArray expected = appendChecksum(body, kind, &why);
    if (!why.isEmpty()) {
        if (error) *error = why;
        return false;
    }
    if (expected != frame) {
        if (error) *error = QStringLiteral("Frame checksum verification failed");
        return false;
    }
    if (strippedPayload) *strippedPayload = body;
    return true;
}

namespace {
const QStringList& supportedUnpackTypes() {
    static const QStringList types{
        QStringLiteral("uint8"), QStringLiteral("int8"),
        QStringLiteral("uint16_be"), QStringLiteral("uint16_le"),
        QStringLiteral("int16_be"), QStringLiteral("int16_le"),
        QStringLiteral("uint32_be"), QStringLiteral("uint32_le"),
        QStringLiteral("int32_be"), QStringLiteral("int32_le"),
        QStringLiteral("float_be"), QStringLiteral("float_le"),
        QStringLiteral("double_be"), QStringLiteral("double_le"),
        QStringLiteral("bool_bit"), QStringLiteral("bits"),
        QStringLiteral("hex"), QStringLiteral("ascii"),
        QStringLiteral("utf8"), QStringLiteral("gbk")
    };
    return types;
}
} // namespace

bool validateBinaryUnpackFields(const QJsonValue& fields, QString* error) {
    if (error) error->clear();
    if (!fields.isArray()) {
        if (error) *error = QStringLiteral("Binary unpack fields must be a JSON array");
        return false;
    }
    const auto arr = fields.toArray();
    if (arr.isEmpty() || arr.size() > 128) {
        if (error) *error = QStringLiteral("Binary unpack requires 1..128 field rules");
        return false;
    }
    static const QRegularExpression ident(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    const QStringList allowedKeys{
        QStringLiteral("name"), QStringLiteral("offset"), QStringLiteral("type"),
        QStringLiteral("scale"), QStringLiteral("bias"), QStringLiteral("bit"),
        QStringLiteral("bitWidth"), QStringLiteral("length")
    };
    for (const auto& item : arr) {
        if (!item.isObject()) {
            if (error) *error = QStringLiteral("Binary unpack rule must be an object");
            return false;
        }
        const auto o = item.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (!allowedKeys.contains(it.key())) {
                if (error) *error = QStringLiteral("Unknown binary unpack field property: ") + it.key();
                return false;
            }
        }
        const auto name = text(o.value(QStringLiteral("name")));
        if (name.isEmpty() || name.size() > 128 || !ident.match(name).hasMatch()) {
            if (error) *error = QStringLiteral("Binary unpack field name must be a valid identifier");
            return false;
        }
        if (!integer(o.value(QStringLiteral("offset")), 0, 16 * 1024 * 1024)) {
            if (error) *error = QStringLiteral("Binary unpack offset must be a non-negative integer");
            return false;
        }
        const auto type = text(o.value(QStringLiteral("type")));
        if (!supportedUnpackTypes().contains(type)) {
            if (error) *error = QStringLiteral("Unsupported binary unpack data type: ") + type;
            return false;
        }
        if (o.contains(QStringLiteral("scale"))) {
            bool ok = false;
            const double s = text(o.value(QStringLiteral("scale"))).toDouble(&ok);
            if (!ok || !std::isfinite(s)) {
                if (error) *error = QStringLiteral("Binary unpack scale must be finite");
                return false;
            }
        }
        if (o.contains(QStringLiteral("bias"))) {
            bool ok = false;
            const double b = text(o.value(QStringLiteral("bias"))).toDouble(&ok);
            if (!ok || !std::isfinite(b)) {
                if (error) *error = QStringLiteral("Binary unpack bias must be finite");
                return false;
            }
        }
        if (type == QStringLiteral("bool_bit")) {
            if (!integer(o.value(QStringLiteral("bit")), 0, 7)) {
                if (error) *error = QStringLiteral("Bit index for bool_bit must be 0..7");
                return false;
            }
        } else if (type == QStringLiteral("bits")) {
            const int bit = number(o.value(QStringLiteral("bit")), 0);
            const int width = number(o.value(QStringLiteral("bitWidth")), 1);
            if (!integer(o.value(QStringLiteral("bit")), 0, 15) ||
                !integer(o.value(QStringLiteral("bitWidth")), 1, 16) ||
                bit + width > 16) {
                if (error) *error = QStringLiteral("Bitfield range must fit within 16 bits");
                return false;
            }
        } else if (type == QStringLiteral("hex") || type == QStringLiteral("ascii") ||
                   type == QStringLiteral("utf8") || type == QStringLiteral("gbk")) {
            if (!integer(o.value(QStringLiteral("length")), 1, 65536)) {
                if (error) *error = QStringLiteral("Slice length for string/hex unpack must be 1..65536");
                return false;
            }
        }
    }
    return true;
}

bool extractBytesFromValue(const QJsonValue& sourceVal, QByteArray* out, QString* error) {
    if (error) error->clear();
    if (sourceVal.isObject()) {
        const auto obj = sourceVal.toObject();
        if (obj.contains(QStringLiteral("bytesBase64")) && obj[QStringLiteral("bytesBase64")].isString()) {
            const auto decoded = QByteArray::fromBase64Encoding(
                obj[QStringLiteral("bytesBase64")].toString().toLatin1(),
                QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded) {
                if (error) *error = QStringLiteral("Invalid binary variable base64");
                return false;
            }
            *out = decoded.decoded;
            return true;
        }
        if (obj.contains(QStringLiteral("bodyBase64")) && obj[QStringLiteral("bodyBase64")].isString()) {
            const auto decoded = QByteArray::fromBase64Encoding(
                obj[QStringLiteral("bodyBase64")].toString().toLatin1(),
                QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded) {
                if (error) *error = QStringLiteral("Invalid binary variable base64");
                return false;
            }
            *out = decoded.decoded;
            return true;
        }
        if (obj.contains(QStringLiteral("hex")) && obj[QStringLiteral("hex")].isString()) {
            return parseHexBytes(obj[QStringLiteral("hex")].toString(), out, error);
        }
    }
    if (sourceVal.isString()) {
        return parseHexBytes(sourceVal.toString(), out, error);
    }
    if (error) *error = QStringLiteral("Binary unpack source must be a message object or HEX string");
    return false;
}

bool unpackBinaryFields(const QByteArray& bytes, const QJsonValue& fields, QJsonObject* unpacked, QString* error) {
    if (error) error->clear();
    if (!unpacked) return false;
    QString why;
    if (!validateBinaryUnpackFields(fields, &why)) {
        if (error) *error = why;
        return false;
    }
    const auto* raw = reinterpret_cast<const uchar*>(bytes.constData());
    const int total = bytes.size();
    QJsonObject result;
    for (const auto& item : fields.toArray()) {
        const auto o = item.toObject();
        const auto name = text(o.value(QStringLiteral("name")));
        const int offset = number(o.value(QStringLiteral("offset")), 0);
        const auto type = text(o.value(QStringLiteral("type")));
        const bool hasScale = o.contains(QStringLiteral("scale"));
        const bool hasBias = o.contains(QStringLiteral("bias"));
        const double scale = hasScale ? text(o.value(QStringLiteral("scale"))).toDouble() : 1.0;
        const double bias = hasBias ? text(o.value(QStringLiteral("bias"))).toDouble() : 0.0;
        const bool transformNumeric = hasScale || hasBias;

        auto need = [&](int n) -> bool {
            if (offset < 0 || n < 0 || offset + n > total) {
                if (error) *error = QStringLiteral("Binary unpack out of bounds for field: ") + name;
                return false;
            }
            return true;
        };
        auto finishNumber = [&](double v) -> bool {
            const double scaled = transformNumeric ? (v * scale + bias) : v;
            if (!std::isfinite(scaled)) {
                if (error) *error = QStringLiteral("Unpacked numeric value is not finite: ") + name;
                return false;
            }
            // Round floating noise like 250 * 0.1 = 25.000000000000004 cleanly
            const double clean = std::abs(scaled - std::round(scaled * 1e9) / 1e9) < 1e-12
                                     ? std::round(scaled * 1e9) / 1e9
                                     : scaled;
            result[name] = clean;
            return true;
        };

        if (type == QStringLiteral("uint8")) {
            if (!need(1) || !finishNumber(double(raw[offset]))) return false;
        } else if (type == QStringLiteral("int8")) {
            if (!need(1) || !finishNumber(double(static_cast<qint8>(raw[offset])))) return false;
        } else if (type == QStringLiteral("uint16_be")) {
            if (!need(2) || !finishNumber(double(qFromBigEndian<quint16>(raw + offset)))) return false;
        } else if (type == QStringLiteral("uint16_le")) {
            if (!need(2) || !finishNumber(double(qFromLittleEndian<quint16>(raw + offset)))) return false;
        } else if (type == QStringLiteral("int16_be")) {
            if (!need(2) || !finishNumber(double(qFromBigEndian<qint16>(raw + offset)))) return false;
        } else if (type == QStringLiteral("int16_le")) {
            if (!need(2) || !finishNumber(double(qFromLittleEndian<qint16>(raw + offset)))) return false;
        } else if (type == QStringLiteral("uint32_be")) {
            if (!need(4) || !finishNumber(double(qFromBigEndian<quint32>(raw + offset)))) return false;
        } else if (type == QStringLiteral("uint32_le")) {
            if (!need(4) || !finishNumber(double(qFromLittleEndian<quint32>(raw + offset)))) return false;
        } else if (type == QStringLiteral("int32_be")) {
            if (!need(4) || !finishNumber(double(qFromBigEndian<qint32>(raw + offset)))) return false;
        } else if (type == QStringLiteral("int32_le")) {
            if (!need(4) || !finishNumber(double(qFromLittleEndian<qint32>(raw + offset)))) return false;
        } else if (type == QStringLiteral("float_be") || type == QStringLiteral("float_le")) {
            if (!need(4)) return false;
            quint32 bits = type == QStringLiteral("float_be") ? qFromBigEndian<quint32>(raw + offset)
                                                              : qFromLittleEndian<quint32>(raw + offset);
            float f = 0.f;
            std::memcpy(&f, &bits, sizeof(float));
            if (!finishNumber(double(f))) return false;
        } else if (type == QStringLiteral("double_be") || type == QStringLiteral("double_le")) {
            if (!need(8)) return false;
            quint64 bits = type == QStringLiteral("double_be") ? qFromBigEndian<quint64>(raw + offset)
                                                               : qFromLittleEndian<quint64>(raw + offset);
            double d = 0.0;
            std::memcpy(&d, &bits, sizeof(double));
            if (!finishNumber(d)) return false;
        } else if (type == QStringLiteral("bool_bit")) {
            if (!need(1)) return false;
            const int bit = number(o.value(QStringLiteral("bit")), 0);
            result[name] = ((raw[offset] >> bit) & 1u) != 0;
        } else if (type == QStringLiteral("bits")) {
            const int bit = number(o.value(QStringLiteral("bit")), 0);
            const int width = number(o.value(QStringLiteral("bitWidth")), 1);
            const int byteWidth = (bit + width > 8) ? 2 : 1;
            if (!need(byteWidth)) return false;
            const quint16 word = byteWidth == 2 ? qFromBigEndian<quint16>(raw + offset) : quint16(raw[offset]);
            const quint16 mask = width == 16 ? 0xFFFFu : quint16((1u << width) - 1u);
            if (!finishNumber(double((word >> bit) & mask))) return false;
        } else if (type == QStringLiteral("hex")) {
            const int len = number(o.value(QStringLiteral("length")), 1);
            if (!need(len)) return false;
            result[name] = formatUpperHex(bytes.mid(offset, len));
        } else if (type == QStringLiteral("ascii") || type == QStringLiteral("utf8")) {
            const int len = number(o.value(QStringLiteral("length")), 1);
            if (!need(len)) return false;
            auto slice = bytes.mid(offset, len);
            const int nul = slice.indexOf('\0');
            if (nul >= 0) slice.truncate(nul);
            result[name] = QString::fromUtf8(slice);
        } else if (type == QStringLiteral("gbk")) {
            const int len = number(o.value(QStringLiteral("length")), 1);
            if (!need(len)) return false;
            auto slice = bytes.mid(offset, len);
            const int nul = slice.indexOf('\0');
            if (nul >= 0) slice.truncate(nul);
            result[name] = decodeGbkText(slice);
        }
    }
    *unpacked = std::move(result);
    return true;
}

bool extractRegexVariables(const QString& inputText, const QString& pattern, const QString& variablesCsv,
                           const QString& valueType, QJsonObject* extracted, QJsonArray* allCaptures, QString* error) {
    if (error) error->clear();
    if (!extracted) return false;
    if (pattern.isEmpty() || pattern.size() > 2048) {
        if (error) *error = QStringLiteral("Invalid regular expression pattern");
        return false;
    }
    QRegularExpression regex(pattern, QRegularExpression::MultilineOption);
    if (!regex.isValid()) {
        if (error) *error = QStringLiteral("Invalid regular expression: ") + regex.errorString();
        return false;
    }
    if (inputText.size() > 1024 * 1024) {
        if (error) *error = QStringLiteral("Regex input text exceeds 1 MiB safety bound");
        return false;
    }
    const auto match = regex.match(inputText);
    if (!match.hasMatch()) {
        if (error) *error = QStringLiteral("Regular expression did not match input text");
        return false;
    }
    if (allCaptures) {
        QJsonArray caps;
        for (int i = 0; i <= match.lastCapturedIndex() && i <= 64; ++i)
            caps.append(match.captured(i));
        *allCaptures = std::move(caps);
    }
    auto coerce = [&](const QString& rawVal) -> QJsonValue {
        if (valueType == QStringLiteral("number")) {
            bool ok = false;
            const double d = rawVal.trimmed().toDouble(&ok);
            if (ok && std::isfinite(d)) return d;
        } else if (valueType == QStringLiteral("auto")) {
            const auto t = rawVal.trimmed();
            if (t == QStringLiteral("true")) return true;
            if (t == QStringLiteral("false")) return false;
            // Convert clean decimal numbers without stripping meaningful leading zeros (e.g. "01")
            static const QRegularExpression cleanNum(QStringLiteral("^-?(?:0|[1-9][0-9]*)(?:\\.[0-9]+)?$"));
            if (cleanNum.match(t).hasMatch()) {
                bool ok = false;
                const double d = t.toDouble(&ok);
                if (ok && std::isfinite(d)) return d;
            }
        }
        return rawVal;
    };

    static const QRegularExpression ident(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    QJsonObject out;
    QStringList names;
    for (const auto& part : variablesCsv.split(',', Qt::SkipEmptyParts)) {
        const auto trimmed = part.trimmed();
        if (!trimmed.isEmpty()) names.append(trimmed);
    }
    for (int i = 0; i < names.size(); ++i) {
        const auto& varName = names[i];
        if (varName.size() > 128 || !ident.match(varName).hasMatch()) {
            if (error) *error = QStringLiteral("Output variable must be a simple bounded identifier");
            return false;
        }
        const int groupIndex = match.lastCapturedIndex() >= 1 ? (i + 1) : 0;
        if (groupIndex > match.lastCapturedIndex()) {
            if (error) *error = QStringLiteral("Regex capture group missing for variable: ") + varName;
            return false;
        }
        out[varName] = coerce(match.captured(groupIndex));
    }
    // Also bind any named capture groups (?<name>...) automatically
    for (const auto& named : regex.namedCaptureGroups()) {
        if (!named.isEmpty() && ident.match(named).hasMatch() && !out.contains(named)) {
            const auto val = match.captured(named);
            if (!val.isNull()) out[named] = coerce(val);
        }
    }
    *extracted = std::move(out);
    return true;
}

} // namespace portbridge::workflowDetail
