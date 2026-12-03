#pragma once

#include "portbridge/session_controller.hpp"
#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QString>
#include <QTimer>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>

namespace portbridge {

enum class FileTransferMode {
    RawChunked = 0,
    Xmodem128 = 1,
    Xmodem1K = 2,
    Ymodem1K = 3
};

struct FileTransferOptions {
    QString filePath;
    FileTransferMode mode = FileTransferMode::RawChunked;
    int chunkBytes = 256;          // RawChunked only: 16..65536
    int intervalMs = 20;           // RawChunked inter-chunk delay
    int timeoutMs = 3000;          // XMODEM ACK/start timeout
    int maxRetries = 5;            // XMODEM finite retries on peer NAK/timeout
    std::size_t observerBudgetBytes = 64 * 1024;
    std::uint64_t targetClientId = 0;
    bool broadcast = false;
    std::optional<Endpoint> udpTarget;
};

struct FileTransferProgress {
    bool active = false;
    bool succeeded = false;
    bool canceled = false;
    std::uint64_t totalBytes = 0;
    std::uint64_t queuedBytes = 0;      // Submitted to transport send queue
    std::uint64_t confirmedBytes = 0;   // Peer ACK-confirmed bytes (XMODEM only)
    std::uint64_t unsubmittedBytes = 0; // Remaining bytes not yet submitted
    int retries = 0;
    QString statusText;
    QString errorText;
};

inline std::uint16_t crc16Xmodem(const QByteArray& data) {
    std::uint16_t crc = 0x0000;
    for (unsigned char b : data) {
        crc ^= std::uint16_t(b) << 8;
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x8000) ? std::uint16_t((crc << 1) ^ 0x1021) : std::uint16_t(crc << 1);
    }
    return crc;
}

class FileTransferEngine : public QObject {
public:
    explicit FileTransferEngine(QObject* parent = nullptr) : QObject(parent), timer_(new QTimer(this)) {
        timer_->setSingleShot(true);
        QObject::connect(timer_, &QTimer::timeout, this, [this] { onTick(); });
    }

    ~FileTransferEngine() override { cancel(); }

    void setOnProgress(std::function<void(const FileTransferProgress&)> cb) { onProgress_ = std::move(cb); }
    bool active() const { return active_; }
    FileTransferProgress progress() const { return progress_; }

    bool start(SessionController* controller, const FileTransferOptions& opts, QString* error = nullptr) {
        if (error) error->clear();
        auto fail = [&](const QString& msg) {
            if (error) *error = msg;
            return false;
        };
        if (active_) return fail(QStringLiteral("已有文件传输任务正在运行"));
        if (!controller || !controller->connected()) return fail(QStringLiteral("请先建立连接后再发送文件"));

        QFile f(opts.filePath);
        if (!f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("无法打开文件：%1").arg(f.errorString()));
        if (f.size() <= 0) return fail(QStringLiteral("文件内容为空"));
        if (f.size() > 64 * 1024 * 1024) return fail(QStringLiteral("文件大小超过 64 MiB 限制"));

        const bool isProtocol = (opts.mode == FileTransferMode::Xmodem128 ||
                                 opts.mode == FileTransferMode::Xmodem1K ||
                                 opts.mode == FileTransferMode::Ymodem1K);
        if (isProtocol) {
            const auto cfg = controller->config();
            if (!cfg.framingMode.empty() && cfg.framingMode != "none")
                return fail(QStringLiteral("XMODEM / YMODEM 协议需即时读取单字节控制码，请先将接收分帧设为「无分帧」"));
            if (cfg.kind == TransportKind::TcpServer && (opts.broadcast || opts.targetClientId == 0))
                return fail(QStringLiteral("XMODEM / YMODEM 仅支持定向单对端传输，请先选择单个客户端并关闭广播"));
            if (cfg.kind == TransportKind::Udp && (!opts.udpTarget.has_value() || opts.udpTarget->address.empty() || opts.udpTarget->port == 0))
                return fail(QStringLiteral("XMODEM / YMODEM 需指定明确的 UDP 目标地址与端口"));
        }

        QString leaseErr;
        const auto token = controller->acquireExclusiveSendLease(SendOwnerKind::FileTransfer, opts.targetClientId, &leaseErr);
        if (!token.valid()) return fail(leaseErr);

        std::uint64_t obsId = 0;
        if (isProtocol) {
            QString obsErr;
            obsId = controller->observeRaw(std::max<std::size_t>(1024, opts.observerBudgetBytes), &obsErr);
            if (!obsId) {
                controller->releaseExclusiveSendLease(token);
                return fail(QStringLiteral("无法订阅接收控制字节：%1").arg(obsErr));
            }
        }

        data_ = f.readAll();
        fileName_ = QFileInfo(opts.filePath).fileName();
        controller_ = controller;
        opts_ = opts;
        lease_ = token;
        observerId_ = obsId;
        active_ = true;
        offset_ = 0;
        blockNum_ = 1;
        blockRetries_ = 0;
        ymodemFirstEotNakSeen_ = false;
        useCrc_ = true;
        xState_ = isProtocol ? XState::WaitStart : XState::None;
        stepClock_.restart();

        progress_ = {};
        progress_.active = true;
        progress_.totalBytes = std::uint64_t(data_.size());
        progress_.unsubmittedBytes = progress_.totalBytes;
        const QString protoLabel = (opts.mode == FileTransferMode::Ymodem1K) ? QStringLiteral("YMODEM-1K") : QStringLiteral("XMODEM");
        progress_.statusText = isProtocol
            ? QStringLiteral("%1 等待对端发起握手（'C'%2）…").arg(protoLabel, opts.mode == FileTransferMode::Ymodem1K ? QString() : QStringLiteral(" / NAK"))
            : QStringLiteral("准备分包发送：%1（%2 B）").arg(fileName_).arg(data_.size());
        emitProgress();
        timer_->start(isProtocol ? 10 : 0);
        return true;
    }

    void cancel() {
        if (!active_) return;
        const bool isXmodem = (opts_.mode != FileTransferMode::RawChunked);
        if (isXmodem && controller_ && lease_.valid()) {
            const QByteArray canBytes("\x18\x18", 2);
            controller_->sendWithLease(lease_, canBytes, opts_.targetClientId, opts_.broadcast, opts_.udpTarget);
        }
        finish(false, true, QStringLiteral("已取消传输 · 已交给传输层 %1 B · 尚未提交 %2 B%3")
            .arg(progress_.queuedBytes)
            .arg(progress_.unsubmittedBytes)
            .arg(isXmodem ? QStringLiteral(" · 对端已确认 %1 B").arg(progress_.confirmedBytes) : QString()));
    }

private:
    enum class XState {
        None,
        WaitStart,
        WaitHeaderAck,   // YMODEM block 0 header ACK
        WaitDataStart,   // YMODEM wait 'C' after header ACK
        WaitAck,
        WaitEotAck,
        WaitFinalStart,  // YMODEM wait 'C' after EOT ACK
        WaitFinalAck     // YMODEM empty batch terminator block 0 ACK
    };

    static constexpr unsigned char kSoh = 0x01;
    static constexpr unsigned char kStx = 0x02;
    static constexpr unsigned char kEot = 0x04;
    static constexpr unsigned char kAck = 0x06;
    static constexpr unsigned char kNak = 0x15;
    static constexpr unsigned char kCan = 0x18;
    static constexpr unsigned char kCrcStart = 0x43; // 'C'

    void emitProgress() {
        if (onProgress_) onProgress_(progress_);
    }

    void finish(bool ok, bool canceled, const QString& msg) {
        timer_->stop();
        if (controller_) {
            if (observerId_) controller_->removeRawObserver(observerId_);
            if (lease_.valid()) controller_->releaseExclusiveSendLease(lease_);
        }
        observerId_ = 0;
        lease_ = {};
        controller_ = nullptr;
        active_ = false;
        progress_.active = false;
        progress_.succeeded = ok;
        progress_.canceled = canceled;
        progress_.statusText = msg;
        if (!ok && !canceled) progress_.errorText = msg;
        emitProgress();
    }

    QByteArray buildXmodemPacket(std::size_t fileOffset, std::uint8_t seq) const {
        const std::size_t avail = std::size_t(data_.size()) - fileOffset;
        std::size_t blockSize = 128;
        if (opts_.mode == FileTransferMode::Xmodem1K) blockSize = 1024;
        else if (opts_.mode == FileTransferMode::Ymodem1K) blockSize = (avail > 128) ? 1024 : 128;

        QByteArray payload(int(blockSize), char(0x1A));
        const std::size_t copyLen = std::min<std::size_t>(blockSize, avail);
        if (copyLen > 0) std::memcpy(payload.data(), data_.constData() + fileOffset, copyLen);

        QByteArray pkt;
        pkt.reserve(int(3 + blockSize + (useCrc_ ? 2 : 1)));
        pkt.append(char(blockSize == 1024 ? kStx : kSoh));
        pkt.append(char(seq));
        pkt.append(char(0xFF - seq));
        pkt.append(payload);
        if (useCrc_) {
            const std::uint16_t crc = crc16Xmodem(payload);
            pkt.append(char((crc >> 8) & 0xFF));
            pkt.append(char(crc & 0xFF));
        } else {
            std::uint8_t sum = 0;
            for (unsigned char b : payload) sum = std::uint8_t(sum + b);
            pkt.append(char(sum));
        }
        return pkt;
    }

    QByteArray buildYmodemBlock0(bool emptyEndBatch) const {
        QByteArray payload(128, '\0');
        if (!emptyEndBatch) {
            const QByteArray nameBytes = fileName_.toUtf8();
            const QByteArray sizeBytes = QByteArray::number(data_.size());
            QByteArray meta;
            meta.append(nameBytes.left(100));
            meta.append('\0');
            meta.append(sizeBytes);
            meta.append('\0');
            const int copyLen = std::min<int>(meta.size(), 128);
            std::memcpy(payload.data(), meta.constData(), std::size_t(copyLen));
        }
        QByteArray pkt;
        pkt.reserve(133);
        pkt.append(char(kSoh));
        pkt.append(char(0x00));
        pkt.append(char(0xFF));
        pkt.append(payload);
        const std::uint16_t crc = crc16Xmodem(payload);
        pkt.append(char((crc >> 8) & 0xFF));
        pkt.append(char(crc & 0xFF));
        return pkt;
    }

    bool sendYmodemHeader(bool emptyEndBatch) {
        const QByteArray pkt = buildYmodemBlock0(emptyEndBatch);
        if (!controller_->sendWithLease(lease_, pkt, opts_.targetClientId, opts_.broadcast, opts_.udpTarget)) {
            finish(false, false, QStringLiteral("YMODEM 发送帧头块 #0 失败：%1").arg(controller_->lastError()));
            return false;
        }
        progress_.statusText = emptyEndBatch
            ? QStringLiteral("YMODEM 发送批次结束空帧 #0，等待最终 ACK…")
            : QStringLiteral("YMODEM 发送文件头（%1 · %2 B），等待 ACK…").arg(fileName_).arg(data_.size());
        emitProgress();
        stepClock_.restart();
        return true;
    }

    bool sendCurrentXmodemBlock() {
        const QByteArray pkt = buildXmodemPacket(offset_, blockNum_);
        if (!controller_->sendWithLease(lease_, pkt, opts_.targetClientId, opts_.broadcast, opts_.udpTarget)) {
            finish(false, false, QStringLiteral("发送块 #%1 失败：%2").arg(blockNum_).arg(controller_->lastError()));
            return false;
        }
        const std::size_t avail = std::size_t(data_.size()) - offset_;
        std::size_t blockSize = 128;
        if (opts_.mode == FileTransferMode::Xmodem1K) blockSize = 1024;
        else if (opts_.mode == FileTransferMode::Ymodem1K) blockSize = (avail > 128) ? 1024 : 128;
        currentBlockPayloadBytes_ = std::min<std::size_t>(blockSize, avail);
        const std::size_t endPos = std::min<std::size_t>(std::size_t(data_.size()), offset_ + currentBlockPayloadBytes_);
        progress_.queuedBytes = std::max<std::uint64_t>(progress_.queuedBytes, endPos);
        progress_.unsubmittedBytes = progress_.totalBytes - progress_.queuedBytes;
        const QString protoLabel = (opts_.mode == FileTransferMode::Ymodem1K) ? QStringLiteral("YMODEM") : QStringLiteral("XMODEM");
        progress_.statusText = QStringLiteral("%1 块 #%2 · 对端已确认 %3 / %4 B（重试 %5）")
            .arg(protoLabel).arg(blockNum_).arg(progress_.confirmedBytes).arg(progress_.totalBytes).arg(progress_.retries);
        emitProgress();
        stepClock_.restart();
        return true;
    }

    bool recordMatchesTargetPeer(const DataRecord& rec) const {
        if (!controller_) return false;
        const auto kind = controller_->config().kind;
        if (kind == TransportKind::TcpServer) {
            return opts_.targetClientId != 0 && rec.connectionId == opts_.targetClientId;
        }
        if (kind == TransportKind::Udp) {
            return opts_.udpTarget.has_value() &&
                   rec.peer.address == opts_.udpTarget->address &&
                   rec.peer.port == opts_.udpTarget->port;
        }
        return true; // Serial / TcpClient have a single point-to-point peer
    }

    void onTick() {
        if (!active_) return;
        if (!controller_ || !controller_->connected()) {
            finish(false, false, QStringLiteral("连接已断开，传输中止（已交给传输层 %1 B，尚未提交 %2 B）")
                .arg(progress_.queuedBytes).arg(progress_.unsubmittedBytes));
            return;
        }
        if (opts_.mode == FileTransferMode::RawChunked) {
            stepRawChunked();
        } else {
            stepXmodem();
        }
    }

    void stepRawChunked() {
        const std::size_t total = std::size_t(data_.size());
        if (offset_ >= total) {
            finish(true, false, QStringLiteral("✓ 分包发送完成：已交给传输层 %1 / %1 B（注：原始分包不含对端确认）").arg(total));
            return;
        }
        const std::size_t take = std::min<std::size_t>(std::size_t(std::clamp(opts_.chunkBytes, 16, 65536)), total - offset_);
        const QByteArray chunk = data_.mid(int(offset_), int(take));
        if (!controller_->sendWithLease(lease_, chunk, opts_.targetClientId, opts_.broadcast, opts_.udpTarget)) {
            finish(false, false, QStringLiteral("发送失败：%1（已交给传输层 %2 B，尚未提交 %3 B）")
                .arg(controller_->lastError()).arg(progress_.queuedBytes).arg(progress_.unsubmittedBytes));
            return;
        }
        offset_ += take;
        progress_.queuedBytes = offset_;
        progress_.unsubmittedBytes = total - offset_;
        progress_.statusText = QStringLiteral("分包发送中：已交给传输层 %1 / %2 B · 尚未提交 %3 B")
            .arg(progress_.queuedBytes).arg(progress_.totalBytes).arg(progress_.unsubmittedBytes);
        emitProgress();
        if (offset_ >= total) {
            finish(true, false, QStringLiteral("✓ 分包发送完成：已交给传输层 %1 / %1 B（注：原始分包不含对端确认）").arg(total));
        } else {
            timer_->start(std::max(1, opts_.intervalMs));
        }
    }

    void stepXmodem() {
        const bool isYmodem = (opts_.mode == FileTransferMode::Ymodem1K);
        const QString protoLabel = isYmodem ? QStringLiteral("YMODEM") : QStringLiteral("XMODEM");
        const auto obs = controller_->takeRawObservation(observerId_);
        // P0-1 contract: local observer overflow MUST abort protocol transaction immediately!
        if (!obs.error.isEmpty()) {
            finish(false, false, QStringLiteral("本地接收观察队列溢出，%1 事务强制中止：%2").arg(protoLabel, obs.error));
            return;
        }
        QByteArray rxBytes;
        for (const auto& rec : obs.records) {
            if (rec.direction == Direction::Receive && rec.payload && recordMatchesTargetPeer(rec)) {
                rxBytes.append(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()));
            }
        }
        for (unsigned char b : rxBytes) {
            if (b == kCan) {
                finish(false, false, QStringLiteral("对端发送 CAN 取消了 %1 传输").arg(protoLabel));
                return;
            }
            if (xState_ == XState::WaitStart) {
                if (isYmodem) {
                    if (b == kCrcStart) {
                        useCrc_ = true;
                        xState_ = XState::WaitHeaderAck;
                        blockRetries_ = 0;
                        if (!sendYmodemHeader(false)) return;
                        continue;
                    }
                } else if (b == kCrcStart || b == kNak) {
                    useCrc_ = (b == kCrcStart);
                    xState_ = XState::WaitAck;
                    blockRetries_ = 0;
                    if (!sendCurrentXmodemBlock()) return;
                    continue;
                }
            } else if (xState_ == XState::WaitHeaderAck) {
                if (b == kAck) {
                    xState_ = XState::WaitDataStart;
                    blockRetries_ = 0;
                    stepClock_.restart();
                    continue;
                } else if (b == kNak) {
                    if (++blockRetries_ > opts_.maxRetries) {
                        finish(false, false, QStringLiteral("YMODEM 文件头 #0 连续 NAK 超过最大重试次数 (%1)").arg(opts_.maxRetries));
                        return;
                    }
                    ++progress_.retries;
                    if (!sendYmodemHeader(false)) return;
                    continue;
                }
            } else if (xState_ == XState::WaitDataStart) {
                if (b == kCrcStart) {
                    xState_ = XState::WaitAck;
                    blockRetries_ = 0;
                    if (!sendCurrentXmodemBlock()) return;
                    continue;
                }
            } else if (xState_ == XState::WaitAck) {
                if (b == kAck) {
                    offset_ = std::min<std::size_t>(std::size_t(data_.size()), offset_ + currentBlockPayloadBytes_);
                    progress_.confirmedBytes = offset_;
                    blockNum_ = std::uint8_t(blockNum_ + 1);
                    blockRetries_ = 0;
                    if (offset_ >= std::size_t(data_.size())) {
                        xState_ = XState::WaitEotAck;
                        ymodemFirstEotNakSeen_ = false;
                        const QByteArray eot(1, char(kEot));
                        if (!controller_->sendWithLease(lease_, eot, opts_.targetClientId, opts_.broadcast, opts_.udpTarget)) {
                            finish(false, false, QStringLiteral("发送 EOT 失败：%1").arg(controller_->lastError()));
                            return;
                        }
                        stepClock_.restart();
                    } else {
                        if (!sendCurrentXmodemBlock()) return;
                    }
                    continue;
                } else if (b == kNak) {
                    if (++blockRetries_ > opts_.maxRetries) {
                        finish(false, false, QStringLiteral("%1 块 #%2 连续 NAK 超过最大重试次数 (%3)").arg(protoLabel).arg(blockNum_).arg(opts_.maxRetries));
                        return;
                    }
                    ++progress_.retries;
                    if (!sendCurrentXmodemBlock()) return;
                    continue;
                }
            } else if (xState_ == XState::WaitEotAck) {
                if (b == kAck) {
                    if (isYmodem) {
                        xState_ = XState::WaitFinalStart;
                        blockRetries_ = 0;
                        stepClock_.restart();
                        continue;
                    }
                    finish(true, false, QStringLiteral("✓ XMODEM 传输完成：对端已确认 %1 / %1 B（总重试 %2 次）")
                        .arg(progress_.confirmedBytes).arg(progress_.retries));
                    return;
                } else if (b == kNak) {
                    // Standard YMODEM receivers respond NAK to first EOT and ACK to second EOT
                    if (isYmodem && !ymodemFirstEotNakSeen_) {
                        ymodemFirstEotNakSeen_ = true;
                        const QByteArray eot(1, char(kEot));
                        controller_->sendWithLease(lease_, eot, opts_.targetClientId, opts_.broadcast, opts_.udpTarget);
                        stepClock_.restart();
                        continue;
                    }
                    if (++blockRetries_ > opts_.maxRetries) {
                        finish(false, false, QStringLiteral("%1 EOT 未获确认，超过最大重试次数").arg(protoLabel));
                        return;
                    }
                    ++progress_.retries;
                    const QByteArray eot(1, char(kEot));
                    controller_->sendWithLease(lease_, eot, opts_.targetClientId, opts_.broadcast, opts_.udpTarget);
                    stepClock_.restart();
                    continue;
                }
            } else if (xState_ == XState::WaitFinalStart) {
                if (b == kCrcStart) {
                    xState_ = XState::WaitFinalAck;
                    blockRetries_ = 0;
                    if (!sendYmodemHeader(true)) return;
                    continue;
                }
            } else if (xState_ == XState::WaitFinalAck) {
                if (b == kAck) {
                    finish(true, false, QStringLiteral("✓ YMODEM-1K 传输完成：%1 · 对端已确认 %2 / %2 B（总重试 %3 次）")
                        .arg(fileName_).arg(progress_.confirmedBytes).arg(progress_.retries));
                    return;
                } else if (b == kNak) {
                    if (++blockRetries_ > opts_.maxRetries) {
                        finish(false, false, QStringLiteral("YMODEM 结束帧 #0 未获确认，超过最大重试次数"));
                        return;
                    }
                    ++progress_.retries;
                    if (!sendYmodemHeader(true)) return;
                    continue;
                }
            }
        }

        // Handle peer timeout with finite protocol retries (distinct from local observer overflow!)
        if (stepClock_.elapsed() >= std::max(100, opts_.timeoutMs)) {
            if (++blockRetries_ > opts_.maxRetries) {
                finish(false, false, QStringLiteral("%1 等待对端响应超时（超过最大重试 %2 次）").arg(protoLabel).arg(opts_.maxRetries));
                return;
            }
            ++progress_.retries;
            if (xState_ == XState::WaitHeaderAck) {
                if (!sendYmodemHeader(false)) return;
            } else if (xState_ == XState::WaitAck) {
                if (!sendCurrentXmodemBlock()) return;
            } else if (xState_ == XState::WaitEotAck) {
                const QByteArray eot(1, char(kEot));
                controller_->sendWithLease(lease_, eot, opts_.targetClientId, opts_.broadcast, opts_.udpTarget);
                stepClock_.restart();
            } else if (xState_ == XState::WaitFinalAck) {
                if (!sendYmodemHeader(true)) return;
            } else {
                stepClock_.restart();
            }
        }
        timer_->start(10);
    }

    QTimer* timer_ = nullptr;
    SessionController* controller_ = nullptr;
    FileTransferOptions opts_;
    SendLeaseToken lease_;
    std::uint64_t observerId_ = 0;
    QByteArray data_;
    QString fileName_;
    bool active_ = false;
    std::size_t offset_ = 0;
    std::size_t currentBlockPayloadBytes_ = 128;
    std::uint8_t blockNum_ = 1;
    int blockRetries_ = 0;
    bool ymodemFirstEotNakSeen_ = false;
    bool useCrc_ = true;
    XState xState_ = XState::None;
    QElapsedTimer stepClock_;
    FileTransferProgress progress_;
    std::function<void(const FileTransferProgress&)> onProgress_;
};

} // namespace portbridge
