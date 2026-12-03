#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>
#include <cstring>

namespace portbridge {

enum class ModbusTransportMode {
    Tcp = 0,
    Rtu = 1
};

inline std::uint16_t crc16Modbus(const QByteArray& data) {
    std::uint16_t crc = 0xFFFF;
    for (unsigned char b : data) {
        crc ^= b;
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x0001) ? std::uint16_t((crc >> 1) ^ 0xA001) : std::uint16_t(crc >> 1);
    }
    return crc;
}

inline QByteArray wrapModbusFrame(ModbusTransportMode mode, std::uint16_t txId, std::uint8_t slaveId, const QByteArray& pdu) {
    QByteArray out;
    if (mode == ModbusTransportMode::Tcp) {
        const std::uint16_t len = std::uint16_t(1 + pdu.size());
        out.append(char((txId >> 8) & 0xFF));
        out.append(char(txId & 0xFF));
        out.append(char(0x00));
        out.append(char(0x00));
        out.append(char((len >> 8) & 0xFF));
        out.append(char(len & 0xFF));
        out.append(char(slaveId));
        out.append(pdu);
    } else {
        out.append(char(slaveId));
        out.append(pdu);
        const std::uint16_t crc = crc16Modbus(out);
        out.append(char(crc & 0xFF));
        out.append(char((crc >> 8) & 0xFF));
    }
    return out;
}

inline QByteArray buildModbusReadRequest(ModbusTransportMode mode, std::uint16_t txId,
                                         std::uint8_t slaveId, std::uint8_t funcCode,
                                         std::uint16_t startAddr, std::uint16_t quantity) {
    QByteArray pdu;
    pdu.append(char(funcCode));
    pdu.append(char((startAddr >> 8) & 0xFF));
    pdu.append(char(startAddr & 0xFF));
    pdu.append(char((quantity >> 8) & 0xFF));
    pdu.append(char(quantity & 0xFF));
    return wrapModbusFrame(mode, txId, slaveId, pdu);
}

inline QByteArray buildModbusWriteSingleRegister(ModbusTransportMode mode, std::uint16_t txId,
                                                 std::uint8_t slaveId, std::uint16_t regAddr,
                                                 std::uint16_t value) {
    QByteArray pdu;
    pdu.append(char(0x06));
    pdu.append(char((regAddr >> 8) & 0xFF));
    pdu.append(char(regAddr & 0xFF));
    pdu.append(char((value >> 8) & 0xFF));
    pdu.append(char(value & 0xFF));
    return wrapModbusFrame(mode, txId, slaveId, pdu);
}

inline QByteArray buildModbusWriteSingleCoil(ModbusTransportMode mode, std::uint16_t txId,
                                             std::uint8_t slaveId, std::uint16_t coilAddr,
                                             bool on) {
    QByteArray pdu;
    pdu.append(char(0x05));
    pdu.append(char((coilAddr >> 8) & 0xFF));
    pdu.append(char(coilAddr & 0xFF));
    pdu.append(char(on ? 0xFF : 0x00));
    pdu.append(char(0x00));
    return wrapModbusFrame(mode, txId, slaveId, pdu);
}

inline float decodeModbusFloat32Abcd(std::uint16_t hi, std::uint16_t lo) {
    const std::uint32_t bits = (std::uint32_t(hi) << 16) | std::uint32_t(lo);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
}

inline float decodeModbusFloat32Cdab(std::uint16_t first, std::uint16_t second) {
    const std::uint32_t bits = (std::uint32_t(second) << 16) | std::uint32_t(first);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
}

struct ModbusParsedResponse {
    bool ok = false;
    bool isException = false;
    std::uint8_t slaveId = 0;
    std::uint8_t funcCode = 0;
    std::uint8_t exceptionCode = 0;
    std::uint16_t writeEchoAddr = 0;
    std::uint16_t writeEchoValue = 0;
    QVector<std::uint16_t> registers;
    QVector<bool> coils;
    QString errorText;
};

inline QString modbusExceptionName(std::uint8_t code) {
    switch (code) {
    case 0x01: return QStringLiteral("0x01 非法功能码");
    case 0x02: return QStringLiteral("0x02 非法数据地址");
    case 0x03: return QStringLiteral("0x03 非法数据值");
    case 0x04: return QStringLiteral("0x04 从站设备故障");
    case 0x05: return QStringLiteral("0x05 确认等待");
    case 0x06: return QStringLiteral("0x06 从站忙");
    default: return QStringLiteral("0x%1 异常").arg(code, 2, 16, QChar('0')).toUpper();
    }
}

inline bool parseModbusResponse(ModbusTransportMode mode, const QByteArray& raw,
                                std::uint16_t expectedTxId, std::uint8_t expectedSlaveId,
                                std::uint8_t expectedFuncCode, std::uint16_t expectedQuantity,
                                ModbusParsedResponse* out) {
    if (!out) return false;
    *out = {};
    auto fail = [&](const QString& msg) { out->errorText = msg; return false; };

    QByteArray pdu;
    std::uint8_t slaveId = 0;
    if (mode == ModbusTransportMode::Tcp) {
        if (raw.size() < 9) return fail(QStringLiteral("Modbus TCP 响应长度不足"));
        const std::uint16_t txId = std::uint16_t((static_cast<unsigned char>(raw[0]) << 8) | static_cast<unsigned char>(raw[1]));
        const std::uint16_t protoId = std::uint16_t((static_cast<unsigned char>(raw[2]) << 8) | static_cast<unsigned char>(raw[3]));
        const std::uint16_t len = std::uint16_t((static_cast<unsigned char>(raw[4]) << 8) | static_cast<unsigned char>(raw[5]));
        if (protoId != 0) return fail(QStringLiteral("Modbus TCP 协议标识非 0"));
        if (txId != expectedTxId) return fail(QStringLiteral("Modbus TCP 事务 ID 不匹配（期望 %1，收到 %2）").arg(expectedTxId).arg(txId));
        if (len < 2 || raw.size() < 6 + int(len)) return fail(QStringLiteral("Modbus TCP MBAP 长度截断"));
        slaveId = static_cast<unsigned char>(raw[6]);
        pdu = raw.mid(7, int(len) - 1);
    } else {
        if (raw.size() < 5) return fail(QStringLiteral("Modbus RTU 响应长度不足"));
        const QByteArray body = raw.left(raw.size() - 2);
        const std::uint16_t expectedCrc = crc16Modbus(body);
        const std::uint16_t actualCrc = std::uint16_t(static_cast<unsigned char>(raw[raw.size() - 2]) |
                                                      (static_cast<unsigned char>(raw[raw.size() - 1]) << 8));
        if (expectedCrc != actualCrc) return fail(QStringLiteral("Modbus RTU CRC16 校验失败"));
        slaveId = static_cast<unsigned char>(body[0]);
        pdu = body.mid(1);
    }

    if (slaveId != expectedSlaveId)
        return fail(QStringLiteral("从机地址不匹配（期望 %1，收到 %2）").arg(expectedSlaveId).arg(slaveId));
    if (pdu.isEmpty()) return fail(QStringLiteral("Modbus PDU 为空"));

    const std::uint8_t fc = static_cast<unsigned char>(pdu[0]);
    out->slaveId = slaveId;
    out->funcCode = fc;
    if (fc == (expectedFuncCode | 0x80)) {
        out->isException = true;
        out->exceptionCode = pdu.size() >= 2 ? static_cast<unsigned char>(pdu[1]) : 0;
        out->errorText = QStringLiteral("从站返回异常：%1").arg(modbusExceptionName(out->exceptionCode));
        return false;
    }
    if (fc != expectedFuncCode)
        return fail(QStringLiteral("功能码不匹配（期望 0x%1，收到 0x%2）").arg(expectedFuncCode, 2, 16, QChar('0')).arg(fc, 2, 16, QChar('0')));

    if (fc == 0x03 || fc == 0x04) {
        if (pdu.size() < 2) return fail(QStringLiteral("缺少字节计数字段"));
        const int byteCount = static_cast<unsigned char>(pdu[1]);
        if (byteCount != expectedQuantity * 2 || pdu.size() < 2 + byteCount)
            return fail(QStringLiteral("寄存器字节数不匹配（期望 %1 B，收到 %2 B）").arg(expectedQuantity * 2).arg(byteCount));
        out->registers.reserve(expectedQuantity);
        for (int i = 0; i < expectedQuantity; ++i) {
            const int off = 2 + i * 2;
            const std::uint16_t val = std::uint16_t((static_cast<unsigned char>(pdu[off]) << 8) | static_cast<unsigned char>(pdu[off + 1]));
            out->registers.push_back(val);
        }
        out->ok = true;
        return true;
    }
    if (fc == 0x01 || fc == 0x02) {
        if (pdu.size() < 2) return fail(QStringLiteral("缺少线圈字节计数"));
        const int byteCount = static_cast<unsigned char>(pdu[1]);
        const int minBytes = (expectedQuantity + 7) / 8;
        if (byteCount < minBytes || pdu.size() < 2 + byteCount)
            return fail(QStringLiteral("线圈字节数不足"));
        out->coils.reserve(expectedQuantity);
        for (int i = 0; i < expectedQuantity; ++i) {
            const unsigned char byteVal = static_cast<unsigned char>(pdu[2 + i / 8]);
            out->coils.push_back(((byteVal >> (i % 8)) & 1) != 0);
        }
        out->ok = true;
        return true;
    }
    if (fc == 0x05 || fc == 0x06) {
        if (pdu.size() < 5) return fail(QStringLiteral("写入回显长度不足"));
        out->writeEchoAddr = std::uint16_t((static_cast<unsigned char>(pdu[1]) << 8) | static_cast<unsigned char>(pdu[2]));
        out->writeEchoValue = std::uint16_t((static_cast<unsigned char>(pdu[3]) << 8) | static_cast<unsigned char>(pdu[4]));
        out->ok = true;
        return true;
    }
    out->ok = true;
    return true;
}

} // namespace portbridge
