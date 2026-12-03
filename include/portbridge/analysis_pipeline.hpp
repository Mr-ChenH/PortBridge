#pragma once

#include "portbridge/protocol_parser.hpp"
#include "portbridge/session_controller.hpp"
#include <QByteArray>
#include <QFileInfo>
#include <QString>
#include <QVector>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace portbridge {

enum class AnalysisSourceMode {
    ParserRules = 0,
    FireWater = 1,
    JustFloat = 2
};

struct DecodedFrameRecord {
    QString sessionId;
    std::uint64_t timestampUs = 0;
    std::uint64_t connectionId = 0;
    std::uint64_t sequence = 0;
    QVector<ProtocolParseResult> results;
};

struct AnalysisBatch {
    QVector<DecodedFrameRecord> decodedFrames;
    QVector<ParsedSample> samples;
    bool gapOccurred = false;
    QString gapReason;
    bool slotFull = false;
    QString statusMessage;
};

// Pure, UI-free real-time & offline analysis pipeline.
// - Live mode polls a single bounded observeRaw() subscription on SessionController
//   (never running parsing inside SessionController's mutex).
// - On observer overflow, emits an independent gap event, resets cross-chunk
//   decoders, releases the fenced observer, and re-subscribes on the live session.
// - Offline replay feeds records from streamCaptureFile() into the exact same
//   processRecord() decoder path.
class AnalysisPipeline {
public:
    explicit AnalysisPipeline(std::size_t observerQueueBytes = 4 * 1024 * 1024)
        : queueBytes_(observerQueueBytes < 4096 ? 4096 : observerQueueBytes) {}

    ~AnalysisPipeline() { detach(); }

    AnalysisPipeline(const AnalysisPipeline&) = delete;
    AnalysisPipeline& operator=(const AnalysisPipeline&) = delete;

    void setObserverQueueBytes(std::size_t bytes) {
        queueBytes_ = bytes < 1024 ? 1024 : bytes;
        if (controller_ && observerId_) {
            controller_->removeRawObserver(observerId_);
            observerId_ = 0;
            trySubscribe();
        }
    }

    void setRules(const QVector<ProtocolParserRule>& rules) {
        rules_ = rules;
        for (auto& r : rules_) r.ensureStableIds();
    }
    const QVector<ProtocolParserRule>& rules() const { return rules_; }

    void setRulesEnabled(bool on) { rulesEnabled_ = on; }
    bool rulesEnabled() const { return rulesEnabled_; }

    void setPlotMode(AnalysisSourceMode mode) {
        if (plotMode_ != mode) {
            plotMode_ = mode;
            resetStreamDecoders();
        }
    }
    AnalysisSourceMode plotMode() const { return plotMode_; }

    void resetStreamDecoders() {
        fireWater_.reset();
        justFloat_.reset();
    }

    void setSessionId(const QString& sid) { sessionId_ = sid; }
    QString sessionId() const { return sessionId_; }

    std::uint64_t justFloatResyncDrops() const { return justFloat_.resyncDrops(); }
    bool isSubscribed() const { return observerId_ != 0; }
    bool isSlotFull() const { return slotFull_; }
    QString statusMessage() const { return statusMessage_; }

    void attach(SessionController* controller) {
        if (controller_ == controller) {
            if (controller_ && !observerId_ && controller_->connected()) trySubscribe();
            return;
        }
        detach();
        controller_ = controller;
        resetStreamDecoders();
        if (controller_ && controller_->connected()) trySubscribe();
    }

    void detach() {
        if (controller_ && observerId_) {
            controller_->removeRawObserver(observerId_);
        }
        observerId_ = 0;
        controller_ = nullptr;
        slotFull_ = false;
        statusMessage_.clear();
        attachedEpoch_ = 0;
    }

    // Processes a single DataRecord through the active rules & plot decoder.
    // Shared identically between live observeRaw polling and offline .pbc replay.
    // Note: DataRecord::sequence increments across RX/TX/System, while observeRaw
    // only delivers RX; non-adjacent RX sequence numbers are normal and NEVER
    // treated as packet loss.
    void processRecord(const DataRecord& rec, AnalysisBatch* out) {
        if (!out) return;
        if (rec.direction != Direction::Receive || !rec.payload || rec.payload->empty()) return;
        const QByteArray raw(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()));

        if (rulesEnabled_ && !rules_.isEmpty()) {
            auto results = parseFrameWithRules(rules_, raw);
            if (!results.isEmpty()) {
                if (plotMode_ == AnalysisSourceMode::ParserRules) {
                    auto samples = extractTypedSamplesFromResults(results, rec.timestampUs, rec.connectionId, rec.sequence);
                    for (auto& s : samples) { s.sessionId = sessionId_; out->samples.push_back(std::move(s)); }
                }
                DecodedFrameRecord frame;
                frame.sessionId = sessionId_;
                frame.timestampUs = rec.timestampUs;
                frame.connectionId = rec.connectionId;
                frame.sequence = rec.sequence;
                frame.results = std::move(results);
                out->decodedFrames.push_back(std::move(frame));
            }
        }

        if (plotMode_ == AnalysisSourceMode::FireWater) {
            auto samples = fireWater_.feed(raw, rec.timestampUs, rec.connectionId, rec.sequence);
            for (auto& s : samples) { s.sessionId = sessionId_; out->samples.push_back(std::move(s)); }
        } else if (plotMode_ == AnalysisSourceMode::JustFloat) {
            auto samples = justFloat_.feed(raw, rec.timestampUs, rec.connectionId, rec.sequence);
            for (auto& s : samples) { s.sessionId = sessionId_; out->samples.push_back(std::move(s)); }
        }
    }

    // Polls the bounded observeRaw subscription on the caller (UI) thread.
    AnalysisBatch poll() {
        AnalysisBatch batch;
        if (!controller_) return batch;

        const bool live = controller_->connected();
        const auto currentEpoch = controller_->sessionEpoch();

        if (!live) {
            if (observerId_) {
                // Drain any final queued records before releasing the observer.
                const auto obs = controller_->takeRawObservation(observerId_);
                for (const auto& r : obs.records) processRecord(r, &batch);
                if (!obs.error.isEmpty()) {
                    batch.gapOccurred = true;
                    batch.gapReason = obs.error;
                    resetStreamDecoders();
                }
                controller_->removeRawObserver(observerId_);
                observerId_ = 0;
            }
            slotFull_ = false;
            statusMessage_.clear();
            attachedEpoch_ = 0;
            return batch;
        }

        // If session epoch changed (reconnect/restart), reset decoders & resubscribe.
        if (observerId_ && attachedEpoch_ && attachedEpoch_ != currentEpoch) {
            controller_->removeRawObserver(observerId_);
            observerId_ = 0;
            resetStreamDecoders();
            batch.gapOccurred = true;
            batch.gapReason = QStringLiteral("会话已重新建立，分析解码器已重置并开启新曲线段");
        }

        if (!observerId_) {
            trySubscribe();
            if (slotFull_) {
                batch.slotFull = true;
                batch.statusMessage = statusMessage_;
                return batch;
            }
        }
        if (!observerId_) return batch;

        const auto obs = controller_->takeRawObservation(observerId_);
        for (const auto& r : obs.records) processRecord(r, &batch);

        if (!obs.error.isEmpty()) {
            // P0-1: Independent gap status event + decoder reset + observer re-subscription!
            batch.gapOccurred = true;
            batch.gapReason = obs.error;
            resetStreamDecoders();
            controller_->removeRawObserver(observerId_);
            observerId_ = 0;
            if (controller_->connected()) {
                trySubscribe();
                if (slotFull_) {
                    batch.slotFull = true;
                    batch.statusMessage = statusMessage_;
                }
            }
        }
        return batch;
    }

    // Streaming offline .pbc replay: yields bounded AnalysisBatch chunks via callback
    // without accumulating the entire capture in memory. Return false from onChunk to cancel.
    bool replayCaptureFileStreaming(
        const QString& capturePath,
        const std::function<bool(AnalysisBatch&& chunk, std::uint64_t bytesDone, std::uint64_t bytesTotal)>& onChunk,
        CaptureReadSummary* summaryOut = nullptr,
        QString* error = nullptr,
        int chunkRecords = 256) {
        if (!onChunk) return false;
        resetStreamDecoders();
        if (sessionId_.isEmpty())
            sessionId_ = QStringLiteral("replay:%1").arg(QFileInfo(capturePath).fileName());
        AnalysisBatch pending;
        int recordsInChunk = 0;
        std::uint64_t lastDone = 0, lastTotal = 0;
        const int maxChunk = std::max(1, chunkRecords);
        const bool ok = streamCaptureFile(
            capturePath,
            [&](const DataRecord& rec, std::uint64_t done, std::uint64_t total) -> bool {
                lastDone = done;
                lastTotal = total;
                processRecord(rec, &pending);
                if (++recordsInChunk >= maxChunk) {
                    recordsInChunk = 0;
                    if (!pending.decodedFrames.isEmpty() || !pending.samples.isEmpty()) {
                        AnalysisBatch chunk = std::move(pending);
                        pending = {};
                        if (!onChunk(std::move(chunk), done, total)) return false;
                    }
                }
                return true;
            },
            summaryOut,
            error);
        if (ok && (!pending.decodedFrames.isEmpty() || !pending.samples.isEmpty())) {
            onChunk(std::move(pending), lastDone, lastTotal);
        }
        return ok;
    }

    // Sequential offline .pbc replay using the exact same streamCaptureFile() reader
    // and processRecord() decoder pipeline as live analysis.
    bool replayCaptureFile(const QString& capturePath, AnalysisBatch* outBatch,
                           CaptureReadSummary* summaryOut = nullptr, QString* error = nullptr) {
        if (!outBatch) return false;
        *outBatch = {};
        resetStreamDecoders();
        if (sessionId_.isEmpty())
            sessionId_ = QStringLiteral("replay:%1").arg(QFileInfo(capturePath).fileName());
        return streamCaptureFile(
            capturePath,
            [&](const DataRecord& rec, std::uint64_t, std::uint64_t) -> bool {
                processRecord(rec, outBatch);
                return true;
            },
            summaryOut,
            error);
    }

private:
    void trySubscribe() {
        if (!controller_ || !controller_->connected()) return;
        QString err;
        observerId_ = controller_->observeRaw(queueBytes_, &err);
        if (observerId_) {
            attachedEpoch_ = controller_->sessionEpoch();
            if (sessionId_.isEmpty() || sessionId_.startsWith(QStringLiteral("session:"))) {
                sessionId_ = QStringLiteral("session:%1#%2")
                    .arg(QString::fromStdString(controller_->config().name))
                    .arg(attachedEpoch_);
            }
            slotFull_ = false;
            statusMessage_.clear();
        } else {
            slotFull_ = true;
            statusMessage_ = QStringLiteral("分析未启动（观察槽位已满：%1）").arg(err);
        }
    }

    SessionController* controller_ = nullptr;
    std::uint64_t observerId_ = 0;
    std::uint64_t attachedEpoch_ = 0;
    QString sessionId_;
    std::size_t queueBytes_ = 4 * 1024 * 1024;
    bool slotFull_ = false;
    QString statusMessage_;
    bool rulesEnabled_ = true;
    AnalysisSourceMode plotMode_ = AnalysisSourceMode::ParserRules;
    QVector<ProtocolParserRule> rules_;
    FireWaterDecoder fireWater_;
    JustFloatDecoder justFloat_;
};

} // namespace portbridge
