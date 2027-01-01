#pragma once
#include "portbridge/types.hpp"
#include "portbridge/session_interfaces.hpp"
#include "portbridge/protocol_parser.hpp"
#include <QObject>
#include <QString>
#include <QByteArray>
#include <QVector>
#include <memory>
#include <optional>
#include <functional>

namespace portbridge {
struct Command {
    QString name;
    QString input;
    bool hex = true;
    QString encoding = QStringLiteral("UTF-8");
    QString eol = QStringLiteral("none");
    bool periodic = false;
    int intervalMs = 1000;
    int count = 10;
    QString checksum = QStringLiteral("none");
    bool batchChecked = false;
    int batchDelayMs = 200;
    QString group;
};
struct AutoReplyRule {
    QString name;
    bool enabled = true;
    QString matchMode = QStringLiteral("hex_contains"); // "hex_contains", "hex_exact", "text_contains"
    QString pattern;
    Command response;
    int delayMs = 0;
};
QByteArray encodePayload(const QString& input, bool hex, const QString& encoding, const QString& eol, QString* error = nullptr);
QByteArray appendChecksum(const QByteArray& payload, const QString& kind, QString* error = nullptr);
QString formatHex(const SharedBytes& bytes);
QVector<ConnectionConfig> loadProfiles(QString* error = nullptr);
bool saveProfiles(const QVector<ConnectionConfig>& profiles, QString* error = nullptr);
QVector<ConnectionConfig> loadProfilesFromDir(const QString& directory, QString* error = nullptr);
bool saveProfilesToDir(const QString& directory, const QVector<ConnectionConfig>& profiles, QString* error = nullptr);

QVector<Command> loadCommands(QString* error = nullptr);
bool saveCommands(const QVector<Command>& commands, QString* error = nullptr);
QVector<Command> loadCommandsFromDir(const QString& directory, QString* error = nullptr);
bool saveCommandsToDir(const QString& directory, const QVector<Command>& commands, QString* error = nullptr);

QVector<AutoReplyRule> loadAutoReplyRules(QString* error = nullptr);
bool saveAutoReplyRules(const QVector<AutoReplyRule>& rules, QString* error = nullptr);
QVector<AutoReplyRule> loadAutoReplyRulesFromDir(const QString& directory, QString* error = nullptr);
bool saveAutoReplyRulesToDir(const QString& directory, const QVector<AutoReplyRule>& rules, QString* error = nullptr);

QVector<ProtocolParserRule> loadProtocolParserRules(QString* error = nullptr);
bool saveProtocolParserRules(const QVector<ProtocolParserRule>& rules, QString* error = nullptr);
QVector<ProtocolParserRule> loadProtocolParserRulesFromDir(const QString& directory, QString* error = nullptr);
bool saveProtocolParserRulesToDir(const QString& directory, const QVector<ProtocolParserRule>& rules, QString* error = nullptr);
bool importProfiles(const QString& path, QVector<ConnectionConfig>* profiles, QString* error = nullptr);
bool exportProfiles(const QString& path, const QVector<ConnectionConfig>& profiles, QString* error = nullptr);
bool importCommands(const QString& path, QVector<Command>* commands, QString* error = nullptr);
bool exportCommands(const QString& path, const QVector<Command>& commands, QString* error = nullptr);
// Runs on the calling thread; progress returns false to cancel before commit.
// GUI callers must execute offline exports in their background export worker.
using CaptureExportProgress = std::function<bool(std::uint64_t processedBytes, std::uint64_t totalBytes)>;
struct CaptureReadSummary {
    std::uint64_t startedUs = 0;
    std::uint64_t records = 0;
    std::uint64_t bytes = 0;
    bool complete = false;
};
bool streamCaptureFile(const QString& capturePath,
                       const std::function<bool(const DataRecord&, std::uint64_t filePos, std::uint64_t fileSize)>& onRecord,
                       CaptureReadSummary* summaryOut = nullptr,
                       QString* error = nullptr,
                       const std::function<bool(std::uint64_t startedUs)>& onHeader = {},
                       const std::function<bool(std::uint64_t processedBytes, std::uint64_t totalBytes)>& onProgress = {});
bool exportCapture(const QString& capturePath, const QString& outputPath, QString* error = nullptr,
                   const CaptureExportProgress& progress = {});

class SessionController : public QObject, public IRawStreamSource, public ILeasedSender {
    Q_OBJECT
public:
    explicit SessionController(QObject* parent = nullptr);
    ~SessionController() override;
    void start(const ConnectionConfig& config);
    // Stops activity and clears selected-configuration state without connecting.
    void selectConfiguration(const ConnectionConfig& config);
    void stop();
    // Explicit UDP targets belong to the request; the configured default is unchanged.
    bool send(const QByteArray& payload, std::uint64_t clientId = 0, bool broadcast = false, std::optional<Endpoint> udpTarget = std::nullopt);
    SendLeaseToken acquireExclusiveSendLease(SendOwnerKind kind, std::uint64_t targetClientId = 0, QString* error = nullptr) override;
    void releaseExclusiveSendLease(const SendLeaseToken& token) override;
    bool isSendLeaseValid(const SendLeaseToken& token) const override;
    bool hasExclusiveSendLease() const override;
    SendOwnerKind activeSendLeaseOwner() const override;
    bool sendWithLease(const SendLeaseToken& token, const QByteArray& payload, std::uint64_t clientId = 0, bool broadcast = false, std::optional<Endpoint> udpTarget = std::nullopt) override;
    bool startPeriodic(const QByteArray& payload, int intervalMs, int count = 0, std::uint64_t clientId = 0, bool broadcast = false, std::optional<Endpoint> udpTarget = std::nullopt);
    bool setUdpTarget(const QString& address, int port, QString* error = nullptr);
    bool udpTargetReady() const;
    void stopPeriodic();
    bool periodicActive() const;
    int periodicSent() const;
    bool connected() const override;
    bool connecting() const;
    QString statusText() const;
    QString lastError() const override;
    ConnectionConfig config() const override;
    Endpoint localEndpoint() const;
    std::vector<ClientInfo> clients() const;
    void disconnectClient(std::uint64_t id);
    void setSerialLines(bool dtr, bool rts);
    bool serialDtr() const;
    bool serialRts() const;
    ModemSignals modemSignals() const;
    void setAutoReplyEnabled(bool enabled);
    bool autoReplyEnabled() const;
    void setAutoReplyRules(const QVector<AutoReplyRule>& rules);
    QVector<AutoReplyRule> autoReplyRules() const;
    std::uint64_t autoReplyCount() const;
    std::uint64_t sessionEpoch() const override;
    // At most four observers; 256 bytes..64 MiB each. Zero indicates rejection.
    std::uint64_t observeRaw(std::size_t queueBytes, QString* error = nullptr) override;
    RawObservation takeRawObservation(std::uint64_t observerId) override;
    void removeRawObserver(std::uint64_t observerId) override;
    void setHighSpeed(bool enabled);
    bool highSpeed() const;
    void setDisplayPaused(bool paused);
    bool displayPaused() const;
    void clearDisplay();
    void resetStatistics();
    Statistics statistics() const;
    std::vector<DataRecord> takeDisplayRecords();
    bool startRecording(const RecordingOptions& options, QString* error = nullptr);
    void stopRecording();
    bool recording() const;
    std::vector<CaptureInfo> captures() const;
    // Coalesced asynchronous rescan; callers can poll captures().
    void refreshCaptures(const QString& directory);
signals:
    void stateChanged();
    void statisticsChanged();
    void dataAvailable();
    void clientsChanged();
    void errorOccurred(const QString& message);
    void recordingChanged();
    void periodicChanged();
private:
    friend struct detailSessionTestAccess;
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
