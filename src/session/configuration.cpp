#include "session_private.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSet>
#include <cmath>
#include <chrono>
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
namespace {
void fail(QString* error, const QString& message) { if (error) *error = message; }
bool keys(const QJsonObject& o, const QStringList& fields) {
    if (o.size() != fields.size()) return false;
    for (const auto& field : fields) if (!o.contains(field)) return false;
    return true;
}
bool integer(const QJsonValue& v, double low, double high) {
    return v.isDouble() && std::isfinite(v.toDouble()) && std::floor(v.toDouble()) == v.toDouble() && v.toDouble() >= low && v.toDouble() <= high;
}
QString kindName(TransportKind k) {
    switch (k) { case TransportKind::Serial: return "serial"; case TransportKind::TcpClient: return "tcpClient"; case TransportKind::TcpServer: return "tcpServer"; case TransportKind::Udp: return "udp"; }
    return {};
}
QJsonObject profileJson(const ConnectionConfig& c) {
    QJsonObject o{{"name", detail::text(c.name)}, {"kind", kindName(c.kind)}, {"localAddress", detail::text(c.localAddress)}, {"localPort", c.localPort}, {"remoteAddress", detail::text(c.remoteAddress)}, {"remotePort", c.remotePort}, {"serialPort", detail::text(c.serialPort)}, {"baudRate", c.baudRate}, {"dataBits", c.dataBits}, {"parity", detail::text(c.parity)}, {"stopBits", detail::text(c.stopBits)}, {"flowControl", detail::text(c.flowControl)}, {"receiveBufferBytes", double(c.receiveBufferBytes)}, {"sendBufferBytes", double(c.sendBufferBytes)}, {"sendQueueBytes", double(c.sendQueueBytes)}, {"connectTimeoutMs", c.connectTimeoutMs}, {"sequenceAnalysis", c.sequenceAnalysis}, {"sequenceOffset", double(c.sequenceOffset)}, {"sequenceBigEndian", c.sequenceBigEndian}, {"sequenceWindow", double(c.sequenceWindow)}};
    if (!c.framingMode.empty() && c.framingMode != "none") {
        o["framingMode"] = detail::text(c.framingMode);
        o["framingTimeoutMs"] = c.framingTimeoutMs;
        o["framingDelimiter"] = detail::text(c.framingDelimiter);
    } else if (c.framingTimeoutMs != 20 || (!c.framingDelimiter.empty() && c.framingDelimiter != "0D0A")) {
        o["framingTimeoutMs"] = c.framingTimeoutMs;
        o["framingDelimiter"] = detail::text(c.framingDelimiter);
    }
    if (c.dtr) o["dtr"] = true;
    if (c.rts) o["rts"] = true;
    if (c.udpBroadcast) o["udpBroadcast"] = true;
    if (c.tcpKeepAlive) o["tcpKeepAlive"] = true;
    if (c.autoReconnect) { o["autoReconnect"] = true; o["reconnectIntervalMs"] = c.reconnectIntervalMs; }
    else if (c.reconnectIntervalMs != 3000) o["reconnectIntervalMs"] = c.reconnectIntervalMs;
    if (!c.multicastGroup.empty()) o["multicastGroup"] = detail::text(c.multicastGroup);
    return o;
}
bool validIpv4Multicast(const std::string& s) {
    if (s.empty()) return true;
    const auto parts = detail::text(s).split('.');
    if (parts.size() != 4) return false;
    int octets[4]{};
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        octets[i] = parts[i].toInt(&ok);
        if (!ok || parts[i].isEmpty() || octets[i] < 0 || octets[i] > 255) return false;
    }
    return octets[0] >= 224 && octets[0] <= 239;
}
bool decodeProfile(const QJsonObject& o, ConnectionConfig& c) {
    ConnectionConfig defaults;
    const auto reference = profileJson(defaults);
    auto required = o;
    for (const auto& opt : {"framingMode", "framingTimeoutMs", "framingDelimiter", "dtr", "rts", "udpBroadcast", "tcpKeepAlive", "autoReconnect", "reconnectIntervalMs", "multicastGroup"})
        required.remove(opt);
    if (!keys(required, reference.keys())) return false;
    for (const auto& field : {"name", "kind", "localAddress", "remoteAddress", "serialPort", "parity", "stopBits", "flowControl"})
        if (!o[field].isString() || o[field].toString().size() > 4096) return false;
    if (o.contains("framingMode") && (!o["framingMode"].isString() || o["framingMode"].toString().size() > 64)) return false;
    if (o.contains("framingTimeoutMs") && !integer(o["framingTimeoutMs"], 5, 5000)) return false;
    if (o.contains("framingDelimiter") && (!o["framingDelimiter"].isString() || o["framingDelimiter"].toString().size() > 128)) return false;
    if (o.contains("reconnectIntervalMs") && !integer(o["reconnectIntervalMs"], 200, 60000)) return false;
    if (o.contains("multicastGroup") && (!o["multicastGroup"].isString() || o["multicastGroup"].toString().size() > 64)) return false;
    for (const auto& flag : {"dtr", "rts", "udpBroadcast", "tcpKeepAlive", "autoReconnect"})
        if (o.contains(flag) && !o[flag].isBool()) return false;
    const auto kind = o["kind"].toString();
    if (kind == "serial") c.kind = TransportKind::Serial;
    else if (kind == "tcpClient") c.kind = TransportKind::TcpClient;
    else if (kind == "tcpServer") c.kind = TransportKind::TcpServer;
    else if (kind == "udp") c.kind = TransportKind::Udp;
    else return false;
    if (!integer(o["localPort"], 0, 65535) || !integer(o["remotePort"], 0, 65535) || !integer(o["baudRate"], 1, 4000000) || !integer(o["dataBits"], 5, 8) || !integer(o["connectTimeoutMs"], 1, 600000) || !integer(o["sequenceOffset"], 0, 67108856) || !integer(o["sequenceWindow"], 1, 1048576)) return false;
    for (const auto& field : {"receiveBufferBytes", "sendBufferBytes", "sendQueueBytes"}) if (!integer(o[field], 1, 1073741824)) return false;
    if (!o["sequenceAnalysis"].isBool() || !o["sequenceBigEndian"].isBool()) return false;
    c.name = detail::utf8(o["name"].toString()); c.localAddress = detail::utf8(o["localAddress"].toString()); c.remoteAddress = detail::utf8(o["remoteAddress"].toString()); c.serialPort = detail::utf8(o["serialPort"].toString());
    c.parity = detail::utf8(o["parity"].toString()); c.stopBits = detail::utf8(o["stopBits"].toString()); c.flowControl = detail::utf8(o["flowControl"].toString());
    c.localPort = std::uint16_t(o["localPort"].toInt()); c.remotePort = std::uint16_t(o["remotePort"].toInt()); c.baudRate = o["baudRate"].toInt(); c.dataBits = o["dataBits"].toInt(); c.connectTimeoutMs = o["connectTimeoutMs"].toInt();
    c.receiveBufferBytes = size_t(o["receiveBufferBytes"].toDouble()); c.sendBufferBytes = size_t(o["sendBufferBytes"].toDouble()); c.sendQueueBytes = size_t(o["sendQueueBytes"].toDouble());
    c.sequenceAnalysis = o["sequenceAnalysis"].toBool(); c.sequenceOffset = size_t(o["sequenceOffset"].toDouble()); c.sequenceBigEndian = o["sequenceBigEndian"].toBool(); c.sequenceWindow = size_t(o["sequenceWindow"].toDouble());
    c.framingMode = o.contains("framingMode") ? detail::utf8(o["framingMode"].toString()) : "none";
    c.framingTimeoutMs = o.contains("framingTimeoutMs") ? o["framingTimeoutMs"].toInt() : 20;
    c.framingDelimiter = o.contains("framingDelimiter") ? detail::utf8(o["framingDelimiter"].toString()) : "0D0A";
    c.dtr = o.value("dtr").toBool(false);
    c.rts = o.value("rts").toBool(false);
    c.udpBroadcast = o.value("udpBroadcast").toBool(false);
    c.tcpKeepAlive = o.value("tcpKeepAlive").toBool(false);
    c.autoReconnect = o.value("autoReconnect").toBool(false);
    c.reconnectIntervalMs = o.contains("reconnectIntervalMs") ? o["reconnectIntervalMs"].toInt() : 3000;
    c.multicastGroup = o.contains("multicastGroup") ? detail::utf8(o["multicastGroup"].toString()) : std::string();
    return detail::validateConfig(c).isEmpty();
}
bool readRoot(const QString& path, const QString& member, QJsonArray& array, QString* error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { fail(error, f.errorString()); return false; }
    if (f.size() > 16 * 1024 * 1024) { fail(error, "Configuration exceeds 16 MiB"); return false; }
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(f.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject()) { fail(error, "Invalid JSON: " + parse.errorString()); return false; }
    const auto o = doc.object();
    if (!keys(o, {"schemaVersion", member}) || !integer(o["schemaVersion"], 1, 1) || !o[member].isArray() || o[member].toArray().size() > 10000) { fail(error, "Unsupported schema or invalid " + member); return false; }
    array = o[member].toArray(); return true;
}
bool writeRoot(const QString& path, const QString& member, const QJsonArray& array, QString* error) {
    const auto bytes = QJsonDocument(QJsonObject{{"schemaVersion", 1}, {member, array}}).toJson();
    if (bytes.size() > 16 * 1024 * 1024) { fail(error, "Configuration exceeds 16 MiB"); return false; }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { fail(error, f.errorString()); return false; }
    if (f.write(bytes) != bytes.size() || !f.commit()) { fail(error, f.errorString()); return false; }
    fail(error, {}); return true;
}
QVector<ConnectionConfig> defaults() {
    QVector<ConnectionConfig> out;
    for (auto kind : {TransportKind::Serial, TransportKind::TcpClient, TransportKind::TcpServer, TransportKind::Udp}) {
        ConnectionConfig c; c.kind = kind;
        c.name = kind == TransportKind::Serial ? "Serial" : kind == TransportKind::TcpClient ? "TCP Client" : kind == TransportKind::TcpServer ? "TCP Server" : "UDP";
        if (kind == TransportKind::TcpClient) {
            c.localAddress = "0.0.0.0";
            c.localPort = 0;
            c.remotePort = 9000;
        }
        out.push_back(c);
    }
    return out;
}
}
namespace detail {
std::uint64_t nowUs() { return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()); }
QString rootStorageDirectory() {
    QSettings settings;
    const auto path = settings.value("storage/directory", QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).toString();
    QDir().mkpath(path);
    return path;
}
QString storageDirectory() {
    const QString root = rootStorageDirectory();
    QSettings settings;
    const QString activeProj = settings.value("project/activeId", QStringLiteral("default")).toString().trimmed();
    if (activeProj.isEmpty() || activeProj == QStringLiteral("default"))
        return root;
    static const QRegularExpression safeId(QStringLiteral("^[A-Za-z0-9_\\-]{1,80}$"));
    if (!safeId.match(activeProj).hasMatch())
        return root;
    const QString projDir = QDir(root).filePath(QStringLiteral("projects/") + activeProj);
    QDir().mkpath(projDir);
    return projDir;
}
QString validateConfig(const ConnectionConfig& c) {
    if (kindName(c.kind).isEmpty()) return "Unknown transport";
    if (c.name.empty() || c.name.size() > 4096) return "Profile name is required";
    if (c.localAddress.empty() || c.remoteAddress.empty() || c.localAddress.size() > 4096 || c.remoteAddress.size() > 4096 || c.serialPort.size() > 4096) return "Invalid address";
    if ((c.kind == TransportKind::TcpClient || c.kind == TransportKind::Udp) && !c.remotePort) return "Remote port must be 1..65535";
    if (c.sequenceAnalysis && c.kind != TransportKind::Udp) return "Sequence analysis requires UDP datagrams; stream framing is not configured";
    if (c.baudRate <= 0 || c.baudRate > 4000000 || c.dataBits < 5 || c.dataBits > 8) return "Invalid serial baud rate or data bits";
    if (c.parity != "None" && c.parity != "Even" && c.parity != "Odd" && c.parity != "Mark" && c.parity != "Space") return "Invalid serial parity";
    if (c.stopBits != "1" && c.stopBits != "1.5" && c.stopBits != "2") return "Invalid serial stop bits";
    if (c.flowControl != "None" && c.flowControl != "Hardware" && c.flowControl != "Software") return "Invalid serial flow control";
    if (!c.receiveBufferBytes || c.receiveBufferBytes > 1073741824 || !c.sendBufferBytes || c.sendBufferBytes > 1073741824 || !c.sendQueueBytes || c.sendQueueBytes > 1073741824 || c.connectTimeoutMs < 1 || c.connectTimeoutMs > 600000 || c.sequenceOffset > 67108856 || !c.sequenceWindow || c.sequenceWindow > 1048576) return "Buffer, timeout or sequence setting out of range";
    const auto mode = c.framingMode.empty() ? std::string("none") : c.framingMode;
    if (mode != "none" && mode != "timeout" && mode != "delimiter") return "Invalid framing mode";
    if (c.framingTimeoutMs < 5 || c.framingTimeoutMs > 5000) return "Framing timeout must be 5..5000 ms";
    if (mode == "delimiter") {
        QString delimErr;
        const auto delim = encodePayload(detail::text(c.framingDelimiter), true, "UTF-8", "none", &delimErr);
        if (!delimErr.isEmpty() || delim.isEmpty() || delim.size() > 64) return "Framing delimiter requires 1..64 valid HEX bytes";
    }
    if (c.reconnectIntervalMs < 200 || c.reconnectIntervalMs > 60000) return "Reconnect interval must be 200..60000 ms";
    if (!validIpv4Multicast(c.multicastGroup)) return "Multicast group must be a valid IPv4 multicast address (224.0.0.0..239.255.255.255)";
    return {};
}
}
QByteArray encodePayload(const QString& input, bool hex, const QString& encoding, const QString& eol, QString* error) {
    fail(error, {}); QByteArray out;
    if (encoding != "ASCII" && encoding != "UTF-8" && encoding != "GBK" && encoding != "Latin-1") {
        fail(error, "Encoding must be UTF-8, GBK, ASCII or Latin-1");
        return {};
    }
    if (hex) {
        int first = -1;
        for (qsizetype i = 0; i < input.size(); ++i) {
            const auto c = input[i]; if (c.isSpace()) continue;
            const ushort u = c.unicode();
            int digit = u >= '0' && u <= '9' ? u - '0' : u >= 'A' && u <= 'F' ? u - 'A' + 10 : u >= 'a' && u <= 'f' ? u - 'a' + 10 : -1;
            if (digit < 0) { fail(error, QString("Invalid HEX character at position %1").arg(i + 1)); return {}; }
            if (first < 0) first = digit; else { out.append(char(first * 16 + digit)); first = -1; }
        }
        if (first >= 0) { fail(error, "HEX requires complete pairs of digits"); return {}; }
    } else {
        for (qsizetype i = 0; i < input.size(); ++i) {
            if (encoding == "ASCII" && input[i].unicode() > 127) { fail(error, QString("Non-ASCII character at position %1").arg(i + 1)); return {}; }
            if (encoding == "Latin-1" && input[i].unicode() > 255) { fail(error, QString("Non-Latin-1 character at position %1").arg(i + 1)); return {}; }
            if (input[i].isHighSurrogate()) { if (i + 1 >= input.size() || !input[i + 1].isLowSurrogate()) { fail(error, "Unpaired UTF-16 surrogate"); return {}; } ++i; }
            else if (input[i].isLowSurrogate()) { fail(error, "Unpaired UTF-16 surrogate"); return {}; }
        }
        if (encoding == "UTF-8" || encoding == "ASCII") {
            out = input.toUtf8();
        } else if (encoding == "Latin-1") {
            out = input.toLatin1();
        } else if (encoding == "GBK") {
            if (!input.isEmpty()) {
#ifdef _WIN32
                BOOL usedDefault = FALSE;
                const int needed = WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, reinterpret_cast<LPCWSTR>(input.utf16()), int(input.size()), nullptr, 0, nullptr, &usedDefault);
                if (needed <= 0 || usedDefault) { fail(error, "Input contains characters not representable in GBK"); return {}; }
                out.resize(needed);
                WideCharToMultiByte(936, WC_NO_BEST_FIT_CHARS, reinterpret_cast<LPCWSTR>(input.utf16()), int(input.size()), out.data(), needed, nullptr, &usedDefault);
                if (usedDefault) { fail(error, "Input contains characters not representable in GBK"); return {}; }
#else
                fail(error, "GBK encoding is not available on this platform");
                return {};
#endif
            }
        }
    }
    if (eol == "CR") out.append('\r'); else if (eol == "LF") out.append('\n'); else if (eol == "CRLF") out.append("\r\n"); else if (eol != "none") { fail(error, "EOL must be none, CR, LF or CRLF"); return {}; }
    return out;
}
QByteArray appendChecksum(const QByteArray& payload, const QString& kind, QString* error) {
    fail(error, {});
    if (kind.isEmpty() || kind == "none") return payload;
    QByteArray out = payload;
    if (kind == "ModbusCRC16") {
        std::uint16_t crc = 0xFFFF;
        for (unsigned char b : payload) {
            crc ^= std::uint16_t(b);
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc & 1u) ? std::uint16_t((crc >> 1) ^ 0xA001u) : std::uint16_t(crc >> 1);
        }
        out.append(char(crc & 0xFF));
        out.append(char((crc >> 8) & 0xFF));
        return out;
    }
    if (kind == "CRC16CCITT") {
        std::uint16_t crc = 0xFFFF;
        for (unsigned char b : payload) {
            crc ^= std::uint16_t(std::uint16_t(b) << 8);
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc & 0x8000u) ? std::uint16_t((crc << 1) ^ 0x1021u) : std::uint16_t(crc << 1);
        }
        out.append(char((crc >> 8) & 0xFF));
        out.append(char(crc & 0xFF));
        return out;
    }
    if (kind == "CRC32") {
        std::uint32_t crc = 0xFFFFFFFFu;
        for (unsigned char b : payload) {
            crc ^= std::uint32_t(b);
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
        crc ^= 0xFFFFFFFFu;
        for (int i = 0; i < 4; ++i) out.append(char((crc >> (8 * i)) & 0xFF));
        return out;
    }
    if (kind == "XOR") {
        std::uint8_t acc = 0;
        for (unsigned char b : payload) acc ^= b;
        out.append(char(acc));
        return out;
    }
    if (kind == "Sum8") {
        std::uint8_t acc = 0;
        for (unsigned char b : payload) acc = std::uint8_t(acc + b);
        out.append(char(acc));
        return out;
    }
    fail(error, "Unsupported checksum kind: " + kind);
    return {};
}
QString formatHex(const SharedBytes& bytes) {
    if (!bytes || bytes->empty()) return {};
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes->data()), qsizetype(bytes->size())).toHex(' ').toUpper());
}
bool importProfiles(const QString& path, QVector<ConnectionConfig>* profiles, QString* error) {
    fail(error, {}); if (!profiles) { fail(error, "Missing profiles destination"); return false; }
    QJsonArray array; if (!readRoot(path, "profiles", array, error)) return false;
    QVector<ConnectionConfig> candidate;
    for (const auto& value : array) { ConnectionConfig c; if (!value.isObject() || !decodeProfile(value.toObject(), c)) { fail(error, QString("Invalid profile at index %1").arg(candidate.size())); return false; } candidate.push_back(c); }
    *profiles = candidate; return true;
}
bool exportProfiles(const QString& path, const QVector<ConnectionConfig>& profiles, QString* error) {
    QJsonArray array;
    if (profiles.size() > 10000) { fail(error, "Too many profiles"); return false; }
    for (const auto& c : profiles) { const auto message = detail::validateConfig(c); if (!message.isEmpty()) { fail(error, message); return false; } array.append(profileJson(c)); }
    return writeRoot(path, "profiles", array, error);
}
QVector<ConnectionConfig> loadProfilesFromDir(const QString& directory, QString* error) {
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    const auto path = QDir(base).filePath(QStringLiteral("profiles.json"));
    fail(error, {}); if (!QFile::exists(path)) return defaults();
    QVector<ConnectionConfig> profiles; if (!importProfiles(path, &profiles, error)) return defaults(); return profiles;
}
bool saveProfilesToDir(const QString& directory, const QVector<ConnectionConfig>& profiles, QString* error) {
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    QDir().mkpath(base);
    return exportProfiles(QDir(base).filePath(QStringLiteral("profiles.json")), profiles, error);
}
QVector<ConnectionConfig> loadProfiles(QString* error) { return loadProfilesFromDir(detail::storageDirectory(), error); }
bool saveProfiles(const QVector<ConnectionConfig>& profiles, QString* error) { return saveProfilesToDir(detail::storageDirectory(), profiles, error); }
bool importCommands(const QString& path, QVector<Command>* commands, QString* error) {
    fail(error, {}); if (!commands) { fail(error, "Missing commands destination"); return false; }
    QJsonArray array; if (!readRoot(path, "commands", array, error)) return false;
    QVector<Command> candidate;
    for (const auto& value : array) {
        const auto o = value.toObject();
        auto required = o;
        for (const auto& field : {"periodic", "intervalMs", "count", "checksum", "batchChecked", "batchDelayMs", "group"}) required.remove(field);
        if (!value.isObject() || !keys(required, {"name", "input", "hex", "encoding", "eol"}) || !o["hex"].isBool() ||
            (o.contains("periodic") && !o["periodic"].isBool()) ||
            (o.contains("intervalMs") && !integer(o["intervalMs"], 1, 86400000)) ||
            (o.contains("count") && !integer(o["count"], 0, 1000000)) ||
            (o.contains("checksum") && !o["checksum"].isString()) ||
            (o.contains("batchChecked") && !o["batchChecked"].isBool()) ||
            (o.contains("batchDelayMs") && !integer(o["batchDelayMs"], 0, 600000)) ||
            (o.contains("group") && !o["group"].isString())) { fail(error, "Invalid command fields"); return false; }
        for (const auto& field : {"name", "input", "encoding", "eol"}) if (!o[field].isString()) { fail(error, "Invalid command field type"); return false; }
        Command c{o["name"].toString(), o["input"].toString(), o["hex"].toBool(), o["encoding"].toString(), o["eol"].toString()};
        if (o.contains("periodic")) c.periodic = o["periodic"].toBool();
        if (o.contains("intervalMs")) c.intervalMs = o["intervalMs"].toInt();
        if (o.contains("count")) c.count = o["count"].toInt();
        if (o.contains("checksum")) c.checksum = o["checksum"].toString();
        if (o.contains("batchChecked")) c.batchChecked = o["batchChecked"].toBool();
        if (o.contains("batchDelayMs")) c.batchDelayMs = o["batchDelayMs"].toInt();
        if (o.contains("group")) c.group = o["group"].toString();
        QString message;
        QString validationInput = c.input;
        if (c.hex && validationInput.contains(QStringLiteral("{{"))) {
            static const QRegularExpression placeholderRe(QStringLiteral("\\{\\{[^{}]+\\}\\}"));
            validationInput.replace(placeholderRe, QStringLiteral("00"));
        }
        const auto raw = encodePayload(validationInput, c.hex, c.encoding, c.eol, &message);
        if (message.isEmpty()) appendChecksum(raw, c.checksum, &message);
        if (c.name.trimmed().isEmpty() || c.name.size() > 4096 || c.input.size() > 1048576 || !message.isEmpty()) { fail(error, "Invalid command: " + message); return false; }
        candidate.push_back(c);
    }
    *commands = candidate; return true;
}
bool exportCommands(const QString& path, const QVector<Command>& commands, QString* error) {
    QJsonArray array;
    if (commands.size() > 10000) { fail(error, "Too many commands"); return false; }
    for (const auto& c : commands) {
        QString message;
        QString validationInput = c.input;
        if (c.hex && validationInput.contains(QStringLiteral("{{"))) {
            static const QRegularExpression placeholderRe(QStringLiteral("\\{\\{[^{}]+\\}\\}"));
            validationInput.replace(placeholderRe, QStringLiteral("00"));
        }
        const auto raw = encodePayload(validationInput, c.hex, c.encoding, c.eol, &message);
        if (message.isEmpty()) appendChecksum(raw, c.checksum, &message);
        if (c.name.trimmed().isEmpty() || c.name.size() > 4096 || c.input.size() > 1048576 || !message.isEmpty() || c.intervalMs < 1 || c.intervalMs > 86400000 || c.count < 0 || c.count > 1000000) { fail(error, "Invalid command: " + message); return false; }
        QJsonObject item{{"name", c.name}, {"input", c.input}, {"hex", c.hex}, {"encoding", c.encoding}, {"eol", c.eol}, {"periodic", c.periodic}, {"intervalMs", c.intervalMs}, {"count", c.count}};
        if (!c.checksum.isEmpty() && c.checksum != "none") item["checksum"] = c.checksum;
        if (c.batchChecked) item["batchChecked"] = true;
        if (c.batchDelayMs != 200) item["batchDelayMs"] = std::clamp(c.batchDelayMs, 0, 600000);
        if (!c.group.trimmed().isEmpty()) item["group"] = c.group.trimmed();
        array.append(item);
    }
    return writeRoot(path, "commands", array, error);
}
QVector<Command> loadCommandsFromDir(const QString& directory, QString* error) {
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    const auto path = QDir(base).filePath(QStringLiteral("commands.json"));
    fail(error, {}); QVector<Command> commands; if (QFile::exists(path)) importCommands(path, &commands, error); return commands;
}
bool saveCommandsToDir(const QString& directory, const QVector<Command>& commands, QString* error) {
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    QDir().mkpath(base);
    return exportCommands(QDir(base).filePath(QStringLiteral("commands.json")), commands, error);
}
QVector<Command> loadCommands(QString* error) { return loadCommandsFromDir(detail::storageDirectory(), error); }
bool saveCommands(const QVector<Command>& commands, QString* error) { return saveCommandsToDir(detail::storageDirectory(), commands, error); }

QVector<AutoReplyRule> loadAutoReplyRulesFromDir(const QString& directory, QString* error) {
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    const auto path = QDir(base).filePath(QStringLiteral("autoreply.json"));
    fail(error, {});
    QVector<AutoReplyRule> rules;
    if (!QFile::exists(path)) return rules;
    QJsonArray array;
    if (!readRoot(path, "rules", array, error)) return {};
    for (const auto& value : array) {
        if (!value.isObject()) continue;
        const auto o = value.toObject();
        AutoReplyRule r;
        r.name = o.value("name").toString();
        r.enabled = o.value("enabled").toBool(true);
        r.matchMode = o.value("matchMode").toString(QStringLiteral("hex_contains"));
        r.pattern = o.value("pattern").toString();
        r.delayMs = std::clamp(o.value("delayMs").toInt(0), 0, 10000);
        const auto resp = o.value("response").toObject();
        r.response.name = r.name;
        r.response.input = resp.value("input").toString();
        r.response.hex = resp.value("hex").toBool(true);
        r.response.encoding = resp.value("encoding").toString(QStringLiteral("UTF-8"));
        r.response.eol = resp.value("eol").toString(QStringLiteral("none"));
        r.response.checksum = resp.value("checksum").toString(QStringLiteral("none"));
        if (!r.name.trimmed().isEmpty() && !r.pattern.isEmpty())
            rules.push_back(r);
    }
    return rules;
}
bool saveAutoReplyRulesToDir(const QString& directory, const QVector<AutoReplyRule>& rules, QString* error) {
    if (rules.size() > 1000) { fail(error, "Too many auto-reply rules"); return false; }
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    QDir().mkpath(base);
    QJsonArray array;
    for (const auto& r : rules) {
        QJsonObject resp{{"input", r.response.input}, {"hex", r.response.hex}, {"encoding", r.response.encoding}, {"eol", r.response.eol}};
        if (!r.response.checksum.isEmpty() && r.response.checksum != "none") resp["checksum"] = r.response.checksum;
        array.append(QJsonObject{{"name", r.name}, {"enabled", r.enabled}, {"matchMode", r.matchMode}, {"pattern", r.pattern}, {"delayMs", std::clamp(r.delayMs, 0, 10000)}, {"response", resp}});
    }
    return writeRoot(QDir(base).filePath(QStringLiteral("autoreply.json")), "rules", array, error);
}
QVector<AutoReplyRule> loadAutoReplyRules(QString* error) { return loadAutoReplyRulesFromDir(detail::storageDirectory(), error); }
bool saveAutoReplyRules(const QVector<AutoReplyRule>& rules, QString* error) { return saveAutoReplyRulesToDir(detail::storageDirectory(), rules, error); }

QVector<ProtocolParserRule> loadProtocolParserRulesFromDir(const QString& directory, QString* error) {
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    const auto path = QDir(base).filePath(QStringLiteral("parser-rules.json"));
    fail(error, {});
    QVector<ProtocolParserRule> rules;
    if (!QFile::exists(path)) return rules;
    QJsonArray array;
    if (!readRoot(path, "parserRules", array, error)) return {};
    for (const auto& value : array) {
        if (!value.isObject()) continue;
        auto r = ProtocolParserRule::fromJson(value.toObject());
        if (!r.name.trimmed().isEmpty()) rules.push_back(std::move(r));
    }
    return rules;
}
bool saveProtocolParserRulesToDir(const QString& directory, const QVector<ProtocolParserRule>& rules, QString* error) {
    if (rules.size() > 1000) { fail(error, "Too many parser rules"); return false; }
    const QString base = directory.isEmpty() ? detail::storageDirectory() : directory;
    QDir().mkpath(base);
    QJsonArray array;
    for (const auto& r : rules) array.append(r.toJson());
    return writeRoot(QDir(base).filePath(QStringLiteral("parser-rules.json")), "parserRules", array, error);
}
QVector<ProtocolParserRule> loadProtocolParserRules(QString* error) { return loadProtocolParserRulesFromDir(detail::storageDirectory(), error); }
bool saveProtocolParserRules(const QVector<ProtocolParserRule>& rules, QString* error) { return saveProtocolParserRulesToDir(detail::storageDirectory(), rules, error); }
}
