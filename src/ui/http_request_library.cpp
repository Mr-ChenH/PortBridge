#include "http_request_library.hpp"
#include "soft_ui.hpp"

#include <QAbstractItemModel>
#include <QApplication>
#include <QFontInfo>
#include <QHash>
#include <QItemSelectionModel>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QVector>
#include <algorithm>

namespace portbridge {
namespace {
constexpr int MethodRole = Qt::UserRole + 2;
constexpr int NameRole = Qt::UserRole + 3;

QString canonicalFolder(const QString &folder) {
    // The persisted blank and legacy display label represent one category.
    if (folder.trimmed().isEmpty() || folder == QStringLiteral("未分类"))
        return {};
    return folder; // User-defined names are not renamed or split on '/'.
}
QString folderLabel(const QString &folder) {
    return folder.isEmpty() ? QStringLiteral("未分类") : folder;
}
QString firstText(std::initializer_list<QString> candidates) {
    for (const auto &candidate : candidates)
        if (!candidate.isEmpty())
            return candidate;
    return {};
}
void addTags(QStringList &text, const QJsonValue &tags) {
    if (tags.isString())
        text.append(tags.toString());
    else
        for (const auto &tag : tags.toArray())
            if (tag.isString())
                text.append(tag.toString());
}
struct RequestRow {
    QString id, folder, method, name, path, search, tooltip;
};
struct FolderRow {
    QString key;
    QVector<int> requests;
};

// QModelIndex internalId is 0 for a folder and parent row + 1 for a leaf.
// No QObject/QWidget is allocated for a row, and paint only reads these strings.
class DirectoryModel final : public QAbstractItemModel {
public:
    explicit DirectoryModel(QObject *parent) : QAbstractItemModel(parent) {}
    QVector<RequestRow> requests;
    QVector<FolderRow> folders;
    QHash<QString, int> requestById;
    int count = 0;

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override {
        if (column != 0 || row < 0)
            return {};
        if (!parent.isValid())
            return row < folders.size() ? createIndex(row, column, quintptr(0)) : QModelIndex();
        if (parent.model() != this || parent.column() != 0 || parent.internalId() != 0 ||
            parent.row() >= folders.size())
            return {};
        return row < folders[parent.row()].requests.size()
                   ? createIndex(row, column, quintptr(parent.row() + 1))
                   : QModelIndex();
    }
    QModelIndex parent(const QModelIndex &child) const override {
        if (!child.isValid() || child.internalId() == 0)
            return {};
        return createIndex(int(child.internalId()) - 1, 0, quintptr(0));
    }
    int rowCount(const QModelIndex &parent = {}) const override {
        if (!parent.isValid())
            return int(folders.size());
        if (parent.column() != 0 || parent.internalId() != 0)
            return 0;
        return int(folders[parent.row()].requests.size());
    }
    int columnCount(const QModelIndex & = {}) const override { return 1; }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid())
            return {};
        const bool folder = index.internalId() == 0;
        const auto &group = folders[folder ? index.row() : int(index.internalId()) - 1];
        if (role == HttpRequestLibrary::FolderRole)
            return group.key;
        if (folder) {
            const QString label = folderLabel(group.key);
            if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
                return QStringLiteral("%1 · %2").arg(label).arg(group.requests.size());
            if (role == Qt::ToolTipRole || role == Qt::AccessibleDescriptionRole)
                return QStringLiteral("%1，%2 个接口；使用左右方向键展开或折叠")
                    .arg(label).arg(group.requests.size());
            return {}; // In particular, folders never have a request ID.
        }
        const auto &request = requests[group.requests[index.row()]];
        switch (role) {
        case HttpRequestLibrary::RequestIdRole: return request.id;
        case MethodRole: return request.method;
        case NameRole: return request.name;
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole: return request.method + QStringLiteral("  ") + request.name;
        case Qt::ToolTipRole:
        case Qt::AccessibleDescriptionRole: return request.tooltip;
        default: return {};
        }
    }
    Qt::ItemFlags flags(const QModelIndex &index) const override {
        return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::NoItemFlags;
    }
    void replaceRequests(QVector<RequestRow> rows, const QString &search, const QString &filter) {
        beginResetModel();
        requests = std::move(rows);
        requestById.clear();
        for (int i = 0; i < requests.size(); ++i)
            requestById.insert(requests[i].id, i);
        buildFolders(search, filter);
        endResetModel();
    }
    void filter(const QString &search, const QString &folder) {
        beginResetModel();
        buildFolders(search, folder);
        endResetModel();
    }
    QModelIndex findRequest(const QString &id) const {
        const auto found = requestById.constFind(id);
        if (found == requestById.cend())
            return {};
        for (int f = 0; f < folders.size(); ++f) {
            const auto &children = folders[f].requests;
            const auto row = std::find(children.cbegin(), children.cend(), found.value());
            if (row != children.cend())
                return index(int(row - children.cbegin()), 0, index(f, 0));
        }
        return {};
    }
private:
    void buildFolders(const QString &search, const QString &filter) {
        folders.clear();
        count = 0;
        QHash<QString, int> groups;
        for (int i = 0; i < requests.size(); ++i) {
            const auto &request = requests[i];
            if ((filter != QStringLiteral("*") && request.folder != filter) ||
                (!search.isEmpty() && !request.search.contains(search, Qt::CaseInsensitive)))
                continue;
            auto found = groups.constFind(request.folder);
            int group;
            if (found == groups.cend()) {
                group = int(folders.size());
                groups.insert(request.folder, group);
                folders.append({request.folder, {}});
            } else {
                group = found.value();
            }
            folders[group].requests.append(i);
            ++count;
        }
        // Keep category/request order from the store; place unclassified last.
        const auto unclassified = std::find_if(folders.begin(), folders.end(),
            [](const FolderRow &folder) { return folder.key.isEmpty(); });
        if (unclassified != folders.end())
            std::rotate(unclassified, unclassified + 1, folders.end());
    }
};

QColor methodColor(const QString &method, bool dark) {
    if (method == QStringLiteral("GET")) return QColor(dark ? "#6ee7b7" : "#08734f");
    if (method == QStringLiteral("POST")) return QColor(dark ? "#93c5fd" : "#1d4ed8");
    if (method == QStringLiteral("PUT")) return QColor(dark ? "#fcd34d" : "#92400e");
    if (method == QStringLiteral("PATCH")) return QColor(dark ? "#c4b5fd" : "#6d28d9");
    if (method == QStringLiteral("DELETE")) return QColor(dark ? "#fda4af" : "#be123c");
    return QColor(dark ? "#cbd5e1" : "#475569");
}
class DirectoryDelegate final : public QStyledItemDelegate {
public:
    explicit DirectoryDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    bool dark = false;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override {
        return {180, std::max(40, option.fontMetrics.height() + 16)};
    }
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        QStyleOptionViewItem row(option);
        initStyleOption(&row, index);
        const QString id = index.data(HttpRequestLibrary::RequestIdRole).toString();
        if (id.isEmpty()) {
            row.font.setBold(true);
            QStyledItemDelegate::paint(painter, row, index);
            return;
        }
        row.text.clear();
        const auto *style = row.widget ? row.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);
        painter->save();
        painter->setClipRect(row.rect);
        painter->setFont(row.font);
        const QFontMetrics metrics(row.font);
        const QString method = index.data(MethodRole).toString();
        const int badgeWidth = std::max(56, metrics.horizontalAdvance(method) + 14);
        const QRect badge(row.rect.left() + 4, row.rect.center().y() - 12, badgeWidth, 24);
        const QColor color = methodColor(method, dark);
        QColor background = color;
        background.setAlpha(dark ? 35 : 22);
        painter->setPen(Qt::NoPen);
        painter->setBrush(background);
        painter->drawRoundedRect(badge, 4, 4);
        painter->setPen(color);
        painter->drawText(badge, Qt::AlignCenter, method);
        const QRect nameRect = row.rect.adjusted(badgeWidth + 16, 0, -8, 0);
        painter->setPen(row.palette.color((row.state & QStyle::State_Selected)
                                             ? QPalette::HighlightedText : QPalette::Text));
        painter->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft,
            metrics.elidedText(index.data(NameRole).toString(), Qt::ElideRight,
                               std::max(0, nameRect.width())));
        painter->restore();
    }
};
} // namespace

struct HttpRequestLibrary::Impl {
    HttpRequestLibrary *view;
    DirectoryModel *model;
    DirectoryDelegate *delegate;
    QString project, search, filter = QStringLiteral("*"), selected;
    QHash<QString, QHash<QString, bool>> expansionByProject;
    QHash<QString, QString> selectedByProject;
    bool restoring = false;
    bool suppressDoubleClickRelease = false;

    explicit Impl(HttpRequestLibrary *owner) : view(owner),
        model(new DirectoryModel(owner)), delegate(new DirectoryDelegate(owner)) {}
    void restoreView(bool ensureSelectedVisible = false) {
        const auto state = expansionByProject.value(project);
        for (int i = 0; i < model->rowCount(); ++i) {
            const auto folder = model->index(i, 0);
            view->setExpanded(folder, !search.isEmpty() ||
                state.value(folder.data(FolderRole).toString(), false));
        }
        restoreSelection(ensureSelectedVisible);
    }
    void restoreSelection(bool ensureVisible) {
        const auto index = model->findRequest(selected);
        view->selectionModel()->clearSelection();
        view->selectionModel()->setCurrentIndex(index,
            index.isValid() ? QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows
                            : QItemSelectionModel::NoUpdate);
        if (index.isValid() && ensureVisible) {
            view->expand(index.parent());
            // Programmatic visibility becomes the normal fold state unless searching.
            if (search.isEmpty())
                expansionByProject[project][index.data(FolderRole).toString()] = true;
            view->scrollTo(index, QAbstractItemView::EnsureVisible);
        }
    }
    void refilter() {
        restoring = true;
        model->filter(search, filter);
        restoreView();
        restoring = false;
    }
};

HttpRequestLibrary::HttpRequestLibrary(QWidget *parent)
    : QTreeView(parent), d(std::make_unique<Impl>(this)) {
    setModel(d->model);
    setItemDelegate(d->delegate);
    setHeaderHidden(true);
    setUniformRowHeights(true);
    setIndentation(18);
    setRootIsDecorated(true);
    setItemsExpandable(true);
    setExpandsOnDoubleClick(false);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTextElideMode(Qt::ElideRight);
    setAnimated(false);
    auto body = font();
    if (QFontInfo(body).pixelSize() < 13)
        body.setPixelSize(13);
    setFont(body);
    setAccessibleName(QStringLiteral("HTTP 接口目录"));
    setAccessibleDescription(QStringLiteral("分类可折叠；单击或按 Enter 查看接口，方向键浏览目录"));
    connect(selectionModel(), &QItemSelectionModel::currentChanged, this,
        [this](const QModelIndex &index) {
            if (d->restoring)
                return;
            const auto id = index.data(RequestIdRole).toString();
            if (!id.isEmpty()) {
                d->selected = id;
                d->selectedByProject[d->project] = id;
            }
        });
    connect(this, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        const auto id = index.data(RequestIdRole).toString();
        if (id.isEmpty()) {
            setExpanded(index, !isExpanded(index));
            return;
        }
        d->selected = id;
        d->selectedByProject[d->project] = id;
        emit requestActivated(id);
    });
    auto rememberFold = [this](const QModelIndex &index, bool expanded) {
        if (!d->restoring && d->search.isEmpty())
            d->expansionByProject[d->project][index.data(FolderRole).toString()] = expanded;
    };
    connect(this, &QTreeView::expanded, this,
        [rememberFold](const QModelIndex &index) { rememberFold(index, true); });
    connect(this, &QTreeView::collapsed, this,
        [rememberFold](const QModelIndex &index) { rememberFold(index, false); });
    setDarkTheme(false);
}
HttpRequestLibrary::~HttpRequestLibrary() = default;

void HttpRequestLibrary::setRequests(const QJsonArray &requests, const QString &projectId) {
    QVector<RequestRow> rows;
    rows.reserve(requests.size());
    QSet<QString> ids;
    for (const auto &value : requests) {
        const auto request = value.toObject();
        if (request.value("projectId").toString(projectId) != projectId ||
            request.value("kind").toString(QStringLiteral("http")) != QStringLiteral("http"))
            continue;
        const QString id = request.value("id").toString();
        if (id.isEmpty() || ids.contains(id))
            continue;
        ids.insert(id);
        const auto params = request.value("params").toObject();
        const auto editor = request.value("editor").toObject();
        const auto doc = request.value("documentation").toObject();
        RequestRow row;
        row.id = id;
        row.folder = canonicalFolder(request.value("folder").toString());
        row.method = firstText({params.value("method").toString(),
            editor.value("method").toString(), request.value("method").toString(),
            doc.value("method").toString(), QStringLiteral("GET")}).toUpper();
        row.path = firstText({params.value("url").toString(), editor.value("baseUrl").toString(),
            request.value("path").toString(), doc.value("path").toString()});
        row.name = firstText({request.value("name").toString(), doc.value("summary").toString(),
            doc.value("path").toString(), row.path, QStringLiteral("未命名接口")});
        QStringList searchable{row.method, row.name, row.path, row.folder,
            folderLabel(row.folder), doc.value("path").toString(), doc.value("method").toString(),
            doc.value("summary").toString(), doc.value("source").toString(),
            request.value("source").toString()};
        addTags(searchable, request.value("tags"));
        addTags(searchable, doc.value("tags"));
        row.search = searchable.join(QLatin1Char('\n'));
        row.tooltip = folderLabel(row.folder) + QLatin1Char('\n') + row.method +
            QStringLiteral("  ") + row.name + QLatin1Char('\n') + row.path;
        rows.append(std::move(row));
    }
    d->restoring = true;
    if (d->project != projectId) {
        d->selectedByProject[d->project] = d->selected;
        d->project = projectId;
        d->selected = d->selectedByProject.value(projectId);
    }
    if (!d->selected.isEmpty() && !ids.contains(d->selected)) {
        d->selected.clear();
        d->selectedByProject[projectId].clear();
    }
    d->model->replaceRequests(std::move(rows), d->search, d->filter);
    d->restoreView();
    d->restoring = false;
}
void HttpRequestLibrary::setSearch(const QString &search) {
    const auto normalized = search.trimmed();
    if (d->search == normalized)
        return;
    d->search = normalized;
    d->refilter();
}
void HttpRequestLibrary::setFolderFilter(const QString &folder) {
    const auto normalized = folder == QStringLiteral("*") ? folder : canonicalFolder(folder);
    if (d->filter == normalized)
        return;
    d->filter = normalized;
    d->refilter();
}
QString HttpRequestLibrary::currentRequestId() const { return d->selected; }
void HttpRequestLibrary::setCurrentRequestId(const QString &id) {
    d->restoring = true;
    d->selected = d->model->requestById.contains(id) ? id : QString();
    d->selectedByProject[d->project] = d->selected;
    d->restoreSelection(true);
    d->restoring = false;
}
void HttpRequestLibrary::clearCurrentRequest() { setCurrentRequestId({}); }
int HttpRequestLibrary::requestCount() const { return d->model->count; }
void HttpRequestLibrary::setDarkTheme(bool dark) {
    d->delegate->dark = dark;
    // Native viewport/branch painting can use Window and WindowText rather
    // than Base and Text. Set both, including inactive/disabled color groups.
    const QColor background = design::soft::colors(dark).surface;
    const QColor alternate = design::soft::colors(dark).raised;
    const QColor text = design::soft::colors(dark).ink;
    const QColor selection = design::soft::colors(dark).selection;
    QPalette colors = design::soft::palette(QApplication::palette(),dark);
    colors.setColor(QPalette::Base, background);
    colors.setColor(QPalette::Window, background);
    colors.setColor(QPalette::AlternateBase, alternate);
    colors.setColor(QPalette::Text, text);
    colors.setColor(QPalette::WindowText, text);
    colors.setColor(QPalette::ButtonText, text);
    colors.setColor(QPalette::Highlight, selection);
    colors.setColor(QPalette::HighlightedText, text);
    // MainWindow's inherited QWidget stylesheet repolishes native views.
    // Keep the background/selection declaration local to this tree while
    // leaving native focus, branch indicators and row geometry to QTreeView.
    setStyleSheet(QStringLiteral(
        "QTreeView {font-size:13px;background-color:%1;alternate-background-color:%2;color:%3;"
        "selection-background-color:%4;selection-color:%3;}"
        "QTreeView::item:selected {background-color:%4;color:%3;}")
        .arg(background.name(), alternate.name(), text.name(), selection.name()));
    setPalette(colors);
    viewport()->setPalette(colors);
    viewport()->setBackgroundRole(QPalette::Base);
    viewport()->setAutoFillBackground(true);
    viewport()->update();
}
void HttpRequestLibrary::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!event->isAutoRepeat()) {
            const auto index = currentIndex();
            const auto id = index.data(RequestIdRole).toString();
            if (!id.isEmpty()) {
                d->selected = id;
                d->selectedByProject[d->project] = id;
                emit requestActivated(id);
            } else if (index.isValid()) {
                setExpanded(index, !isExpanded(index));
            }
        }
        event->accept();
        return;
    }
    QTreeView::keyPressEvent(event);
}
void HttpRequestLibrary::mouseDoubleClickEvent(QMouseEvent *event) {
    // The first release already opens the leaf. Suppress both the second press
    // and release: QAbstractItemView otherwise emits clicked again on release.
    d->suppressDoubleClickRelease = true;
    event->accept();
}
void HttpRequestLibrary::mousePressEvent(QMouseEvent *event) {
    d->suppressDoubleClickRelease = false;
    QTreeView::mousePressEvent(event);
}
void HttpRequestLibrary::mouseReleaseEvent(QMouseEvent *event) {
    if (d->suppressDoubleClickRelease) {
        d->suppressDoubleClickRelease = false;
        event->accept();
        return;
    }
    QTreeView::mouseReleaseEvent(event);
}

} // namespace portbridge
