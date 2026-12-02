#include "ui/http_request_library.hpp"

#include <QAbstractItemModelTester>
#include <QAccessible>
#include <QApplication>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QFontInfo>
#include <QItemSelectionModel>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStyleFactory>
#include <QTimer>
#include <QtTest>

using portbridge::HttpRequestLibrary;
namespace {
QJsonObject request(const QString &id, const QString &name, const QString &folder,
                    const QString &method = QStringLiteral("GET"),
                    const QString &path = QStringLiteral("/items"),
                    const QString &project = QStringLiteral("p")) {
    return {{"id", id}, {"kind", "http"}, {"projectId", project},
            {"name", name}, {"folder", folder},
            {"params", QJsonObject{{"method", method}, {"url", "https://example.invalid" + path}}},
            {"documentation", QJsonObject{{"method", method}, {"path", path},
                {"source", "https://definition.invalid/openapi.json"},
                {"tags", QJsonArray{"secondary-tag", folder}}}}};
}
QModelIndex folderIndex(HttpRequestLibrary &view, const QString &folder) {
    for (int i = 0; i < view.model()->rowCount(); ++i) {
        const auto index = view.model()->index(i, 0);
        if (index.data(HttpRequestLibrary::FolderRole).toString() == folder)
            return index;
    }
    return {};
}
QModelIndex leafIndex(HttpRequestLibrary &view, const QString &id) {
    for (int i = 0; i < view.model()->rowCount(); ++i) {
        const auto parent = view.model()->index(i, 0);
        for (int j = 0; j < view.model()->rowCount(parent); ++j) {
            const auto child = view.model()->index(j, 0, parent);
            if (child.data(HttpRequestLibrary::RequestIdRole).toString() == id)
                return child;
        }
    }
    return {};
}
void show(HttpRequestLibrary &view) {
    view.resize(320, 420);
    view.show();
    view.setFocus();
    QCoreApplication::processEvents();
}
void click(HttpRequestLibrary &view, const QModelIndex &index) {
    view.scrollTo(index);
    QCoreApplication::processEvents();
    QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier,
                      view.visualRect(index).center());
}
QJsonArray sample() {
    return {request("a", "Read users", "Users", "GET", "/users/{id}"),
            request("b", "Create user", "Users", "POST", "/users"),
            request("c", "Delete order", "Orders", "DELETE", "/orders/{id}"),
            request("d", "Loose request", "", "PATCH", "/loose")};
}
} // namespace

class HttpRequestLibraryTest final : public QObject {
    Q_OBJECT
private slots:
    void independentFoldersCountsAndIdentity() {
        static_assert(HttpRequestLibrary::RequestIdRole == Qt::UserRole);
        static_assert(HttpRequestLibrary::FolderRole == Qt::UserRole + 1);
        HttpRequestLibrary view;
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        QAbstractItemModelTester modelTester(view.model(),
            QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto rows = sample();
        rows.append(request("foreign", "Other project", "Users", "GET", "/other", "other"));
        auto ws = request("ws", "Socket", "Users");
        ws["kind"] = "ws";
        rows.append(ws);
        view.setRequests(rows, "p");
        QCOMPARE(view.requestCount(), 4);
        QCOMPARE(view.model()->rowCount(), 3);
        QSet<QString> ids;
        int leaves = 0;
        for (int i = 0; i < view.model()->rowCount(); ++i) {
            const auto parent = view.model()->index(i, 0);
            QVERIFY(!parent.data(HttpRequestLibrary::RequestIdRole).isValid());
            QVERIFY(!parent.parent().isValid());
            const int count = view.model()->rowCount(parent);
            QVERIFY(parent.data().toString().endsWith(QString::number(count)));
            for (int j = 0; j < count; ++j) {
                const auto child = view.model()->index(j, 0, parent);
                QCOMPARE(child.parent(), parent);
                QCOMPARE(view.model()->rowCount(child), 0);
                QVERIFY(child.data(HttpRequestLibrary::RequestIdRole).isValid());
                QVERIFY(!view.indexWidget(child));
                ids.insert(child.data(HttpRequestLibrary::RequestIdRole).toString());
                ++leaves;
            }
        }
        QCOMPARE(leaves, 4);
        QCOMPARE(ids, (QSet<QString>{"a", "b", "c", "d"}));
        QVERIFY(leafIndex(view, "a").data().toString().contains("GET"));
        QVERIFY(leafIndex(view, "a").data().toString().contains("Read users"));
        view.setCurrentRequestId("a");
        rows[0] = request("a", "Renamed", "Orders", "PUT", "/renamed");
        view.setRequests(rows, "p");
        QCOMPARE(view.currentRequestId(), "a");
        QCOMPARE(view.currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(), "a");
        QCOMPARE(leafIndex(view, "a").data(HttpRequestLibrary::FolderRole).toString(), "Orders");
        QCOMPARE(activated.count(), 0);
    }
    void categoryToggleAndArrowNavigationAreSilent() {
        HttpRequestLibrary view;
        view.setRequests(sample(), "p");
        show(view);
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        const auto folder = folderIndex(view, "Users");
        QVERIFY(!view.isExpanded(folder));
        click(view, folder);
        QVERIFY(view.isExpanded(folder));
        click(view, folder);
        QVERIFY(!view.isExpanded(folder));
        // The native branch arrow must also toggle exactly once.
        const auto rect = view.visualRect(folder);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, Qt::NoModifier,
            QPoint(rect.left() - view.indentation() / 2, rect.center().y()));
        QVERIFY(view.isExpanded(folder));
        view.setCurrentIndex(folder);
        QTest::keyClick(&view, Qt::Key_Left);
        QVERIFY(!view.isExpanded(folder));
        QTest::keyClick(&view, Qt::Key_Right);
        QVERIFY(view.isExpanded(folder));
        QTest::keyClick(&view, Qt::Key_Return);
        QVERIFY(!view.isExpanded(folder));
        QCOMPARE(view.currentRequestId(), QString());
        QCOMPARE(activated.count(), 0);
    }
    void clickEnterAndDoubleClickActivateOnlyOnce() {
        HttpRequestLibrary view;
        view.setRequests(sample(), "p");
        view.expand(folderIndex(view, "Users"));
        show(view);
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        const auto leaf = leafIndex(view, "a");
        click(view, leaf);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.at(0).at(0).toString(), "a");
        QCOMPARE(view.currentRequestId(), "a");
        // Complete the second double-click event/release after the first click.
        const auto point = view.visualRect(leaf).center();
        QTest::mouseDClick(view.viewport(), Qt::LeftButton, Qt::NoModifier, point);
        QTest::mouseRelease(view.viewport(), Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(activated.count(), 1);
        QTest::keyClick(&view, Qt::Key_Down);
        QCOMPARE(view.currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(), "b");
        QCOMPARE(activated.count(), 1);
        QTest::keyClick(&view, Qt::Key_Return);
        QCOMPARE(activated.count(), 2);
        QCOMPARE(activated.at(1).at(0).toString(), "b");
        QKeyEvent repeated(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "", true);
        QApplication::sendEvent(&view, &repeated);
        QCOMPARE(activated.count(), 2);
        QTest::keyClick(&view, Qt::Key_Enter);
        QCOMPARE(activated.count(), 3);
        click(view, leafIndex(view, "a")); // A normal click after a double-click still works.
        QCOMPARE(activated.count(), 4);
        QCOMPARE(activated.at(3).at(0).toString(), "a");
    }
    void programmaticSelectionAndCancelledNavigation() {
        HttpRequestLibrary view;
        view.setRequests(sample(), "p");
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        view.setCurrentRequestId("a");
        QVERIFY(view.isExpanded(folderIndex(view, "Users")));
        QCOMPARE(view.currentRequestId(), "a");
        QCOMPARE(activated.count(), 0);
        show(view);
        connect(&view, &HttpRequestLibrary::requestActivated, &view,
            [&view](const QString &) { view.setCurrentRequestId("a"); });
        click(view, leafIndex(view, "b"));
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.at(0).at(0).toString(), "b");
        QCOMPARE(view.currentRequestId(), "a");
        QCOMPARE(view.currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(), "a");
        view.setRequests(sample(), "p");
        QCOMPARE(view.currentRequestId(), "a");
        QCOMPARE(activated.count(), 1);
        view.clearCurrentRequest();
        QVERIFY(view.currentRequestId().isEmpty());
        QVERIFY(!view.currentIndex().isValid());
        QVERIFY(view.selectionModel()->selectedIndexes().isEmpty());
        QCOMPARE(activated.count(), 1);
    }
    void searchableFieldsAndHiddenSelection() {
        HttpRequestLibrary view;
        view.setRequests(sample(), "p");
        view.setCurrentRequestId("a");
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        const QList<QPair<QString, int>> searches{
            {"pOsT", 1}, {"Read users", 1}, {"/users/{id}", 1}, {"Orders", 1},
            {"secondary-tag", 4}, {"definition.invalid", 4}, {"未分类", 1}, {"no-match", 0}};
        for (const auto &search : searches) {
            view.setSearch(search.first);
            QCOMPARE(view.requestCount(), search.second);
            QCOMPARE(view.currentRequestId(), "a");
            for (int i = 0; i < view.model()->rowCount(); ++i)
                QVERIFY(view.isExpanded(view.model()->index(i, 0)));
        }
        QVERIFY(!view.currentIndex().isValid());
        view.setRequests(sample(), "p");
        QCOMPARE(view.currentRequestId(), "a");
        QCOMPARE(view.requestCount(), 0);
        view.setSearch("");
        QCOMPARE(view.requestCount(), 4);
        QCOMPARE(view.currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(), "a");
        view.setFolderFilter("Orders");
        QCOMPARE(view.requestCount(), 1);
        QCOMPARE(view.model()->rowCount(), 1);
        QCOMPARE(view.currentRequestId(), "a");
        QVERIFY(!view.currentIndex().isValid());
        view.setCurrentRequestId("b"); // A programmatically restored hidden ID stays hidden.
        QCOMPARE(view.currentRequestId(), "b");
        QVERIFY(!view.currentIndex().isValid());
        view.setCurrentRequestId("a");
        view.setFolderFilter("*");
        QCOMPARE(view.currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(), "a");
        QCOMPARE(activated.count(), 0);
    }
    void expansionRestoresAcrossSearchRebuildAndProjects() {
        HttpRequestLibrary view;
        auto rows = sample();
        rows.append(request("q-a", "Other", "Users", "GET", "/other", "q"));
        view.setRequests(rows, "p");
        view.expand(folderIndex(view, "Users"));
        view.collapse(folderIndex(view, "Orders"));
        view.setCurrentRequestId("a");
        view.collapse(folderIndex(view, "Users")); // Deliberately fold selected category.
        view.expand(folderIndex(view, "Orders"));
        view.setSearch("secondary-tag");
        QVERIFY(view.isExpanded(folderIndex(view, "Users")));
        view.collapse(folderIndex(view, "Orders")); // Search changes are temporary.
        view.setRequests(rows, "p");
        QVERIFY(view.isExpanded(folderIndex(view, "Orders")));
        view.setSearch("");
        QVERIFY(!view.isExpanded(folderIndex(view, "Users")));
        QVERIFY(view.isExpanded(folderIndex(view, "Orders")));
        QCOMPARE(view.currentRequestId(), "a");
        view.setRequests(rows, "p");
        QVERIFY(!view.isExpanded(folderIndex(view, "Users")));
        QVERIFY(view.isExpanded(folderIndex(view, "Orders")));
        view.setRequests(rows, "q");
        QVERIFY(!view.isExpanded(folderIndex(view, "Users")));
        view.setCurrentRequestId("q-a");
        QVERIFY(view.isExpanded(folderIndex(view, "Users")));
        view.setSearch("secondary-tag");
        view.setRequests(rows, "p");
        view.setSearch("");
        QVERIFY(!view.isExpanded(folderIndex(view, "Users")));
        QVERIFY(view.isExpanded(folderIndex(view, "Orders")));
        QCOMPARE(view.currentRequestId(), "a");
        view.setRequests(rows, "q");
        QVERIFY(view.isExpanded(folderIndex(view, "Users")));
        QCOMPARE(view.currentRequestId(), "q-a");
    }
    void blankAndLiteralUnclassifiedShareOneFolder() {
        HttpRequestLibrary view;
        QJsonArray rows{request("blank", "Blank", ""),
            request("literal", "Literal", QStringLiteral("未分类")),
            request("spaces", "Whitespace", "   "),
            request("custom", "Custom", "My folder/subfolder"),
            request("custom-space", "Exact custom", " Custom ")};
        view.setRequests(rows, "p");
        QCOMPARE(view.requestCount(), 5);
        QCOMPARE(view.model()->rowCount(), 3);
        const auto unclassified = folderIndex(view, "");
        QCOMPARE(view.model()->rowCount(unclassified), 3);
        QVERIFY(unclassified.data().toString().startsWith(QStringLiteral("未分类")));
        QVERIFY(folderIndex(view, "My folder/subfolder").isValid());
        QVERIFY(folderIndex(view, " Custom ").isValid());
        view.setFolderFilter(QStringLiteral("未分类"));
        QCOMPARE(view.requestCount(), 3);
        QCOMPARE(view.model()->rowCount(), 1);
        view.setFolderFilter("");
        QCOMPARE(view.requestCount(), 3);
        view.setFolderFilter("My folder/subfolder");
        QCOMPARE(view.requestCount(), 1);
        QCOMPARE(leafIndex(view, "custom").data(HttpRequestLibrary::RequestIdRole).toString(), "custom");
        view.setFolderFilter("*");
        view.setSearch(QStringLiteral("未分类"));
        QCOMPARE(view.requestCount(), 3);
    }
    void malformedRowsAndSelectionDeletion() {
        HttpRequestLibrary view;
        auto rows = sample();
        rows.append(rows.first()); // Stable identity cannot create a second leaf.
        auto noId = request("", "Missing ID", "Users");
        rows.append(noId);
        rows.append(QJsonValue("not-an-object"));
        auto legacy = request("legacy", "Legacy", "Users");
        legacy.remove("projectId");
        rows.append(legacy);
        view.setRequests(rows, "p");
        QCOMPARE(view.requestCount(), 5);
        view.setCurrentRequestId("a");
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        view.setSearch("no-match");
        view.setRequests(QJsonArray{request("b", "Retained", "Users")}, "p");
        QVERIFY(view.currentRequestId().isEmpty());
        view.setSearch("");
        view.setCurrentRequestId("nonexistent");
        QVERIFY(view.currentRequestId().isEmpty());
        QCOMPARE(activated.count(), 0);
    }
    void logicalGeometryThemeAndAccessibility() {
        HttpRequestLibrary view;
        view.setRequests(sample(), "p");
        view.setCurrentRequestId("a");
        show(view);
        QVERIFY(QFontInfo(view.font()).pixelSize() >= 11);
        QVERIFY(view.uniformRowHeights());
        QVERIFY(!view.accessibleName().isEmpty());
        auto *accessible = QAccessible::queryAccessibleInterface(&view);
        QVERIFY(accessible);
        QVERIFY(!accessible->text(QAccessible::Name).isEmpty());
        const auto leaf = leafIndex(view, "a");
        QVERIFY(leaf.data(Qt::AccessibleTextRole).toString().contains("Read users"));
        QVERIFY(leaf.data(Qt::AccessibleDescriptionRole).toString().contains("/users/{id}"));
        QVERIFY(view.visualRect(leaf).height() >= 40);
        QVERIFY(view.selectionModel()->isSelected(leaf));
        for (bool dark : {true, false}) {
            view.setDarkTheme(dark);
            const auto image = view.grab().toImage();
            QVERIFY(!image.isNull());
            QVERIFY(image.width() > 0);
            QCOMPARE(view.currentRequestId(), "a");
        }
    }
    void themeRendersThroughParentStylesheet_data() {
        QTest::addColumn<QString>("styleName");
        QTest::newRow("platform-native") << QString();
        QTest::newRow("fusion") << QStringLiteral("Fusion");
    }
    void themeRendersThroughParentStylesheet() {
        QFETCH(QString, styleName);
        QWidget parent;
        parent.setFocusPolicy(Qt::StrongFocus);
        parent.resize(340, 440);
        HttpRequestLibrary view(&parent);
        if (!styleName.isEmpty()) {
            auto *style = QStyleFactory::create(styleName);
            QVERIFY(style);
            style->setParent(&view);
            view.setStyle(style);
        }
        view.setGeometry(10, 10, 320, 420);
        view.setRequests(sample(), "p");
        view.expandAll();
        view.setCurrentRequestId("a");
        QSignalSpy activated(&view, &HttpRequestLibrary::requestActivated);
        parent.show();
        parent.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&parent));
        // MainWindow styles QWidget text globally and list/table backgrounds,
        // leaving the native tree/viewport without a background declaration.
        auto parentCss = [](bool dark) {
            return QStringLiteral(
                "QWidget {color:%1;font-size:16px;} "
                "QListWidget, QTableView {background:%2;border:0;"
                "selection-background-color:%3;selection-color:%1;}")
                .arg(dark ? "#e5edee" : "#213336",
                     dark ? "#171c1f" : "#ffffff",
                     dark ? "#21352f" : "#e3f1eb");
        };
        for (bool dark : {true, false, true}) {
            // Match MainWindow::applyTheme: inherited CSS first, then the
            // component's theme setter, including repeated dark/light toggles.
            parent.setStyleSheet(parentCss(dark));
            view.setDarkTheme(dark);
            for (bool focused : {true, false}) {
                if (focused)
                    view.setFocus();
                else
                    parent.setFocus();
                QCoreApplication::processEvents();
                QCOMPARE(view.hasFocus(), focused);
                auto image = view.viewport()->grab().toImage();
                QVERIFY(!image.isNull());
                // Normalize DPR so row rectangles always use logical pixels.
                image = image.scaled(view.viewport()->size());
                const QColor background = image.pixelColor(image.width() / 2,
                                                            image.height() - 12);
                QVERIFY2(dark ? qGray(background.rgb()) < 55
                              : qGray(background.rgb()) > 235,
                         qPrintable(QString("viewport background: %1, dark=%2, style=%3")
                             .arg(background.name()).arg(dark).arg(styleName)));
                auto inkPixels = [&](const QRect &rect, int lightThreshold = 120) {
                    int count = 0;
                    const QRect bounds = rect.intersected(image.rect());
                    for (int y = bounds.top(); y <= bounds.bottom(); ++y)
                        for (int x = bounds.left(); x <= bounds.right(); ++x) {
                            const int gray = qGray(image.pixel(x, y));
                            if (dark ? gray > 140 : gray < lightThreshold)
                                ++count;
                        }
                    return count;
                };
                const auto folder = folderIndex(view, "Users");
                const auto folderRect = view.visualRect(folder);
                QVERIFY2(inkPixels(folderRect.adjusted(4, 6, -80, -6)) > 20,
                         "Unselected folder text must contrast with the background");
                const QRect branch(folderRect.left() - view.indentation(), folderRect.top(),
                                   view.indentation(), folderRect.height());
                // Fusion blends the branch ink with the background; its
                // visible gray arrow is lighter than the solid label text.
                QVERIFY2(inkPixels(branch, 140) > 4, "Native branch arrow must remain visible");
                const auto unselected = view.visualRect(leafIndex(view, "b"));
                QVERIFY2(inkPixels(unselected.adjusted(90, 6, -12, -6)) > 20,
                         "Unselected request name must remain readable");
                const auto selected = view.visualRect(leafIndex(view, "a"));
                const QColor selection = image.pixelColor(selected.right() - 12,
                                                           selected.center().y());
                QVERIFY2(dark ? qGray(selection.rgb()) >= qGray(background.rgb()) + 10
                              : qGray(selection.rgb()) <= qGray(background.rgb()) - 8,
                         "Selection fill must visibly differ from the viewport");
                QVERIFY2(dark ? qGray(selection.rgb()) < 100
                              : qGray(selection.rgb()) > 190,
                         qPrintable(QString("selection fill: %1").arg(selection.name())));
                QVERIFY2(inkPixels(selected.adjusted(90, 6, -12, -6)) > 20,
                         "Selected request name must remain readable with and without focus");
                QCOMPARE(view.currentRequestId(), "a");
                QVERIFY(view.selectionModel()->isSelected(leafIndex(view, "a")));
            }
        }
        QCOMPARE(activated.count(), 0);
    }
    void boundedRows_data() {
        QTest::addColumn<int>("count");
        QTest::newRow("512-request-library") << 512;
        QTest::newRow("2000-operation-directory") << 2000;
    }
    void boundedRows() {
        QFETCH(int, count);
        QJsonArray rows;
        for (int i = 0; i < count; ++i)
            rows.append(request(QString::number(i), QString("Request %1").arg(i),
                QString("Category %1").arg(i % 20), i % 2 ? "POST" : "GET",
                QString("/requests/%1").arg(i)));
        HttpRequestLibrary view;
        show(view);
        const auto initialWidgets = view.findChildren<QWidget *>().size();
        QElapsedTimer timer;
        timer.start();
        view.setRequests(rows, "p");
        const auto populateMs = timer.elapsed();
        QCOMPARE(view.requestCount(), count);
        QVERIFY2(populateMs < 1200, qPrintable(QString("populate: %1 ms").arg(populateMs)));
        timer.restart();
        view.setSearch("POST");
        QCoreApplication::processEvents();
        const auto searchMs = timer.elapsed();
        QCOMPARE(view.requestCount(), count / 2);
        QVERIFY2(searchMs < 1200, qPrintable(QString("search: %1 ms").arg(searchMs)));
        timer.restart();
        view.setSearch("");
        view.setCurrentRequestId(QString::number(count - 1));
        view.setRequests(rows, "p");
        QCoreApplication::processEvents();
        const auto rebuildMs = timer.elapsed();
        QVERIFY2(rebuildMs < 1200, qPrintable(QString("restore/rebuild: %1 ms").arg(rebuildMs)));
        QCOMPARE(view.requestCount(), count);
        QCOMPARE(view.currentRequestId(), QString::number(count - 1));
        QCOMPARE(view.findChildren<QWidget *>().size(), initialWidgets);
        QVERIFY(initialWidgets < 20);
        // A queued heartbeat must be serviced after the bounded directory work.
        bool heartbeat = false;
        QTimer::singleShot(0, &view, [&] { heartbeat = true; });
        QTRY_VERIFY_WITH_TIMEOUT(heartbeat, 1200);
        qInfo("%d rows: populate %lld ms, search %lld ms, restore/rebuild %lld ms",
              count, populateMs, searchMs, rebuildMs);
    }
};

int main(int argc, char **argv) {
    if (qEnvironmentVariable("QT_QPA_PLATFORM") == QStringLiteral("offscreen") &&
        qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR")) {
        qputenv("QT_QPA_FONTDIR",
                (qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts").toUtf8());
    }
    QApplication app(argc, argv);
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        const auto fontDir = qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts/";
        for (const auto *file : {"segoeui.ttf", "consola.ttf", "msyh.ttc"})
            QFontDatabase::addApplicationFont(fontDir + QString::fromLatin1(file));
    }
    HttpRequestLibraryTest tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "test_http_request_library.moc"
