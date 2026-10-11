#pragma once

#include <QJsonArray>
#include <QTreeView>
#include <memory>

namespace portbridge {

// A two-level, model-backed HTTP directory. Selection survives filtering;
// only an explicit user click or Enter emits requestActivated.
class HttpRequestLibrary final : public QTreeView {
    Q_OBJECT
public:
    static constexpr int RequestIdRole = Qt::UserRole;
    static constexpr int FolderRole = Qt::UserRole + 1;

    explicit HttpRequestLibrary(QWidget *parent = nullptr);
    ~HttpRequestLibrary() override;

    void setRequests(const QJsonArray &requests, const QString &projectId);
    void setSearch(const QString &search);
    void setFolderFilter(const QString &folder); // "*" includes all folders.
    QString currentRequestId() const;
    void setCurrentRequestId(const QString &id);
    void clearCurrentRequest();
    int requestCount() const; // Matching leaves, including collapsed ones.
    void setDarkTheme(bool dark);

signals:
    void requestActivated(const QString &id);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace portbridge
