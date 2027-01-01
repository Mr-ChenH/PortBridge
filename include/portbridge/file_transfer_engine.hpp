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
#include <cstring>
#include <functional>
#include <memory>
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
    int timeoutMs = 3000;          // X/YMODEM ACK/start timeout
    int maxRetries = 5;            // X/YMODEM finite retries on peer NAK/timeout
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
    std::uint64_t confirmedBytes = 0;   // Peer ACK-confirmed bytes (X/YMODEM)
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

namespace fileTransferDetail {

enum class StepAction { Continue, Succeeded, Failed };

struct StrategyStepResult {
    StepAction action = StepAction::Continue;
    int nextTickMs = 10;
    QString finalMessage;
};

// Strategy interface encapsulating per-protocol framing & state transitions (OCP + Encapsulate What Varies).
// The FileTransferEngine host owns file I/O, exclusive lease lifecycle, observer overflow fencing, and peer filtering.
class ITransferProtocolStrategy {
public:
    using SendFn = std::function<bool(const QByteArray& frame, QString* errOut)>;
    virtual ~ITransferProtocolStrategy() = default;
    virtual bool requiresPeerObserver() const = 0;
    virtual QString initialStatus(const QString& fileName, qsizetype totalBytes) const = 0;
    virtual int initialDelayMs() const = 0;
    virtual QByteArray cancelFrame() const { return {}; }
    virtual StrategyStepResult step(const QByteArray& peerRxBytes,
                                    FileTransferProgress& progress,
                                    const SendFn& sendFrame,
                                    const std::function<void()>& emitProgress) = 0;
};

class RawChunkedTransferStrategy final : public ITransferProtocolStrategy {
public:
    RawChunkedTransferStrategy(QByteArray data, int chunkBytes, int intervalMs)
        : data_(std::move(data)),
          chunkBytes_(std::clamp(chunkBytes, 16, 65536)),
          intervalMs_(std::max(1, intervalMs)) {}

    bool requiresPeerObserver() const override { return false; }
    int initialDelayMs() const override { return 0; }
    QString initialStatus(const QString& fileName, qsizetype totalBytes) const override {
        return QStringLiteral("准备分包发送：%1（%2 B）").arg(fileName).arg(totalBytes);
    }

    StrategyStepResult step(const QByteArray&,
                            FileTransferProgress& progress,
                            const SendFn& sendFrame,
                            const std::function<void()>& emitProgress) override {
        const std::size_t total = std::size_t(data_.size());
        if (offset_ >= total) {
            return {StepAction::Succeeded, 0,
                    QStringLiteral("✓ 分包发送完成：已交给传输层 %1 / %1 B（注：原始分包不含对端确认）").arg(total)};
        }
        const std::size_t take = std::min<std::size_t>(std::size_t(chunkBytes_), total - offset_);
        QString sendErr;
        if (!sendFrame(data_.mid(int(offset_), int(take)), &sendErr)) {
            return {StepAction::Failed, 0,
                    QStringLiteral("发送失败：%1（已交给传输层 %2 B，尚未提交 %3 B）")
                        .arg(sendErr).arg(progress.queuedBytes).arg(progress.unsubmittedBytes)};
        }
        offset_ += take;
        progress.queuedBytes = offset_;
        progress.unsubmittedBytes = total - offset_;
        progress.statusText = QStringLiteral("分包发送中：已交给传输层 %1 / %2 B · 尚未提交 %3 B")
            .arg(progress.queuedBytes).arg(progress.totalBytes).arg(progress.unsubmittedBytes);
        emitProgress();
        if (offset_ >= total) {
            return {StepAction::Succeeded, 0,
                    QStringLiteral("✓ 分包发送完成：已交给传输层 %1 / %1 B（注：原始分包不含对端确认）").arg(total)};
        }
        return {StepAction::Continue, intervalMs_, {}};
    }

private:
    QByteArray data_;
    int chunkBytes_ = 256;
    int intervalMs_ = 20;
    std::size_t offset_ = 0;
};

class XmodemFamilyTransferStrategy final : public ITransferProtocolStrategy {
public:
    XmodemFamilyTransferStrategy(QByteArray data, QString fileName, FileTransferMode mode, int timeoutMs, int maxRetries)
        : data_(std::move(data)),
          fileName_(std::move(fileName)),
          mode_(mode),
          timeoutMs_(std::max(100, timeoutMs)),
          maxRetries_(std::max(1, maxRetries)) {
        stepClock_.start();
    }

    bool requiresPeerObserver() const override { return true; }
    int initialDelayMs() const override { return 10; }
    QByteArray cancelFrame() const override { return QByteArray("\x18\x18", 2); }

    QString initialStatus(const QString&, qsizetype) const override {
        const bool isYm = (mode_ == FileTransferMode::Ymodem1K);
        return QStringLiteral("%1 等待对端发起握手（'C'%2）…")
            .arg(isYm ? QStringLiteral("YMODEM-1K") : QStringLiteral("XMODEM"),
                 isYm ? QString() : QStringLiteral(" / NAK"));
    }

    StrategyStepResult step(const QByteArray& rxBytes,
                            FileTransferProgress& progress,
                            const SendFn& sendFrame,
                            const std::function<void()>& emitProgress) override {
        const bool isYmodem = (mode_ == FileTransferMode::Ymodem1K);
        const QString protoLabel = isYmodem ? QStringLiteral("YMODEM") : QStringLiteral("XMODEM");

        for (unsigned char b : rxBytes) {
            if (b == kCan) {
                return {StepAction::Failed, 0, QStringLiteral("对端发送 CAN 取消了 %1 传输").arg(protoLabel)};
            }
            if (state_ == State::WaitStart) {
                if (isYmodem) {
                    if (b == kCrcStart) {
                        useCrc_ = true;
                        state_ = State::WaitHeaderAck;
                        blockRetries_ = 0;
                        QString err;
                        if (!sendYmodemHeader(false, progress, sendFrame, emitProgress, &err))
                            return {StepAction::Failed, 0, err};
                        continue;
                    }
                } else if (b == kCrcStart || b == kNak) {
                    useCrc_ = (b == kCrcStart);
                    state_ = State::WaitAck;
                    blockRetries_ = 0;
                    QString err;
                    if (!sendCurrentBlock(progress, sendFrame, emitProgress, &err))
                        return {StepAction::Failed, 0, err};
                    continue;
                }
            } else if (state_ == State::WaitHeaderAck) {
                if (b == kAck) {
                    state_ = State::WaitDataStart;
                    blockRetries_ = 0;
                    stepClock_.restart();
                    continue;
                } else if (b == kNak) {
                    if (++blockRetries_ > maxRetries_) {
                        return {StepAction::Failed, 0,
                                QStringLiteral("YMODEM 文件头 #0 连续 NAK 超过最大重试次数 (%1)").arg(maxRetries_)};
                    }
                    ++progress.retries;
                    QString err;
                    if (!sendYmodemHeader(false, progress, sendFrame, emitProgress, &err))
                        return {StepAction::Failed, 0, err};
                    continue;
                }
            } else if (state_ == State::WaitDataStart) {
                if (b == kCrcStart) {
                    state_ = State::WaitAck;
                    blockRetries_ = 0;
                    QString err;
                    if (!sendCurrentBlock(progress, sendFrame, emitProgress, &err))
                        return {StepAction::Failed, 0, err};
                    continue;
                }
            } else if (state_ == State::WaitAck) {
                if (b == kAck) {
                    offset_ = std::min<std::size_t>(std::size_t(data_.size()), offset_ + currentBlockPayloadBytes_);
                    progress.confirmedBytes = offset_;
                    blockNum_ = std::uint8_t(blockNum_ + 1);
                    blockRetries_ = 0;
                    if (offset_ >= std::size_t(data_.size())) {
                        state_ = State::WaitEotAck;
                        ymodemFirstEotNakSeen_ = false;
                        QString err;
                        if (!sendFrame(QByteArray(1, char(kEot)), &err))
                            return {StepAction::Failed, 0, QStringLiteral("发送 EOT 失败：%1").arg(err)};
                        stepClock_.restart();
                    } else {
                        QString err;
                        if (!sendCurrentBlock(progress, sendFrame, emitProgress, &err))
                            return {StepAction::Failed, 0, err};
                    }
                    continue;
                } else if (b == kNak) {
                    if (++blockRetries_ > maxRetries_) {
                        return {StepAction::Failed, 0,
                                QStringLiteral("%1 块 #%2 连续 NAK 超过最大重试次数 (%3)")
                                    .arg(protoLabel).arg(blockNum_).arg(maxRetries_)};
                    }
                    ++progress.retries;
                    QString err;
                    if (!sendCurrentBlock(progress, sendFrame, emitProgress, &err))
                        return {StepAction::Failed, 0, err};
                    continue;
                }
            } else if (state_ == State::WaitEotAck) {
                if (b == kAck) {
                    if (isYmodem) {
                        state_ = State::WaitFinalStart;
                        blockRetries_ = 0;
                        stepClock_.restart();
                        continue;
                    }
                    return {StepAction::Succeeded, 0,
                            QStringLiteral("✓ XMODEM 传输完成：对端已确认 %1 / %1 B（总重试 %2 次）")
                                .arg(progress.confirmedBytes).arg(progress.retries)};
                } else if (b == kNak) {
                    if (isYmodem && !ymodemFirstEotNakSeen_) {
                        ymodemFirstEotNakSeen_ = true;
                        QString ignore;
                        sendFrame(QByteArray(1, char(kEot)), &ignore);
                        stepClock_.restart();
                        continue;
                    }
                    if (++blockRetries_ > maxRetries_) {
                        return {StepAction::Failed, 0, QStringLiteral("%1 EOT 未获确认，超过最大重试次数").arg(protoLabel)};
                    }
                    ++progress.retries;
                    QString ignore;
                    sendFrame(QByteArray(1, char(kEot)), &ignore);
                    stepClock_.restart();
                    continue;
                }
            } else if (state_ == State::WaitFinalStart) {
                if (b == kCrcStart) {
                    state_ = State::WaitFinalAck;
                    blockRetries_ = 0;
                    QString err;
                    if (!sendYmodemHeader(true, progress, sendFrame, emitProgress, &err))
                        return {StepAction::Failed, 0, err};
                    continue;
                }
            } else if (state_ == State::WaitFinalAck) {
                if (b == kAck) {
                    return {StepAction::Succeeded, 0,
                            QStringLiteral("✓ YMODEM-1K 传输完成：%1 · 对端已确认 %2 / %2 B（总重试 %3 次）")
                                .arg(fileName_).arg(progress.confirmedBytes).arg(progress.retries)};
                } else if (b == kNak) {
                    if (++blockRetries_ > maxRetries_) {
                        return {StepAction::Failed, 0, QStringLiteral("YMODEM 结束帧 #0 未获确认，超过最大重试次数")};
                    }
                    ++progress.retries;
                    QString err;
                    if (!sendYmodemHeader(true, progress, sendFrame, emitProgress, &err))
                        return {StepAction::Failed, 0, err};
                    continue;
                }
            }
        }

        if (stepClock_.elapsed() >= timeoutMs_) {
            if (++blockRetries_ > maxRetries_) {
                return {StepAction::Failed, 0,
                        QStringLiteral("%1 等待对端响应超时（超过最大重试 %2 次）").arg(protoLabel).arg(maxRetries_)};
            }
            ++progress.retries;
            QString err;
            if (state_ == State::WaitHeaderAck) {
                if (!sendYmodemHeader(false, progress, sendFrame, emitProgress, &err)) return {StepAction::Failed, 0, err};
            } else if (state_ == State::WaitAck) {
                if (!sendCurrentBlock(progress, sendFrame, emitProgress, &err)) return {StepAction::Failed, 0, err};
            } else if (state_ == State::WaitEotAck) {
                sendFrame(QByteArray(1, char(kEot)), &err);
                stepClock_.restart();
            } else if (state_ == State::WaitFinalAck) {
                if (!sendYmodemHeader(true, progress, sendFrame, emitProgress, &err)) return {StepAction::Failed, 0, err};
            } else {
                stepClock_.restart();
            }
        }
        return {StepAction::Continue, 10, {}};
    }

private:
    enum class State {
        WaitStart,
        WaitHeaderAck,
        WaitDataStart,
        WaitAck,
        WaitEotAck,
        WaitFinalStart,
        WaitFinalAck
    };
    static constexpr unsigned char kSoh = 0x01;
    static constexpr unsigned char kStx = 0x02;
    static constexpr unsigned char kEot = 0x04;
    static constexpr unsigned char kAck = 0x06;
    static constexpr unsigned char kNak = 0x15;
    static constexpr unsigned char kCan = 0x18;
    static constexpr unsigned char kCrcStart = 0x43; // 'C'

    QByteArray buildDataPacket(std::size_t fileOffset, std::uint8_t seq) const {
        const std::size_t avail = std::size_t(data_.size()) - fileOffset;
        std::size_t blockSize = 128;
        if (mode_ == FileTransferMode::Xmodem1K) blockSize = 1024;
        else if (mode_ == FileTransferMode::Ymodem1K) blockSize = (avail > 128) ? 1024 : 128;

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
            std::memcpy(payload.data(), meta.constData(), std::size_t(std::min<int>(meta.size(), 128)));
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

    bool sendYmodemHeader(bool emptyEndBatch, FileTransferProgress& progress,
                          const SendFn& sendFrame, const std::function<void()>& emitProgress,
                          QString* errOut) {
        QString err;
        if (!sendFrame(buildYmodemBlock0(emptyEndBatch), &err)) {
            if (errOut) *errOut = QStringLiteral("YMODEM 发送帧头块 #0 失败：%1").arg(err);
            return false;
        }
        progress.statusText = emptyEndBatch
            ? QStringLiteral("YMODEM 发送批次结束空帧 #0，等待最终 ACK…")
            : QStringLiteral("YMODEM 发送文件头（%1 · %2 B），等待 ACK…").arg(fileName_).arg(data_.size());
        emitProgress();
        stepClock_.restart();
        return true;
    }

    bool sendCurrentBlock(FileTransferProgress& progress, const SendFn& sendFrame,
                          const std::function<void()>& emitProgress, QString* errOut) {
        QString err;
        if (!sendFrame(buildDataPacket(offset_, blockNum_), &err)) {
            if (errOut) *errOut = QStringLiteral("发送块 #%1 失败：%2").arg(blockNum_).arg(err);
            return false;
        }
        const std::size_t avail = std::size_t(data_.size()) - offset_;
        std::size_t blockSize = 128;
        if (mode_ == FileTransferMode::Xmodem1K) blockSize = 1024;
        else if (mode_ == FileTransferMode::Ymodem1K) blockSize = (avail > 128) ? 1024 : 128;
        currentBlockPayloadBytes_ = std::min<std::size_t>(blockSize, avail);
        const std::size_t endPos = std::min<std::size_t>(std::size_t(data_.size()), offset_ + currentBlockPayloadBytes_);
        progress.queuedBytes = std::max<std::uint64_t>(progress.queuedBytes, endPos);
        progress.unsubmittedBytes = progress.totalBytes - progress.queuedBytes;
        const QString protoLabel = (mode_ == FileTransferMode::Ymodem1K) ? QStringLiteral("YMODEM") : QStringLiteral("XMODEM");
        progress.statusText = QStringLiteral("%1 块 #%2 · 对端已确认 %3 / %4 B（重试 %5）")
            .arg(protoLabel).arg(blockNum_).arg(progress.confirmedBytes).arg(progress.totalBytes).arg(progress.retries);
        emitProgress();
        stepClock_.restart();
        return true;
    }

    QByteArray data_;
    QString fileName_;
    FileTransferMode mode_ = FileTransferMode::Xmodem128;
    int timeoutMs_ = 3000;
    int maxRetries_ = 5;
    std::size_t offset_ = 0;
    std::size_t currentBlockPayloadBytes_ = 128;
    std::uint8_t blockNum_ = 1;
    int blockRetries_ = 0;
    bool ymodemFirstEotNakSeen_ = false;
    bool useCrc_ = true;
    State state_ = State::WaitStart;
    QElapsedTimer stepClock_;
};

inline std::unique_ptr<ITransferProtocolStrategy> makeTransferStrategy(
    const FileTransferOptions& opts, QByteArray data, const QString& fileName) {
    if (opts.mode == FileTransferMode::RawChunked)
        return std::make_unique<RawChunkedTransferStrategy>(std::move(data), opts.chunkBytes, opts.intervalMs);
    return std::make_unique<XmodemFamilyTransferStrategy>(
        std::move(data), fileName, opts.mode, opts.timeoutMs, opts.maxRetries);
}

} // namespace fileTransferDetail

// Invariant file transfer host:
// Coordinates narrow IRawStreamSource + ILeasedSender contracts, immediate lease-revocation
// detection (L-2), local observer overflow abort (P0-1), target peer isolation, and pluggable strategies.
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
        return startWithInterfaces(controller, controller, opts, error);
    }

    bool startWithInterfaces(IRawStreamSource* stream, ILeasedSender* sender,
                             const FileTransferOptions& opts, QString* error = nullptr) {
        if (error) error->clear();
        auto fail = [&](const QString& msg) {
            if (error) *error = msg;
            return false;
        };
        if (active_) return fail(QStringLiteral("已有文件传输任务正在运行"));
        if (!stream || !sender || !stream->connected()) return fail(QStringLiteral("请先建立连接后再发送文件"));

        QFile f(opts.filePath);
        if (!f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("无法打开文件：%1").arg(f.errorString()));
        if (f.size() <= 0) return fail(QStringLiteral("文件内容为空"));
        if (f.size() > 64 * 1024 * 1024) return fail(QStringLiteral("文件大小超过 64 MiB 限制"));

        QByteArray rawData = f.readAll();
        const QString fileName = QFileInfo(opts.filePath).fileName();
        auto strategy = fileTransferDetail::makeTransferStrategy(opts, rawData, fileName);

        if (strategy->requiresPeerObserver()) {
            const auto cfg = stream->config();
            if (!cfg.framingMode.empty() && cfg.framingMode != "none")
                return fail(QStringLiteral("XMODEM / YMODEM 协议需即时读取单字节控制码，请先将接收分帧设为「无分帧」"));
            if (cfg.kind == TransportKind::TcpServer && (opts.broadcast || opts.targetClientId == 0))
                return fail(QStringLiteral("XMODEM / YMODEM 仅支持定向单对端传输，请先选择单个客户端并关闭广播"));
            if (cfg.kind == TransportKind::Udp && (!opts.udpTarget.has_value() || opts.udpTarget->address.empty() || opts.udpTarget->port == 0))
                return fail(QStringLiteral("XMODEM / YMODEM 需指定明确的 UDP 目标地址与端口"));
        }

        QString leaseErr;
        const auto token = sender->acquireExclusiveSendLease(SendOwnerKind::FileTransfer, opts.targetClientId, &leaseErr);
        if (!token.valid()) return fail(leaseErr);

        std::uint64_t obsId = 0;
        if (strategy->requiresPeerObserver()) {
            QString obsErr;
            obsId = stream->observeRaw(std::max<std::size_t>(1024, opts.observerBudgetBytes), &obsErr);
            if (!obsId) {
                sender->releaseExclusiveSendLease(token);
                return fail(QStringLiteral("无法订阅接收控制字节：%1").arg(obsErr));
            }
        }

        stream_ = stream;
        sender_ = sender;
        opts_ = opts;
        lease_ = token;
        observerId_ = obsId;
        strategy_ = std::move(strategy);
        active_ = true;

        progress_ = {};
        progress_.active = true;
        progress_.totalBytes = std::uint64_t(rawData.size());
        progress_.unsubmittedBytes = progress_.totalBytes;
        progress_.statusText = strategy_->initialStatus(fileName, rawData.size());
        emitProgress();
        timer_->start(strategy_->initialDelayMs());
        return true;
    }

    void cancel() {
        if (!active_) return;
        const bool hasConfirm = strategy_ && strategy_->requiresPeerObserver();
        if (strategy_ && sender_ && sender_->isSendLeaseValid(lease_)) {
            const QByteArray can = strategy_->cancelFrame();
            if (!can.isEmpty())
                sender_->sendWithLease(lease_, can, opts_.targetClientId, opts_.broadcast, opts_.udpTarget);
        }
        finish(false, true, QStringLiteral("已取消传输 · 已交给传输层 %1 B · 尚未提交 %2 B%3")
            .arg(progress_.queuedBytes)
            .arg(progress_.unsubmittedBytes)
            .arg(hasConfirm ? QStringLiteral(" · 对端已确认 %1 B").arg(progress_.confirmedBytes) : QString()));
    }

private:
    void emitProgress() {
        if (onProgress_) onProgress_(progress_);
    }

    void finish(bool ok, bool canceled, const QString& msg) {
        timer_->stop();
        if (stream_ && observerId_) stream_->removeRawObserver(observerId_);
        if (sender_ && lease_.valid()) sender_->releaseExclusiveSendLease(lease_);
        observerId_ = 0;
        lease_ = {};
        stream_ = nullptr;
        sender_ = nullptr;
        strategy_.reset();
        active_ = false;
        progress_.active = false;
        progress_.succeeded = ok;
        progress_.canceled = canceled;
        progress_.statusText = msg;
        if (!ok && !canceled) progress_.errorText = msg;
        emitProgress();
    }

    bool recordMatchesTargetPeer(const DataRecord& rec) const {
        if (!stream_) return false;
        const auto kind = stream_->config().kind;
        if (kind == TransportKind::TcpServer)
            return opts_.targetClientId != 0 && rec.connectionId == opts_.targetClientId;
        if (kind == TransportKind::Udp)
            return opts_.udpTarget.has_value() &&
                   rec.peer.address == opts_.udpTarget->address &&
                   rec.peer.port == opts_.udpTarget->port;
        return true;
    }

    void onTick() {
        if (!active_ || !strategy_) return;
        if (!stream_ || !sender_ || !stream_->connected()) {
            finish(false, false, QStringLiteral("连接已断开，传输中止（已交给传输层 %1 B，尚未提交 %2 B）")
                .arg(progress_.queuedBytes).arg(progress_.unsubmittedBytes));
            return;
        }
        // L-2 LSP & lease invariant: on TcpServer, stream_->connected() stays true when a target client
        // disconnects, while SessionController immediately revokes activeLease on ClientRemoved.
        // Detect revoked lease within <= 10 ms instead of waiting for protocol retry timeouts!
        if (!sender_->isSendLeaseValid(lease_)) {
            finish(false, false, QStringLiteral("目标对端已断开或发送租约已失效，传输立即中止（已交给传输层 %1 B，尚未提交 %2 B）")
                .arg(progress_.queuedBytes).arg(progress_.unsubmittedBytes));
            return;
        }

        QByteArray peerRxBytes;
        if (observerId_) {
            const auto obs = stream_->takeRawObservation(observerId_);
            if (!obs.error.isEmpty()) {
                finish(false, false, QStringLiteral("本地接收观察队列溢出，文件传输事务强制中止：%1").arg(obs.error));
                return;
            }
            for (const auto& rec : obs.records) {
                if (rec.direction == Direction::Receive && rec.payload && recordMatchesTargetPeer(rec)) {
                    peerRxBytes.append(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()));
                }
            }
        }

        const auto res = strategy_->step(
            peerRxBytes,
            progress_,
            [this](const QByteArray& frame, QString* errOut) {
                const bool ok = sender_->sendWithLease(lease_, frame, opts_.targetClientId, opts_.broadcast, opts_.udpTarget);
                if (!ok && errOut) *errOut = sender_->lastError();
                return ok;
            },
            [this] { emitProgress(); });

        if (res.action == fileTransferDetail::StepAction::Succeeded) {
            finish(true, false, res.finalMessage);
        } else if (res.action == fileTransferDetail::StepAction::Failed) {
            finish(false, false, res.finalMessage);
        } else {
            timer_->start(std::max(1, res.nextTickMs));
        }
    }

    QTimer* timer_ = nullptr;
    IRawStreamSource* stream_ = nullptr;
    ILeasedSender* sender_ = nullptr;
    FileTransferOptions opts_;
    SendLeaseToken lease_;
    std::uint64_t observerId_ = 0;
    std::unique_ptr<fileTransferDetail::ITransferProtocolStrategy> strategy_;
    bool active_ = false;
    FileTransferProgress progress_;
    std::function<void(const FileTransferProgress&)> onProgress_;
};

} // namespace portbridge
