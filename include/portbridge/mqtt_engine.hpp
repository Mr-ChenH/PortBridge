#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>

namespace portbridge {

struct MqttPublishMessage {
    QString topic;
    QByteArray payload;
    int qos = 0;
    bool retain = false;
    std::uint16_t packetId = 0;
};

struct MqttDecodedPacket {
    std::uint8_t packetType = 0; // 1=CONNECT, 2=CONNACK, 3=PUBLISH, 4=PUBACK, 9=SUBACK, 13=PINGRESP
    std::uint8_t flags = 0;
    std::uint8_t connackCode = 0;
    std::uint16_t packetId = 0;
    MqttPublishMessage publish;
    bool valid = false;
    int consumedBytes = 0;
};

inline void mqttAppendVarInt(QByteArray& out, std::uint32_t value) {
    do {
        unsigned char byte = static_cast<unsigned char>(value % 128);
        value /= 128;
        if (value > 0) byte |= 0x80;
        out.append(char(byte));
    } while (value > 0);
}

inline void mqttAppendString(QByteArray& out, const QByteArray& utf8) {
    const std::uint16_t len = static_cast<std::uint16_t>(std::min<qsizetype>(utf8.size(), 65535));
    out.append(char((len >> 8) & 0xFF));
    out.append(char(len & 0xFF));
    out.append(utf8.constData(), len);
}

inline QByteArray buildMqttConnect(const QString& clientId,
                                   const QString& username,
                                   const QString& password,
                                   std::uint16_t keepAliveSec = 30,
                                   bool cleanSession = true) {
    QByteArray varHeader;
    mqttAppendString(varHeader, QByteArrayLiteral("MQTT"));
    varHeader.append(char(0x04)); // MQTT 3.1.1
    unsigned char flags = cleanSession ? 0x02 : 0x00;
    const bool hasUser = !username.isEmpty();
    const bool hasPass = !password.isEmpty() && hasUser;
    if (hasUser) flags |= 0x80;
    if (hasPass) flags |= 0x40;
    varHeader.append(char(flags));
    varHeader.append(char((keepAliveSec >> 8) & 0xFF));
    varHeader.append(char(keepAliveSec & 0xFF));

    QByteArray payload;
    mqttAppendString(payload, clientId.toUtf8());
    if (hasUser) mqttAppendString(payload, username.toUtf8());
    if (hasPass) mqttAppendString(payload, password.toUtf8());

    QByteArray pkt;
    pkt.append(char(0x10)); // CONNECT
    mqttAppendVarInt(pkt, std::uint32_t(varHeader.size() + payload.size()));
    pkt.append(varHeader);
    pkt.append(payload);
    return pkt;
}

inline QByteArray buildMqttSubscribe(std::uint16_t packetId, const QString& topicFilter, int qos = 0) {
    QByteArray body;
    body.append(char((packetId >> 8) & 0xFF));
    body.append(char(packetId & 0xFF));
    mqttAppendString(body, topicFilter.toUtf8());
    body.append(char(qos == 1 ? 1 : 0));

    QByteArray pkt;
    pkt.append(char(0x82)); // SUBSCRIBE (flags=0010)
    mqttAppendVarInt(pkt, std::uint32_t(body.size()));
    pkt.append(body);
    return pkt;
}

inline QByteArray buildMqttUnsubscribe(std::uint16_t packetId, const QString& topicFilter) {
    QByteArray body;
    body.append(char((packetId >> 8) & 0xFF));
    body.append(char(packetId & 0xFF));
    mqttAppendString(body, topicFilter.toUtf8());

    QByteArray pkt;
    pkt.append(char(0xA2)); // UNSUBSCRIBE (flags=0010)
    mqttAppendVarInt(pkt, std::uint32_t(body.size()));
    pkt.append(body);
    return pkt;
}

inline QByteArray buildMqttPublish(const QString& topic,
                                   const QByteArray& payload,
                                   int qos = 0,
                                   bool retain = false,
                                   std::uint16_t packetId = 1) {
    const int q = (qos == 1) ? 1 : 0;
    QByteArray body;
    mqttAppendString(body, topic.toUtf8());
    if (q == 1) {
        body.append(char((packetId >> 8) & 0xFF));
        body.append(char(packetId & 0xFF));
    }
    body.append(payload);

    unsigned char header = 0x30;
    if (q == 1) header |= 0x02;
    if (retain) header |= 0x01;
    QByteArray pkt;
    pkt.append(char(header));
    mqttAppendVarInt(pkt, std::uint32_t(body.size()));
    pkt.append(body);
    return pkt;
}

inline QByteArray buildMqttPubAck(std::uint16_t packetId) {
    QByteArray pkt;
    pkt.append(char(0x40));
    pkt.append(char(0x02));
    pkt.append(char((packetId >> 8) & 0xFF));
    pkt.append(char(packetId & 0xFF));
    return pkt;
}

inline QByteArray buildMqttPingReq() {
    return QByteArray("\xC0\x00", 2);
}

inline QByteArray buildMqttDisconnect() {
    return QByteArray("\xE0\x00", 2);
}

// Decodes one MQTT 3.1.1 packet from the front of buf.
// Returns valid=false & consumedBytes=0 when more bytes are needed.
inline MqttDecodedPacket decodeMqttPacket(const QByteArray& buf) {
    MqttDecodedPacket out;
    if (buf.size() < 2) return out;
    const unsigned char b0 = static_cast<unsigned char>(buf[0]);
    out.packetType = (b0 >> 4) & 0x0F;
    out.flags = b0 & 0x0F;

    std::uint32_t remLen = 0;
    std::uint32_t mult = 1;
    int pos = 1;
    for (;;) {
        if (pos >= buf.size()) return {};
        const unsigned char encoded = static_cast<unsigned char>(buf[pos++]);
        remLen += std::uint32_t(encoded & 0x7F) * mult;
        if ((encoded & 0x80) == 0) break;
        mult *= 128;
        if (mult > 128u * 128u * 128u) {
            out.consumedBytes = 1;
            return out;
        }
    }
    const int totalLen = pos + int(remLen);
    if (buf.size() < totalLen) return {};
    out.consumedBytes = totalLen;

    const QByteArray body = buf.mid(pos, int(remLen));
    if (out.packetType == 2 && body.size() >= 2) { // CONNACK
        out.connackCode = static_cast<unsigned char>(body[1]);
        out.valid = true;
    } else if (out.packetType == 3 && body.size() >= 2) { // PUBLISH
        const int topicLen = (int(static_cast<unsigned char>(body[0])) << 8) |
                             int(static_cast<unsigned char>(body[1]));
        int cursor = 2;
        if (cursor + topicLen > body.size()) return out;
        out.publish.topic = QString::fromUtf8(body.constData() + cursor, topicLen);
        cursor += topicLen;
        out.publish.qos = (out.flags >> 1) & 0x03;
        out.publish.retain = (out.flags & 0x01) != 0;
        if (out.publish.qos > 0) {
            if (cursor + 2 > body.size()) return out;
            out.publish.packetId = (std::uint16_t(static_cast<unsigned char>(body[cursor])) << 8) |
                                   std::uint16_t(static_cast<unsigned char>(body[cursor + 1]));
            out.packetId = out.publish.packetId;
            cursor += 2;
        }
        out.publish.payload = body.mid(cursor);
        out.valid = true;
    } else if ((out.packetType == 4 || out.packetType == 9 || out.packetType == 11) && body.size() >= 2) {
        // PUBACK / SUBACK / UNSUBACK
        out.packetId = (std::uint16_t(static_cast<unsigned char>(body[0])) << 8) |
                       std::uint16_t(static_cast<unsigned char>(body[1]));
        out.valid = true;
    } else if (out.packetType == 13) { // PINGRESP
        out.valid = true;
    }
    return out;
}

} // namespace portbridge
