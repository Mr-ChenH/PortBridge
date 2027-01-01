#pragma once

#include "portbridge/protocol_parser.hpp"
#include "portbridge/session_controller.hpp"
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>

namespace portbridge {

struct BatchQueueItem {
    bool isDelay = false;
    int delayMs = 0;
    Command cmd;
};

struct BatchTargetEndpoint {
    std::uint64_t clientId = 0;
    bool broadcast = false;
    std::optional<Endpoint> udpTarget;
};

// UI-free multi-command & batch-script sequential transmitter (SRP + SendLease integration).
// Acquires an exclusive SendLeaseToken (SendOwnerKind::Batch) when possible or validates
// session state cleanly, preventing auto-reply or manual sends from interleaving mid-sequence.
class BatchCommandRunner : public QObject {
public:
    struct Callbacks {
        std::function<QMap<QString, QString>()> resolveVariables;
        std::function<BatchTargetEndpoint()> resolveTarget;
        std::function<void(const QString& statusText, bool active)> onStateChanged;
        std::function<void(const QString& errorMessage)> onError;
    };

    explicit BatchCommandRunner(QObject* parent = nullptr)
        : QObject(parent), timer_(new QTimer(this)) {
        timer_->setSingleShot(true);
        QObject::connect(timer_, &QTimer::timeout, this, [this] { step(); });
    }

    ~BatchCommandRunner() override { stop(); }

    void setCallbacks(Callbacks cb) { callbacks_ = std::move(cb); }
    bool active() const { return running_; }

    bool start(SessionController* controller, QVector<BatchQueueItem> queue, bool loop, QString* error = nullptr) {
        if (error) error->clear();
        if (running_) stop(QStringLiteral("已停止上一轮批量发送"));
        if (!controller || !controller->connected()) {
            if (error) *error = QStringLiteral("请先建立连接或绑定端口后再执行批量发送。");
            return false;
        }
        if (controller->periodicActive()) {
            if (error) *error = QStringLiteral("请先停止当前周期发送，再执行批量连发。");
            return false;
        }
        if (queue.isEmpty()) {
            if (error) *error = QStringLiteral("队列中没有可发送的指令。");
            return false;
        }

        const auto target = callbacks_.resolveTarget ? callbacks_.resolveTarget() : BatchTargetEndpoint{};
        QString leaseErr;
        const auto token = controller->acquireExclusiveSendLease(
            SendOwnerKind::Batch, target.broadcast ? 0 : target.clientId, &leaseErr);
        if (!token.valid()) {
            if (error) *error = leaseErr.isEmpty() ? QStringLiteral("无法获取批量发送通道租约") : leaseErr;
            return false;
        }

        controller_ = controller;
        lease_ = token;
        queue_ = std::move(queue);
        pos_ = 0;
        roundsDone_ = 0;
        looping_ = loop;
        running_ = true;
        notifyState(QStringLiteral("准备批量连发…"));
        step();
        return true;
    }

    void stop(const QString& reason = {}) {
        timer_->stop();
        const bool wasRunning = running_;
        if (controller_ && lease_.valid()) {
            controller_->releaseExclusiveSendLease(lease_);
        }
        lease_ = {};
        controller_ = nullptr;
        running_ = false;
        queue_.clear();
        pos_ = 0;
        if (wasRunning) notifyState(reason);
    }

private:
    void notifyState(const QString& status) {
        if (callbacks_.onStateChanged) callbacks_.onStateChanged(status, running_);
    }

    void step() {
        if (!running_) return;
        if (!controller_ || !controller_->connected() || !controller_->isSendLeaseValid(lease_)) {
            stop(QStringLiteral("连接已断开或目标客户端已离线，批量发送已停止"));
            return;
        }
        if (pos_ >= queue_.size()) {
            ++roundsDone_;
            if (looping_ && !queue_.isEmpty()) {
                pos_ = 0;
            } else {
                const int totalSteps = queue_.size();
                const int rounds = roundsDone_;
                stop(QStringLiteral("✓ 批量发送完成（共 %1 步 / %2 轮）").arg(totalSteps).arg(rounds));
                return;
            }
        }

        const auto item = queue_[pos_];
        const int displayStep = pos_ + 1;
        const int totalSteps = queue_.size();
        ++pos_;

        if (item.isDelay) {
            notifyState(QStringLiteral("批处理中：%1/%2 · 等待 %3 ms（第 %4 轮）")
                .arg(displayStep).arg(totalSteps).arg(item.delayMs).arg(roundsDone_ + 1));
            timer_->start(std::max(1, item.delayMs));
            return;
        }

        const auto vars = callbacks_.resolveVariables ? callbacks_.resolveVariables() : QMap<QString, QString>{};
        const QString resolved = substituteCommandVars(item.cmd.input, vars);
        QString err;
        auto bytes = encodePayload(resolved, item.cmd.hex, item.cmd.encoding, item.cmd.eol, &err);
        if (err.isEmpty()) bytes = appendChecksum(bytes, item.cmd.checksum, &err);
        if (!err.isEmpty()) {
            const QString stepName = item.cmd.name;
            stop(QStringLiteral("批量发送中断（%1）：%2").arg(stepName, err));
            if (callbacks_.onError)
                callbacks_.onError(QStringLiteral("批量发送第 %1 步（%2）失败：%3").arg(displayStep).arg(stepName, err));
            return;
        }

        const auto target = callbacks_.resolveTarget ? callbacks_.resolveTarget() : BatchTargetEndpoint{};
        if (!controller_->sendWithLease(lease_, bytes, target.clientId, target.broadcast, target.udpTarget)) {
            const QString sendErr = controller_->lastError().isEmpty()
                ? QStringLiteral("发送队列繁忙或目标无效")
                : controller_->lastError();
            stop(QStringLiteral("批量发送中断（%1）：%2").arg(item.cmd.name, sendErr));
            if (callbacks_.onError) callbacks_.onError(sendErr);
            return;
        }

        notifyState(QStringLiteral("正在连发 %1/%2：%3（%4 B · 第 %5 轮）")
            .arg(displayStep).arg(totalSteps).arg(item.cmd.name).arg(bytes.size()).arg(roundsDone_ + 1));

        const bool hasMore = (pos_ < queue_.size()) || looping_;
        if (hasMore) timer_->start(std::max(1, item.delayMs));
        else step();
    }

    QTimer* timer_ = nullptr;
    SessionController* controller_ = nullptr;
    SendLeaseToken lease_;
    QVector<BatchQueueItem> queue_;
    int pos_ = 0;
    int roundsDone_ = 0;
    bool running_ = false;
    bool looping_ = false;
    Callbacks callbacks_;
};

} // namespace portbridge
