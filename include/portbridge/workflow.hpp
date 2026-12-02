#pragma once
#include "portbridge/session_controller.hpp"
#include <QObject>
#include <QJsonObject>
#include <QPointF>
#include <QSet>
#include <QVector>
#include <QStringList>
#include <functional>
#include <memory>

namespace portbridge {
struct WorkflowNode { QString id, type, title; QPointF position; QJsonObject parameters; };
struct WorkflowEdge { QString id, from, to, port = QStringLiteral("success"); };
struct WorkflowIssue { QString nodeId, field, message; };
struct WorkflowLimits { int maxSteps = 10000; int maxDurationMs = 600000; int maxMessageBytes = 8*1024*1024; int observerQueueBytes = 4*1024*1024; int maxVariableBytes = 16*1024*1024; int maxLogEntries = 2000; };
struct WorkflowDocument {
    QString id, name, description;
    QVector<WorkflowNode> nodes;
    QVector<WorkflowEdge> edges;
    QJsonObject initialVariables;
    WorkflowLimits limits;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject&, WorkflowDocument*, QString* error = nullptr);
    static WorkflowDocument templateDocument(const QString& key);
    QVector<WorkflowIssue> validate() const;
};
struct WorkflowTemplateInfo { QString key, title, summary, category; };
QVector<WorkflowTemplateInfo> workflowTemplates();
struct WorkflowNodeDefinition { QString type, name, group, protocol, description; QStringList outputs; QJsonObject defaults; };
QVector<WorkflowNodeDefinition> workflowNodeDefinitions();
// Explicit snapshots for workflow-owned resources; existing profile v1 is untouched.
QJsonObject workflowConnectionConfigToJson(const ConnectionConfig&);
bool workflowConnectionConfigFromJson(const QJsonObject&, ConnectionConfig*, QString* error = nullptr);
// Automatic Sugiyama-style layered layout for workflow graphs.
void autoLayoutWorkflow(WorkflowDocument* document, bool horizontal = true);
// Local workflow library storage helpers under storageDirectory()/workflows/.
struct SavedWorkflowInfo { QString fileName, path, id, name, description; int nodeCount = 0; qint64 modifiedMs = 0; };
QString workflowLibraryDirectory();
QVector<SavedWorkflowInfo> listSavedWorkflows();

struct WorkflowLogEntry { QString nodeId, nodeTitle, status, detail; qint64 timestampMs = 0, elapsedMs = 0; };
enum class WorkflowRunState { Idle, Running, Paused, Completed, Failed, Stopped };
enum class WorkflowNodeState { Pending, Running, Succeeded, Failed, Skipped };
struct WorkflowNodeResult { WorkflowNodeState state = WorkflowNodeState::Pending; QJsonObject output; QString detail; qint64 elapsedMs = 0; };

class WorkflowRunner : public QObject {
    Q_OBJECT
public:
    explicit WorkflowRunner(QObject* parent = nullptr);
    ~WorkflowRunner() override;
    void setSessionProvider(std::function<SessionController*()> provider);
    void setNamedSessionProvider(std::function<SessionController*(const QString& handle)> provider);
    void setNamedSessionsListingProvider(std::function<QStringList()> provider);
    void setProfilesProvider(std::function<QVector<ConnectionConfig>()> provider);
    QStringList availableNamedSessions() const;
    bool start(const WorkflowDocument&, QString* error = nullptr);
    bool startFromNode(const WorkflowDocument&, const QString& startNodeId, const QJsonObject& seedVariables = {}, bool singleNodeOnly = false, QString* error = nullptr);
    bool stepOver(const WorkflowDocument& fallbackDoc = {}, QString* error = nullptr);
    void stop();
    void pause();
    void resume();
    void setBreakpoints(const QSet<QString>& nodeIds);
    QSet<QString> breakpoints() const;
    void toggleBreakpoint(const QString& nodeId);
    bool setRuntimeVariable(const QString& key, const QJsonValue& value, QString* error = nullptr);
    bool active() const;
    WorkflowRunState state() const;
    QString runId() const;
    QString activeNodeId() const;
    QString nextNodeId() const;
    QString resourceSummary() const;
    QStringList activeResourceHandles() const;
    QJsonObject variables() const;
    QVector<WorkflowLogEntry> logs() const;
    WorkflowNodeResult result(const QString& nodeId) const;
    QSet<QString> visitedEdges() const;
    // True while this runner owns/borrows the given raw session for communication.
    bool usesSession(const SessionController*) const;
signals:
    void stateChanged();
    void nodeChanged(const QString& nodeId);
    void breakpointHit(const QString& nodeId);
    void logsChanged();
    void variablesChanged();
    void resourceChanged();
    void finished(bool succeeded, const QString& error);
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
