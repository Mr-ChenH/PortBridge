#pragma once
#include "portbridge/workflow.hpp"
#include "portbridge/workspace_project.hpp"
#include <QWidget>
#include <memory>
class QCloseEvent;
class QResizeEvent;
namespace QtNodes {
class BasicGraphicsScene;
class GraphicsView;
} // namespace QtNodes
namespace portbridge {
class WorkflowGraphModel;
class WorkflowPage final : public QWidget {
    Q_OBJECT
  public:
    explicit WorkflowPage(QWidget *parent = nullptr);
    ~WorkflowPage() override;
    WorkflowRunner *runner() const;
    void setDarkTheme(bool);
    void setSessionProvider(std::function<SessionController *()>);
    void setNamedSessionProvider(std::function<SessionController *(const QString &)>);
    void setNamedSessionsListingProvider(std::function<QStringList()>);
    void setProfilesProvider(std::function<QVector<ConnectionConfig>()>);
    void setRunPreparation(std::function<bool(const WorkflowDocument &, QString *)>);
    // Synchronize with MainWindow's global project switcher when user creates/switches project inside WorkflowPage
    void setProjectSwitchCallback(std::function<bool(const QString &projectId)>);
    void setNewProjectCallback(std::function<void()>);
    void refreshProjectContext(bool loadProjectActiveFlow = false);
    QString currentWorkflowFilePath() const;
    WorkflowDocument document() const;
    WorkflowGraphModel *graphModel() const;
    QtNodes::BasicGraphicsScene *graphScene() const;
    QtNodes::GraphicsView *graphView() const;
    QString selectedNodeId() const;
    bool isDirty() const;
    // Loading and all graph edits are side-effect free. Runtime owns its snapshot.
    bool setDocument(const WorkflowDocument &, QString *error = nullptr);
    bool loadFile(const QString &, QString *error = nullptr);
    bool saveFile(const QString &, QString *error = nullptr);
    bool saveToLibrary(QString *savedPath = nullptr, QString *error = nullptr);
    bool addWorkflowFromTemplateToProject(const QString &templateKey, const QString &customName = {}, QString *savedPath = nullptr, QString *error = nullptr);
    bool exportReport(const QString &path, QString *error = nullptr) const;
    bool applyTemplate(const QString &key);
    void selectNode(const QString &, bool results = false);
    bool confirmLeave();
  public slots:
    void showTemplates();
    void validateFlow();
    void autoLayout();
    void startRun();
    void runProjectSuite();
    void stepOverRun();
    void testSelectedNode();
    void runFromSelectedNode();
    void toggleSelectedBreakpoint();

  protected:
    void closeEvent(QCloseEvent *) override;
    void resizeEvent(QResizeEvent *) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
} // namespace portbridge
