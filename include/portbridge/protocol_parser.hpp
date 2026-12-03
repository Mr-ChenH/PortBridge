#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace portbridge {

namespace protocolParserDetail {
inline QString deterministicId(const QString& prefix, const QString& seed) {
    const QByteArray digest = QCryptographicHash::hash(seed.toUtf8(), QCryptographicHash::Sha1).toHex().left(10);
    return prefix + QLatin1Char('-') + QString::fromLatin1(digest);
}
} // namespace protocolParserDetail

struct ProtocolParserField {
    QString name;                               // Display label, e.g. "温度"
    QString type = QStringLiteral("u16");       // binary: u8,i8,u16,i16,u32,i32,f32,hex,ascii,utf8,bit | regex: group | json: path
    int offset = 0;                             // binary: byte offset | regex: capture group index (1-based)
    int length = 2;                             // binary: byte length (for hex/ascii/utf8) or bitIndex (for bit)
    QString endian = QStringLiteral("BE");      // "BE" or "LE"
    QString path;                               // json: dotted key path (e.g. "data.temp") | regex: optional named group
    double scale = 1.0;                         // numeric multiplier
    double offsetAdd = 0.0;                     // numeric additive offset
    QString unit;                               // e.g. "℃", "V", "%RH"
    QString id;                                 // Stable identifier preserved across renames/reorders/roundtrips

    QJsonObject toJson() const {
        QJsonObject o;
        if (!id.isEmpty()) o["id"] = id;
        o["name"] = name;
        o["type"] = type;
        o["offset"] = offset;
        o["length"] = length;
        if (!endian.isEmpty() && endian != QStringLiteral("BE")) o["endian"] = endian;
        if (!path.isEmpty()) o["path"] = path;
        if (std::abs(scale - 1.0) > 1e-12) o["scale"] = scale;
        if (std::abs(offsetAdd) > 1e-12) o["offsetAdd"] = offsetAdd;
        if (!unit.isEmpty()) o["unit"] = unit;
        return o;
    }

    static ProtocolParserField fromJson(const QJsonObject& o) {
        ProtocolParserField f;
        f.id = o.value("id").toString().trimmed();
        f.name = o.value("name").toString();
        f.type = o.value("type").toString(QStringLiteral("u16"));
        f.offset = o.value("offset").toInt(0);
        f.length = o.value("length").toInt(2);
        f.endian = o.value("endian").toString(QStringLiteral("BE")).toUpper();
        if (f.endian != QStringLiteral("LE")) f.endian = QStringLiteral("BE");
        f.path = o.value("path").toString();
        f.scale = o.value("scale").toDouble(1.0);
        f.offsetAdd = o.value("offsetAdd").toDouble(0.0);
        f.unit = o.value("unit").toString();
        return f;
    }
};

struct ProtocolParserRule {
    QString name;
    bool enabled = true;
    QString mode = QStringLiteral("binary");    // "binary", "regex", "json"
    QString matchPattern;                       // binary: "AA 55 ?? 03", regex: pattern, json: "cmd=sensor" (optional)
    int matchOffset = 0;                        // binary match start offset
    QString encoding = QStringLiteral("UTF-8"); // regex/json decoding: UTF-8, GBK, Latin-1
    QVector<ProtocolParserField> fields;
    QString id;                                 // Stable identifier preserved across renames/roundtrips

    void ensureStableIds() {
        if (id.trimmed().isEmpty()) {
            const QString seed = QStringLiteral("%1|%2|%3|%4").arg(mode, name, matchPattern).arg(matchOffset);
            id = protocolParserDetail::deterministicId(QStringLiteral("rule"), seed);
        }
        QSet<QString> used;
        for (int i = 0; i < fields.size(); ++i) {
            auto& f = fields[i];
            if (f.id.trimmed().isEmpty()) {
                const QString seed = QStringLiteral("%1|%2|%3|%4|%5").arg(f.name, f.type).arg(f.offset).arg(f.length).arg(f.path);
                f.id = protocolParserDetail::deterministicId(QStringLiteral("fld"), seed);
            }
            QString candidate = f.id;
            int suffix = 2;
            while (used.contains(candidate))
                candidate = QStringLiteral("%1_%2").arg(f.id).arg(suffix++);
            f.id = candidate;
            used.insert(candidate);
        }
    }

    QJsonObject toJson() const {
        ProtocolParserRule copy = *this;
        copy.ensureStableIds();
        QJsonObject o;
        o["id"] = copy.id;
        o["name"] = copy.name;
        o["enabled"] = copy.enabled;
        o["mode"] = copy.mode;
        o["matchPattern"] = copy.matchPattern;
        if (copy.matchOffset != 0) o["matchOffset"] = copy.matchOffset;
        if (!copy.encoding.isEmpty() && copy.encoding != QStringLiteral("UTF-8")) o["encoding"] = copy.encoding;
        QJsonArray arr;
        for (const auto& f : copy.fields) arr.append(f.toJson());
        o["fields"] = arr;
        return o;
    }

    static ProtocolParserRule fromJson(const QJsonObject& o) {
        ProtocolParserRule r;
        r.id = o.value("id").toString().trimmed();
        r.name = o.value("name").toString();
        r.enabled = o.value("enabled").toBool(true);
        r.mode = o.value("mode").toString(QStringLiteral("binary"));
        if (r.mode != QStringLiteral("binary") && r.mode != QStringLiteral("regex") && r.mode != QStringLiteral("json"))
            r.mode = QStringLiteral("binary");
        r.matchPattern = o.value("matchPattern").toString();
        r.matchOffset = std::max(0, o.value("matchOffset").toInt(0));
        r.encoding = o.value("encoding").toString(QStringLiteral("UTF-8"));
        const auto arr = o.value("fields").toArray();
        for (const auto& v : arr) {
            if (v.isObject()) {
                auto f = ProtocolParserField::fromJson(v.toObject());
                if (!f.name.trimmed().isEmpty()) r.fields.push_back(f);
            }
        }
        r.ensureStableIds();
        return r;
    }
};

struct DecodedFieldValue {
    QString ruleId;
    QString fieldId;
    QString ruleName;
    QString fieldName;
    QString valueText;
    std::optional<double> numericValue;
    QString unit;
    QString rawText;
    bool ok = true;

    QString stableChannelKey() const {
        return ruleId + QLatin1Char('/') + fieldId;
    }
};

struct ProtocolParseResult {
    bool matched = false;
    QString ruleId;
    QString ruleName;
    QString mode;
    QVector<DecodedFieldValue> fields;
};

struct ParsedSample {
    QString channelKey;
    QString ruleId;
    QString fieldId;
    QString ruleName;
    QString fieldName;
    QString unit;
    QString sessionId;
    double value = 0.0;
    std::uint64_t timestampUs = 0;
    std::uint64_t connectionId = 0;
    std::uint64_t sequence = 0;
};

namespace protocolParserDetail {

inline QString decodeBytesText(const QByteArray& raw, const QString& encoding) {
    if (encoding.compare(QStringLiteral("Latin-1"), Qt::CaseInsensitive) == 0)
        return QString::fromLatin1(raw);
#ifdef _WIN32
    if (encoding.compare(QStringLiteral("GBK"), Qt::CaseInsensitive) == 0 && !raw.isEmpty()) {
        const int needed = MultiByteToWideChar(936, 0, raw.constData(), int(raw.size()), nullptr, 0);
        if (needed > 0) {
            QString out(needed, QChar('\0'));
            MultiByteToWideChar(936, 0, raw.constData(), int(raw.size()), reinterpret_cast<wchar_t*>(out.data()), needed);
            return out;
        }
    }
#endif
    return QString::fromUtf8(raw);
}

inline QString formatNumber(double v) {
    if (std::abs(v - std::round(v)) < 1e-9 && std::abs(v) < 1e15)
        return QString::number(static_cast<qint64>(std::llround(v)));
    QString s = QString::number(v, 'f', 4);
    while (s.contains('.') && s.endsWith('0')) s.chop(1);
    if (s.endsWith('.')) s.chop(1);
    return s;
}

inline bool matchHexPattern(const QByteArray& raw, const QString& pattern, int matchOffset) {
    const QString trimmed = pattern.trimmed();
    if (trimmed.isEmpty()) return !raw.isEmpty();
    const QStringList tokens = trimmed.split(QRegularExpression(QStringLiteral("[\\s,;:-]+")), Qt::SkipEmptyParts);
    if (tokens.isEmpty()) return !raw.isEmpty();
    if (matchOffset < 0 || matchOffset + tokens.size() > raw.size()) return false;
    for (int i = 0; i < tokens.size(); ++i) {
        const QString& tok = tokens[i];
        if (tok == QStringLiteral("??") || tok == QStringLiteral("**") || tok == QStringLiteral("XX") || tok == QStringLiteral("xx"))
            continue;
        bool ok = false;
        const int val = tok.toInt(&ok, 16);
        if (!ok || val < 0 || val > 255) return false;
        if (static_cast<unsigned char>(raw[matchOffset + i]) != static_cast<unsigned char>(val))
            return false;
    }
    return true;
}

inline QJsonValue resolveJsonPath(const QJsonValue& root, const QString& path) {
    if (path.trimmed().isEmpty()) return QJsonValue::Undefined;
    const QStringList parts = path.split('.', Qt::SkipEmptyParts);
    QJsonValue cur = root;
    for (const auto& part : parts) {
        if (cur.isObject()) {
            cur = cur.toObject().value(part);
        } else if (cur.isArray()) {
            bool ok = false;
            const int idx = part.toInt(&ok);
            const auto arr = cur.toArray();
            if (!ok || idx < 0 || idx >= arr.size()) return QJsonValue::Undefined;
            cur = arr.at(idx);
        } else {
            return QJsonValue::Undefined;
        }
        if (cur.isUndefined()) return QJsonValue::Undefined;
    }
    return cur;
}

inline QString jsonValueToString(const QJsonValue& v) {
    if (v.isString()) return v.toString();
    if (v.isBool()) return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (v.isDouble()) return formatNumber(v.toDouble());
    if (v.isNull()) return QStringLiteral("null");
    if (v.isObject()) return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
    if (v.isArray()) return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
    return {};
}

} // namespace protocolParserDetail

inline ProtocolParseResult evaluateProtocolParserRule(const ProtocolParserRule& inputRule, const QByteArray& raw) {
    ProtocolParseResult res;
    if (!inputRule.enabled || raw.isEmpty()) return res;
    ProtocolParserRule rule = inputRule;
    rule.ensureStableIds();
    res.ruleId = rule.id;
    res.ruleName = rule.name;
    res.mode = rule.mode;

    if (rule.mode == QStringLiteral("binary")) {
        if (!protocolParserDetail::matchHexPattern(raw, rule.matchPattern, rule.matchOffset))
            return res;
        res.matched = true;
        const auto* data = reinterpret_cast<const std::uint8_t*>(raw.constData());
        const int sz = int(raw.size());
        for (const auto& f : rule.fields) {
            DecodedFieldValue item;
            item.ruleId = rule.id;
            item.fieldId = f.id;
            item.ruleName = rule.name;
            item.fieldName = f.name;
            item.unit = f.unit;
            const bool le = (f.endian == QStringLiteral("LE"));
            const QString t = f.type.toLower();
            auto needBytes = [&](int n) -> bool {
                if (f.offset < 0 || f.offset + n > sz) {
                    item.ok = false;
                    item.valueText = QStringLiteral("<越界 @%1+%2/%3>").arg(f.offset).arg(n).arg(sz);
                    return false;
                }
                item.rawText = QString::fromLatin1(raw.mid(f.offset, n).toHex(' ').toUpper());
                return true;
            };
            if (t == QStringLiteral("u8")) {
                if (needBytes(1)) {
                    const double v = double(data[f.offset]) * f.scale + f.offsetAdd;
                    item.numericValue = v;
                    item.valueText = protocolParserDetail::formatNumber(v);
                }
            } else if (t == QStringLiteral("i8")) {
                if (needBytes(1)) {
                    const double v = double(static_cast<std::int8_t>(data[f.offset])) * f.scale + f.offsetAdd;
                    item.numericValue = v;
                    item.valueText = protocolParserDetail::formatNumber(v);
                }
            } else if (t == QStringLiteral("u16") || t == QStringLiteral("i16")) {
                if (needBytes(2)) {
                    const std::uint16_t raw16 = le
                        ? static_cast<std::uint16_t>(data[f.offset] | (std::uint16_t(data[f.offset + 1]) << 8))
                        : static_cast<std::uint16_t>((std::uint16_t(data[f.offset]) << 8) | data[f.offset + 1]);
                    const double base = (t == QStringLiteral("i16")) ? double(static_cast<std::int16_t>(raw16)) : double(raw16);
                    const double v = base * f.scale + f.offsetAdd;
                    item.numericValue = v;
                    item.valueText = protocolParserDetail::formatNumber(v);
                }
            } else if (t == QStringLiteral("u32") || t == QStringLiteral("i32") || t == QStringLiteral("f32")) {
                if (needBytes(4)) {
                    const std::uint32_t raw32 = le
                        ? (std::uint32_t(data[f.offset]) | (std::uint32_t(data[f.offset + 1]) << 8) | (std::uint32_t(data[f.offset + 2]) << 16) | (std::uint32_t(data[f.offset + 3]) << 24))
                        : ((std::uint32_t(data[f.offset]) << 24) | (std::uint32_t(data[f.offset + 1]) << 16) | (std::uint32_t(data[f.offset + 2]) << 8) | std::uint32_t(data[f.offset + 3]));
                    double base = 0.0;
                    if (t == QStringLiteral("f32")) {
                        float fv = 0.0f;
                        std::memcpy(&fv, &raw32, sizeof(float));
                        base = double(fv);
                    } else if (t == QStringLiteral("i32")) {
                        base = double(static_cast<std::int32_t>(raw32));
                    } else {
                        base = double(raw32);
                    }
                    const double v = base * f.scale + f.offsetAdd;
                    if (std::isfinite(v)) item.numericValue = v;
                    item.valueText = protocolParserDetail::formatNumber(v);
                }
            } else if (t == QStringLiteral("bit")) {
                if (needBytes(1)) {
                    const int bitIdx = std::clamp(f.length, 0, 7);
                    const int bitVal = (data[f.offset] >> bitIdx) & 1;
                    item.numericValue = double(bitVal);
                    item.valueText = QString::number(bitVal);
                }
            } else if (t == QStringLiteral("hex")) {
                const int len = std::max(1, f.length);
                if (needBytes(len)) item.valueText = item.rawText;
            } else if (t == QStringLiteral("ascii") || t == QStringLiteral("utf8")) {
                const int len = std::max(1, f.length);
                if (needBytes(len)) {
                    const QByteArray slice = raw.mid(f.offset, len);
                    item.valueText = (t == QStringLiteral("ascii")) ? QString::fromLatin1(slice).trimmed() : QString::fromUtf8(slice).trimmed();
                }
            } else {
                item.ok = false;
                item.valueText = QStringLiteral("<未知类型:%1>").arg(f.type);
            }
            res.fields.push_back(item);
        }
        return res;
    }

    if (rule.mode == QStringLiteral("regex")) {
        if (rule.matchPattern.isEmpty()) return res;
        const QRegularExpression re(rule.matchPattern);
        if (!re.isValid()) return res;
        const QString text = protocolParserDetail::decodeBytesText(raw, rule.encoding);
        const auto m = re.match(text);
        if (!m.hasMatch()) return res;
        res.matched = true;
        int autoGroup = 1;
        for (const auto& f : rule.fields) {
            DecodedFieldValue item;
            item.ruleId = rule.id;
            item.fieldId = f.id;
            item.ruleName = rule.name;
            item.fieldName = f.name;
            item.unit = f.unit;
            QString captured;
            if (!f.path.trimmed().isEmpty()) {
                captured = m.captured(f.path.trimmed());
            } else {
                const int idx = f.offset > 0 ? f.offset : autoGroup;
                captured = m.captured(idx);
            }
            ++autoGroup;
            item.rawText = captured;
            bool numOk = false;
            const double num = captured.trimmed().toDouble(&numOk);
            if (numOk && std::isfinite(num)) {
                const double scaled = num * f.scale + f.offsetAdd;
                item.numericValue = scaled;
                if (std::abs(f.scale - 1.0) > 1e-12 || std::abs(f.offsetAdd) > 1e-12)
                    item.valueText = protocolParserDetail::formatNumber(scaled);
                else
                    item.valueText = captured;
            } else {
                item.valueText = captured;
            }
            res.fields.push_back(item);
        }
        return res;
    }

    if (rule.mode == QStringLiteral("json")) {
        const QString text = protocolParserDetail::decodeBytesText(raw, rule.encoding).trimmed();
        QJsonParseError err;
        const auto doc = QJsonDocument::fromJson(text.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) return res;
        const QJsonValue root(doc.object());
        if (!rule.matchPattern.trimmed().isEmpty()) {
            const QStringList conds = rule.matchPattern.split(QRegularExpression(QStringLiteral("[,;\\n]+")), Qt::SkipEmptyParts);
            for (const auto& cond : conds) {
                const int eq = cond.indexOf('=');
                if (eq > 0) {
                    const QString k = cond.left(eq).trimmed();
                    const QString expected = cond.mid(eq + 1).trimmed();
                    const auto actual = protocolParserDetail::resolveJsonPath(root, k);
                    if (actual.isUndefined() || protocolParserDetail::jsonValueToString(actual) != expected)
                        return res;
                } else {
                    if (protocolParserDetail::resolveJsonPath(root, cond.trimmed()).isUndefined())
                        return res;
                }
            }
        }
        res.matched = true;
        for (const auto& f : rule.fields) {
            DecodedFieldValue item;
            item.ruleId = rule.id;
            item.fieldId = f.id;
            item.ruleName = rule.name;
            item.fieldName = f.name;
            item.unit = f.unit;
            const QString keyPath = f.path.trimmed().isEmpty() ? f.name : f.path.trimmed();
            const auto val = protocolParserDetail::resolveJsonPath(root, keyPath);
            if (val.isUndefined()) {
                item.ok = false;
                item.valueText = QStringLiteral("<缺失>");
            } else if (val.isDouble()) {
                const double scaled = val.toDouble() * f.scale + f.offsetAdd;
                item.numericValue = scaled;
                item.rawText = protocolParserDetail::formatNumber(val.toDouble());
                item.valueText = protocolParserDetail::formatNumber(scaled);
            } else if (val.isBool()) {
                item.numericValue = val.toBool() ? 1.0 : 0.0;
                item.rawText = protocolParserDetail::jsonValueToString(val);
                item.valueText = item.rawText;
            } else {
                item.rawText = protocolParserDetail::jsonValueToString(val);
                item.valueText = item.rawText;
            }
            res.fields.push_back(item);
        }
        return res;
    }

    return res;
}

inline QVector<ProtocolParseResult> parseFrameWithRules(const QVector<ProtocolParserRule>& rules, const QByteArray& raw) {
    QVector<ProtocolParseResult> out;
    for (const auto& rule : rules) {
        auto r = evaluateProtocolParserRule(rule, raw);
        if (r.matched) out.push_back(std::move(r));
    }
    return out;
}

inline QVector<ParsedSample> extractTypedSamplesFromResults(const QVector<ProtocolParseResult>& results,
                                                            std::uint64_t timestampUs,
                                                            std::uint64_t connectionId,
                                                            std::uint64_t sequence) {
    QVector<ParsedSample> samples;
    for (const auto& r : results) {
        for (const auto& f : r.fields) {
            if (!f.ok || !f.numericValue.has_value() || !std::isfinite(*f.numericValue)) continue;
            ParsedSample s;
            s.channelKey = f.stableChannelKey();
            s.ruleId = f.ruleId;
            s.fieldId = f.fieldId;
            s.ruleName = f.ruleName;
            s.fieldName = f.fieldName;
            s.unit = f.unit;
            s.value = *f.numericValue;
            s.timestampUs = timestampUs;
            s.connectionId = connectionId;
            s.sequence = sequence;
            samples.push_back(std::move(s));
        }
    }
    return samples;
}

// VOFA+ FireWater streaming line decoder ("ch0,ch1,ch2\n" or "tag:ch0,ch1\n")
class FireWaterDecoder {
public:
    static constexpr int kMaxChannels = 32;
    static constexpr qsizetype kMaxLineBytes = 16384;

    void reset() { buffer_.clear(); }

    QVector<ParsedSample> feed(const QByteArray& chunk, std::uint64_t timestampUs,
                               std::uint64_t connectionId, std::uint64_t sequence) {
        QVector<ParsedSample> out;
        if (chunk.isEmpty()) return out;
        buffer_.append(chunk);
        if (buffer_.size() > kMaxLineBytes * 2)
            buffer_ = buffer_.right(kMaxLineBytes);
        for (;;) {
            const qsizetype nl = buffer_.indexOf('\n');
            if (nl < 0) break;
            QByteArray line = buffer_.left(nl);
            buffer_.remove(0, nl + 1);
            if (line.endsWith('\r')) line.chop(1);
            const QString text = QString::fromUtf8(line).trimmed();
            if (text.isEmpty()) continue;
            QString prefix = QStringLiteral("FireWater");
            QString body = text;
            const int colon = text.indexOf(':');
            if (colon > 0 && colon < 32) {
                prefix = text.left(colon).trimmed();
                body = text.mid(colon + 1).trimmed();
            }
            const QStringList parts = body.split(',', Qt::SkipEmptyParts);
            if (parts.isEmpty() || parts.size() > kMaxChannels) continue;
            QVector<double> vals;
            vals.reserve(parts.size());
            bool allOk = true;
            for (const auto& p : parts) {
                bool ok = false;
                const double v = p.trimmed().toDouble(&ok);
                if (!ok || !std::isfinite(v)) { allOk = false; break; }
                vals.push_back(v);
            }
            if (!allOk) continue;
            for (int ch = 0; ch < vals.size(); ++ch) {
                ParsedSample s;
                s.ruleId = QStringLiteral("firewater:") + prefix;
                s.fieldId = QStringLiteral("ch%1").arg(ch);
                s.channelKey = s.ruleId + QLatin1Char('/') + s.fieldId;
                s.ruleName = prefix;
                s.fieldName = QStringLiteral("CH%1").arg(ch);
                s.value = vals[ch];
                s.timestampUs = timestampUs;
                s.connectionId = connectionId;
                s.sequence = sequence;
                out.push_back(std::move(s));
            }
        }
        return out;
    }

private:
    QByteArray buffer_;
};

// VOFA+ JustFloat streaming binary decoder (little-endian float[] + tail 00 00 80 7F)
// Handles split tail markers across chunks, bad-frame resync, and max channel cap.
class JustFloatDecoder {
public:
    static constexpr int kMaxChannels = 32;
    static constexpr qsizetype kMaxBufferBytes = 4096;

    void reset() { buffer_.clear(); resyncDrops_ = 0; }
    std::uint64_t resyncDrops() const { return resyncDrops_; }

    QVector<ParsedSample> feed(const QByteArray& chunk, std::uint64_t timestampUs,
                               std::uint64_t connectionId, std::uint64_t sequence) {
        QVector<ParsedSample> out;
        if (chunk.isEmpty()) return out;
        static const QByteArray kTail("\x00\x00\x80\x7f", 4);
        buffer_.append(chunk);
        if (buffer_.size() > kMaxBufferBytes) {
            ++resyncDrops_;
            buffer_ = buffer_.right(kMaxChannels * 4 + 4);
        }
        for (;;) {
            const qsizetype tailPos = buffer_.indexOf(kTail);
            if (tailPos < 0) break;
            const QByteArray payload = buffer_.left(tailPos);
            buffer_.remove(0, tailPos + 4);
            if (payload.isEmpty() || (payload.size() % 4) != 0 || payload.size() > kMaxChannels * 4) {
                ++resyncDrops_;
                continue;
            }
            const int chCount = int(payload.size() / 4);
            const auto* raw = reinterpret_cast<const std::uint8_t*>(payload.constData());
            for (int ch = 0; ch < chCount; ++ch) {
                const int off = ch * 4;
                const std::uint32_t bits = std::uint32_t(raw[off])
                    | (std::uint32_t(raw[off + 1]) << 8)
                    | (std::uint32_t(raw[off + 2]) << 16)
                    | (std::uint32_t(raw[off + 3]) << 24);
                float fv = 0.0f;
                std::memcpy(&fv, &bits, sizeof(float));
                if (!std::isfinite(fv)) continue;
                ParsedSample s;
                s.ruleId = QStringLiteral("justfloat");
                s.fieldId = QStringLiteral("ch%1").arg(ch);
                s.channelKey = s.ruleId + QLatin1Char('/') + s.fieldId;
                s.ruleName = QStringLiteral("JustFloat");
                s.fieldName = QStringLiteral("CH%1").arg(ch);
                s.value = double(fv);
                s.timestampUs = timestampUs;
                s.connectionId = connectionId;
                s.sequence = sequence;
                out.push_back(std::move(s));
            }
        }
        return out;
    }

private:
    QByteArray buffer_;
    std::uint64_t resyncDrops_ = 0;
};

inline QVector<ProtocolParserRule> builtinProtocolParserPresets() {
    QVector<ProtocolParserRule> presets;

    {
        ProtocolParserRule r;
        r.id = QStringLiteral("preset-modbus-03");
        r.name = QStringLiteral("Modbus RTU 保持寄存器 (03)");
        r.mode = QStringLiteral("binary");
        r.matchPattern = QStringLiteral("?? 03");
        r.fields = {
            {QStringLiteral("从机地址"), QStringLiteral("u8"), 0, 1, QStringLiteral("BE"), {}, 1.0, 0.0, {}, QStringLiteral("slave")},
            {QStringLiteral("字节数"), QStringLiteral("u8"), 2, 1, QStringLiteral("BE"), {}, 1.0, 0.0, QStringLiteral("B"), QStringLiteral("byte_count")},
            {QStringLiteral("寄存器1"), QStringLiteral("u16"), 3, 2, QStringLiteral("BE"), {}, 0.1, 0.0, {}, QStringLiteral("reg1")},
            {QStringLiteral("寄存器2"), QStringLiteral("u16"), 5, 2, QStringLiteral("BE"), {}, 0.1, 0.0, {}, QStringLiteral("reg2")},
        };
        presets.push_back(r);
    }
    {
        ProtocolParserRule r;
        r.id = QStringLiteral("preset-aa55-bin");
        r.name = QStringLiteral("自定义二进制帧 (AA 55)");
        r.mode = QStringLiteral("binary");
        r.matchPattern = QStringLiteral("AA 55");
        r.fields = {
            {QStringLiteral("命令字"), QStringLiteral("u8"), 2, 1, QStringLiteral("BE"), {}, 1.0, 0.0, {}, QStringLiteral("cmd")},
            {QStringLiteral("温度"), QStringLiteral("i16"), 3, 2, QStringLiteral("BE"), {}, 0.1, 0.0, QStringLiteral("℃"), QStringLiteral("temp")},
            {QStringLiteral("湿度"), QStringLiteral("u16"), 5, 2, QStringLiteral("BE"), {}, 0.1, 0.0, QStringLiteral("%RH"), QStringLiteral("hum")},
            {QStringLiteral("状态码"), QStringLiteral("u8"), 7, 1, QStringLiteral("BE"), {}, 1.0, 0.0, {}, QStringLiteral("status")},
        };
        presets.push_back(r);
    }
    {
        ProtocolParserRule r;
        r.id = QStringLiteral("preset-at-temp");
        r.name = QStringLiteral("AT / 串口温湿度文本");
        r.mode = QStringLiteral("regex");
        r.matchPattern = QStringLiteral("\\+TEMP:(-?\\d+(?:\\.\\d+)?),HUM:(\\d+(?:\\.\\d+)?)");
        r.fields = {
            {QStringLiteral("温度"), QStringLiteral("group"), 1, 0, QStringLiteral("BE"), {}, 1.0, 0.0, QStringLiteral("℃"), QStringLiteral("temp")},
            {QStringLiteral("湿度"), QStringLiteral("group"), 2, 0, QStringLiteral("BE"), {}, 1.0, 0.0, QStringLiteral("%RH"), QStringLiteral("hum")},
        };
        presets.push_back(r);
    }
    {
        ProtocolParserRule r;
        r.id = QStringLiteral("preset-json-tel");
        r.name = QStringLiteral("JSON 遥测上报");
        r.mode = QStringLiteral("json");
        r.matchPattern = QString();
        r.fields = {
            {QStringLiteral("命令"), QStringLiteral("path"), 0, 0, QStringLiteral("BE"), QStringLiteral("cmd"), 1.0, 0.0, {}, QStringLiteral("cmd")},
            {QStringLiteral("温度"), QStringLiteral("path"), 0, 0, QStringLiteral("BE"), QStringLiteral("temp"), 1.0, 0.0, QStringLiteral("℃"), QStringLiteral("temp")},
            {QStringLiteral("电压"), QStringLiteral("path"), 0, 0, QStringLiteral("BE"), QStringLiteral("volt"), 1.0, 0.0, QStringLiteral("V"), QStringLiteral("volt")},
            {QStringLiteral("状态"), QStringLiteral("path"), 0, 0, QStringLiteral("BE"), QStringLiteral("status"), 1.0, 0.0, {}, QStringLiteral("status")},
        };
        presets.push_back(r);
    }
    return presets;
}

// Parses "addr=01, reg=00 02" or newline/semicolon-separated key=value pairs.
inline QMap<QString, QString> parseQuickVars(const QString& text) {
    QMap<QString, QString> vars;
    const QStringList entries = text.split(QRegularExpression(QStringLiteral("[,;\\n]+")), Qt::SkipEmptyParts);
    for (const auto& entry : entries) {
        const int eq = entry.indexOf('=');
        if (eq <= 0) continue;
        const QString k = entry.left(eq).trimmed();
        const QString v = entry.mid(eq + 1).trimmed();
        if (!k.isEmpty()) vars.insert(k, v);
    }
    return vars;
}

// Replaces {{key}} placeholders using vars; unknown placeholders stay untouched.
inline QString substituteCommandVars(const QString& input, const QMap<QString, QString>& vars) {
    if (vars.isEmpty() || !input.contains(QStringLiteral("{{"))) return input;
    QString out = input;
    for (auto it = vars.cbegin(); it != vars.cend(); ++it)
        out.replace(QStringLiteral("{{%1}}").arg(it.key()), it.value());
    return out;
}

struct BatchScriptStep {
    bool isDelay = false;
    int delayMs = 0;
    bool hex = true;
    QString payload;
    QString label;
};

inline QVector<BatchScriptStep> parseBatchScript(const QString& script, bool defaultHex, int defaultDelayMs) {
    QVector<BatchScriptStep> steps;
    const QStringList lines = script.split('\n');
    int lineNo = 0;
    for (QString rawLine : lines) {
        ++lineNo;
        if (rawLine.endsWith('\r')) rawLine.chop(1);
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith('#') || trimmed.startsWith(QStringLiteral("//")))
            continue;
        if (trimmed.startsWith(QStringLiteral("@delay"), Qt::CaseInsensitive)) {
            bool ok = false;
            const int ms = trimmed.mid(6).trimmed().toInt(&ok);
            if (ok && ms > 0) {
                BatchScriptStep s;
                s.isDelay = true;
                s.delayMs = std::clamp(ms, 1, 600000);
                s.label = QStringLiteral("延时 %1 ms").arg(s.delayMs);
                steps.push_back(s);
            }
            continue;
        }
        BatchScriptStep s;
        s.isDelay = false;
        s.delayMs = std::max(0, defaultDelayMs);
        if (trimmed.startsWith(QStringLiteral("@hex "), Qt::CaseInsensitive)) {
            s.hex = true;
            s.payload = trimmed.mid(5).trimmed();
        } else if (trimmed.startsWith(QStringLiteral("@text "), Qt::CaseInsensitive)) {
            s.hex = false;
            s.payload = trimmed.mid(6);
        } else {
            s.hex = defaultHex;
            s.payload = trimmed;
        }
        s.label = QStringLiteral("第 %1 行").arg(lineNo);
        if (!s.payload.isEmpty()) steps.push_back(s);
    }
    return steps;
}

} // namespace portbridge
