#include "portbridge/session_controller.hpp"
#include "ui/backend_api_discovery.hpp"
#include "ui/backend_api_external_refs.hpp"
#include "ui/backend_api_import_dialog.hpp"
#include "ui/backend_api_merge.hpp"
#include "ui/backend_api_merge_dialog.hpp"
#include "ui/http_documentation_view.hpp"
#include "ui/http_project_panel.hpp"
#include "ui/http_project_store.hpp"
#include "ui/http_request_library.hpp"
#include "ui/http_request_resolver.hpp"
#include "ui/http_template_preview.hpp"
#include "ui/main_window.hpp"
#include "ui/oauth_flow.hpp"
#include "ui/openapi_document.hpp"
#include "ui/openapi_yaml.hpp"
#include "ui/protocol_debug_page.hpp"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGroupBox>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QtTest>
#include <algorithm>
using namespace portbridge;
#ifndef Q_MOC_RUN
namespace {
template <class T> T *get(QObject &root, const char *id) {
  auto *w = root.findChild<T *>(id);
  if (!w)
    qFatal("Missing %s", id);
  return w;
}
QJsonObject definition() {
  QFile fixture(QStringLiteral(PORTBRIDGE_TEST_SOURCE_DIR
                               "/tests/fixtures/backend-api-openapi31.json"));
  if (!fixture.open(QIODevice::ReadOnly))
    qFatal("Fixture unreadable");
  return QJsonDocument::fromJson(fixture.readAll()).object();
}
struct Server {
  QTcpServer server;
  QStringList targets;
  QList<QByteArray> headers;
  QByteArray document = QJsonDocument(definition()).toJson();
  int code = 200;
  bool hold = false;
  Server() {
    QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
      while (server.hasPendingConnections()) {
        auto *socket = server.nextPendingConnection();
        auto input = std::make_shared<QByteArray>();
        QObject::connect(socket, &QTcpSocket::disconnected, socket,
                         &QObject::deleteLater);
        QObject::connect(
            socket, &QTcpSocket::readyRead, socket, [this, socket, input] {
              *input += socket->readAll();
              if (!input->contains("\r\n\r\n"))
                return;
              const auto request = input->split('\n').first().split(' ');
              if (request.size() < 2)
                return;
              const auto target = QString::fromLatin1(request[1]);
              targets << target;
              headers << *input;
              QObject::disconnect(socket, &QTcpSocket::readyRead, nullptr,
                                  nullptr);
              if (hold)
                return;
              QByteArray body;
              if (target.endsWith("swagger-config"))
                body = QJsonDocument(
                           QJsonObject{
                               {"urls", QJsonArray{QJsonObject{
                                            {"name", "users"},
                                            {"url", "/v3/api-docs/users"}}}}})
                           .toJson();
              else if (target.startsWith("/app/users/"))
                body = "{\"ok\":true}";
              else
                body = document;
              const QByteArray response =
                  "HTTP/1.1 " + QByteArray::number(code) +
                  " Response\r\nContent-Type: application/json\r\nConnection: "
                  "close\r\nContent-Length: " +
                  QByteArray::number(body.size()) + "\r\n\r\n" + body;
              socket->write(response);
              socket->disconnectFromHost();
            });
      }
    });
    if (!server.listen(QHostAddress::LocalHost, 0))
      qFatal("Local fixture cannot listen");
  }
  QString base() const {
    return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
  }
};
int operation(const openapi::Document &d, const QString &method) {
  for (int i = 0; i < d.operations.size(); ++i)
    if (d.operations[i].method == method && d.operations[i].importable)
      return i;
  return -1;
}
QJsonObject projectDoc(const openapi::Document &d, int i, const QString &base) {
  QString error;
  openapi::ImportOptions o;
  o.projectName = d.title;
  o.baseUrl = base;
  return openapi::project(d, QSet<int>{i}, o, &error);
}
QJsonObject context(HttpProjectStore *s) {
  return {{"projectId", s->projectId()},
          {"environmentId", s->environmentId()},
          {"revision", double(s->revision())}};
}
} // namespace
#endif
class BackendApiTest final : public QObject {
  Q_OBJECT
  QTemporaryDir settingsDirectory;
private slots:
#ifdef Q_MOC_RUN
  void workbenchDocumentationHierarchyIsReadOnlyAndLazy();
  void workbenchMergePoliciesCollapseAndRefreshCurrentRow();
  void workbenchFileSourceWaitsForExplicitRead();
  void workbenchDocumentationFormExamplesRequireUsableText();
  void apiKeyIdentifiersSurviveImportAndPersistence();
  void workbenchRejectedLeafRestoresSelection();
  void workbenchFileExamplesPreserveUploadSelection();
  void workbenchSelectedFailureCancelAndOmittedStatus();
  void workbenchMainWindowShortcutRouting();
  void workbenchNavigationDraftAndHistory();
  void workbenchNativeScreenshots();
  void importedFoldersAndGroupedLibrary();
  void legacyCategoriesRepairIsAtomic();
  void updateSnapshotReportsRetentionAccurately();
  void directUpdatePreservesExecutionAndToken();
  void fileUpdateWithNoRemainingOperations();
  void largeDefinitionResponsiveImport();
  void plainImportValidationRemainsAtomic();
  void asynchronousImportCancellationAndContext();
  void documentationTabsRenderOnDemand();
#else
#include "test_backend_api_workbench_dialogs.hpp"
#include "test_backend_api_responsive.hpp"
#include "test_backend_api_updates.hpp"
#endif
  void initTestCase() {
    QCoreApplication::setOrganizationName("PortBridgeBackendApiTests");
    QCoreApplication::setApplicationName("BackendApi");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                       settingsDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
  }
  void init() {
    QSettings settings;
    settings.clear();
    settings.setValue("storage/directory",
                      settingsDirectory.filePath("storage"));
  }
  void versionsReferencesAndSecretExamples() {
    const auto d = openapi::parse(QJsonDocument(definition()).toJson(),
                                  "http://localhost:8080/v3/api-docs");
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.operations.size(), 3);
    for (const auto &candidate : d.operations)
      if (candidate.path == "/upload") {
        QVERIFY(candidate.importable);
        QVERIFY(candidate.form.first().toObject().value("kind").toString() ==
                "file");
      }
    const int get = operation(d, "GET"), post = operation(d, "POST");
    QVERIFY(get >= 0 && post >= 0);
    QVERIFY(d.operations[0].importable || d.operations[1].importable ||
            d.operations[2].importable);
    QCOMPARE(d.operations[get]
                 .pathParameters.first()
                 .toObject()
                 .value("value")
                 .toString(),
             QString());
    QVERIFY(!QJsonDocument(d.operations[get].documentation)
                 .toJson()
                 .contains("PRIVATE_RESPONSE_TOKEN"));
    QVERIFY(!QJsonDocument(d.operations[post].documentation)
                 .toJson()
                 .contains("PRIVATE_DOC_VALUE"));
    const auto body =
        QJsonDocument::fromJson(d.operations[post].body.toUtf8()).object();
    QVERIFY(!body.contains("id"));
    QVERIFY(!body.value("access_token").toString().contains("PRIVATE"));
    auto bad = definition();
    bad["openapi"] = "3.2.0";
    QVERIFY(openapi::parse(QJsonDocument(bad).toJson()).error.isEmpty());
    QVERIFY(!openapi::parse("openapi: 3.1.0").error.isEmpty());
    QVERIFY(!openapi::parse(QByteArray(openapi::DocumentLimit + 1, ' '))
                 .error.isEmpty());
    auto external = definition();
    auto paths = external["paths"].toObject();
    paths["/x"] = QJsonObject{
        {"get",
         QJsonObject{{"parameters",
                      QJsonArray{QJsonObject{
                          {"$ref", "https://example.test/parameter.json"}}}},
                     {"responses", QJsonObject{}}}}};
    external["paths"] = paths;
    const auto ext = openapi::parse(QJsonDocument(external).toJson());
    QVERIFY(ext.error.isEmpty());
    QVERIFY(!ext.operations.last().importable);
  }
  void swaggerAndServersAndOverrides() {
    const auto bytes = QByteArray(
        "{\"swagger\":\"2.0\",\"info\":{\"title\":\"legacy\",\"version\":\"1\"}"
        ",\"host\":\"localhost:8000\",\"basePath\":\"/"
        "api\",\"schemes\":[\"http\"],\"paths\":{\"/"
        "x\":{\"parameters\":[{\"in\":\"query\",\"name\":\"q\",\"type\":"
        "\"string\",\"required\":false}],\"get\":{\"parameters\":[{\"in\":"
        "\"query\",\"name\":\"q\",\"type\":\"integer\",\"required\":true,"
        "\"default\":7}],\"responses\":{\"200\":{\"description\":\"OK\"}}}}}}");
    auto d = openapi::parse(bytes);
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.operations.size(), 1);
    QCOMPARE(d.operations[0].documentation["parameters"].toArray().size(), 1);
    QString error;
    QCOMPARE(openapi::serverUrl(d.operations[0], {}, 0, {}, &error),
             QString("http://localhost:8000/api"));
    auto o = d.operations[0];
    o.documentation["servers"] =
        QJsonDocument::fromJson(
            "{\"servers\":[{\"url\":\"http://localhost:{port}/"
            "api\",\"variables\":{\"port\":{\"default\":\"8000\",\"enum\":["
            "\"8000\",\"9000\"]}}}]}")
            .object()
            .value("servers")
            .toArray();
    QCOMPARE(openapi::serverUrl(o, {}, 0, {{"port", "9000"}}, &error),
             QString("http://localhost:9000/api"));
    QVERIFY(openapi::serverUrl(o, {}, 0, {{"port", "1234"}}, &error).isEmpty());
    QVERIFY(openapi::serverUrl(o, {}, 1, {}, &error).isEmpty());
    openapi::ImportOptions imports;
    imports.projectName = "plain";
    imports.baseUrl = "http://localhost:8000";
    imports.noFolders = true;
    const auto plain = openapi::project(d, {0}, imports, &error);
    QVERIFY2(!plain.isEmpty(), qPrintable(error));
    QVERIFY(
        plain.value("project").toObject().value("folders").toArray().isEmpty());
    QVERIFY(plain.value("requests")
                .toArray()
                .first()
                .toObject()
                .value("folder")
                .toString()
                .isEmpty());
    o.documentation["servers"] = QJsonArray{QJsonObject{{"url", "/relative"}}};
    o.documentation["source"] = "http://second-service.test:9000/openapi.json";
    QCOMPARE(openapi::serverUrl(o,
                                "http://first-service.test:8000/openapi.json",
                                0, {}, &error),
             QString("http://second-service.test:9000/relative"));
    o.documentation["source"] = "";
    QVERIFY(openapi::serverUrl(o, {}, 0, {}, &error).isEmpty());
  }
  void importRoundtripAndRealSend() {
    Server server;
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("settings.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    const auto d =
        openapi::parse(server.document, server.base() + "/v3/api-docs");
    const auto document =
        projectDoc(d, operation(d, "GET"), server.base() + "/app");
    QString error;
    QVERIFY2(page.importBackendApiProject(document, &error), qPrintable(error));
    QVERIFY(server.targets.isEmpty());
    auto draft = page.exportDraft(&error);
    QVERIFY(draft["documentation"].toObject().contains("responses"));
    QCOMPARE(draft["editor"].toObject()["pathParameters"].toArray().size(), 1);
    page.triggerSend();
    QVERIFY(server.targets.isEmpty());
    QVERIFY(page.requestParameters(&error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("路径参数")));
    get<QTableWidget>(page, "httpPathParametersTable")
        ->item(0, 1)
        ->setText(QStringLiteral("中文/a?+"));
    auto *query = get<QTableWidget>(page, "protocolQuery");
    query->item(0, 2)->setText("a+b c");
    QVERIFY2(page.saveDraft(&error), qPrintable(error));
    auto exported = page.exportHttpProject(&error);
    QVERIFY(exported["requests"].toArray().first().toObject().contains(
        "documentation"));
    const auto resolved = page.requestParameters(&error);
    QVERIFY2(!resolved.isEmpty(), qPrintable(error));
    page.triggerSend();
    QTRY_VERIFY_WITH_TIMEOUT(!server.targets.isEmpty(), 5000);
    QVERIFY(server.targets.last().contains("%2F"));
    QVERIFY(server.targets.last().contains("%3F"));
    QVERIFY(server.targets.last().contains("q=a%2Bb%20c"));
    QTRY_VERIFY(!page.session()->active());
    ProtocolDebugPage restored(ProtocolDebugSession::Mode::Http, &settings);
    const auto saved = restored.projectStore()->requests();
    QVERIFY(saved.first().toObject().value("documentation").isObject());
    QVERIFY2(restored.loadDraft(saved.first().toObject(), &error),
             qPrintable(error));
    QCOMPARE(restored.exportDraft(&error)["editor"]
                 .toObject()["pathParameters"]
                 .toArray()
                 .first()
                 .toObject()
                 .value("value")
                 .toString(),
             QStringLiteral("中文/a?+"));
  }
  void discoveryGroupsCancellationAndContext() {
    Server server;
    ProtocolDebugSession session(ProtocolDebugSession::Mode::Http);
    QJsonObject current{
        {"projectId", "p"}, {"environmentId", "e"}, {"revision", 1}};
    session.setContextValidator([&](const QJsonObject &p) {
      return p.value("httpProjectContext").toObject() == current
                 ? QString()
                 : QString("changed");
    });
    BackendApiDiscovery discovery(&session);
    QSignalSpy finished(&discovery, &BackendApiDiscovery::finished);
    QString error;
    QVERIFY(discovery.start({server.base() + "/v3/api-docs/swagger-config"}, {},
                            current, &error));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QCOMPARE(discovery.groups().size(), 1);
    QCOMPARE(server.targets.size(), 1);
    QVERIFY(session.entries().isEmpty());
    QVERIFY(session.requestSnapshot().isEmpty());
    QVERIFY(discovery.start(
        {discovery.groups().first().toObject()["url"].toString()}, {}, current,
        &error));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 5000);
    QCOMPARE(discovery.document().operations.size(), 3);
    QCOMPARE(server.targets.size(), 2);
    server.hold = true;
    QVERIFY(discovery.start({server.base() + "/v3/api-docs/late"}, {}, current,
                            &error));
    QTRY_COMPARE(server.targets.size(), 3);
    discovery.cancel();
    QVERIFY(!discovery.busy());
    QVERIFY(!session.active());
    QVERIFY(session.requestSnapshot().isEmpty());
    server.hold = false;
    QVERIFY(
        discovery.start({server.base() + "/v3/api-docs"}, {}, current, &error));
    current["revision"] = 2;
    QTRY_VERIFY(!discovery.busy());
    QVERIFY(
        finished.last().first().toString().contains(QStringLiteral("变更")) ||
        finished.last().first().toString().contains("changed"));
  }
  void fileDoesNotCancelOtherCommunication() {
    Server server;
    server.hold = true;
    ProtocolDebugSession session(ProtocolDebugSession::Mode::Http);
    QVERIFY(session.start({{"url", server.base() + "/held"}}));
    QTRY_VERIFY(session.active());
    QTemporaryDir tmp;
    QFile file(tmp.filePath("definition.json"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(server.document);
    file.close();
    BackendApiDiscovery discovery(&session);
    QSignalSpy finished(&discovery, &BackendApiDiscovery::finished);
    QString error;
    QVERIFY(discovery.readFile(file.fileName(), {}, &error));
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY2(finished.last().first().toString().isEmpty(),
             qPrintable(finished.last().first().toString()));
    QVERIFY(session.active());
    session.cancel();
  }
  void externalRefsAndOpenapi32() {
    const QByteArray root =
        R"json({"openapi":"3.2.0","info":{"title":"refs","version":"1"},"paths":{"/users":{"get":{"parameters":[{"$ref":"models.json#/components/parameters/UserId"}],"responses":{"200":{"description":"ok"}}}}}})json";
    const auto external = openapi::ExternalDocuments{
        {"models.json",
         QJsonDocument::fromJson(
             R"json({"components":{"parameters":{"UserId":{"name":"id","in":"query","schema":{"type":"string"},"example":"42"}}}})json")
             .object()}};
    const auto d =
        openapi::parse(root, "http://localhost:8000/openapi.json", external);
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.operations.size(), 1);
    QVERIFY(d.operations.first().importable);
    QCOMPARE(
        d.operations.first().query.first().toObject().value("key").toString(),
        "id");
    const auto missing =
        openapi::parse(root, "http://localhost:8000/openapi.json", {});
    QVERIFY(missing.operations.first().warnings.join('\n').contains(
        "外部引用未读取"));
    QTemporaryDir externalDir;
    QFile externalFile(externalDir.filePath("models.json"));
    QVERIFY(externalFile.open(QIODevice::WriteOnly));
    externalFile.write(
        R"json({"components":{"schemas":{"User":{"type":"object"}}}})json");
    externalFile.close();
    BackendApiExternalRefs refs;
    QSignalSpy refsFinished(&refs, &BackendApiExternalRefs::finished);
    ExternalReferencePolicy policy;
    policy.allowedFileRoots = {externalDir.path()};
    QString refsError;
    QVERIFY(refs.start(
        {"models.json"},
        QUrl::fromLocalFile(externalDir.filePath("root.json")).toString(),
        policy, &refsError));
    QTRY_COMPARE_WITH_TIMEOUT(refsFinished.count(), 1, 3000);
    QVERIFY2(refsFinished.first().first().toString().isEmpty(),
             qPrintable(refsFinished.first().first().toString()));
    QVERIFY(refs.documents().contains("models.json"));
    ExternalReferencePolicy denied;
    denied.allowedFileRoots = {externalDir.filePath("other")};
    QVERIFY(refs.start(
        {"models.json"},
        QUrl::fromLocalFile(externalDir.filePath("root.json")).toString(),
        denied, &refsError));
    QTRY_COMPARE_WITH_TIMEOUT(refsFinished.count(), 2, 3000);
    QVERIFY(refsFinished.last().first().toString().contains(
        QStringLiteral("允许目录")));
    oauth::Flow flow;
    flow.kind = "oauth2";
    flow.authorizationUrl = "https://auth.example.test/authorize";
    flow.tokenUrl = "https://auth.example.test/token";
    const auto pending = oauth::begin(flow, "http://127.0.0.1:49152/callback");
    const auto authorization =
        oauth::authorizationUrl(pending, "client-id", "read");
    QVERIFY(authorization.contains("code_challenge_method=S256"));
    QVERIFY(!authorization.contains(pending.verifier));
    oauth::Token token;
    QVERIFY(
        oauth::validateTokenResponse(
            QJsonObject{{"access_token", "secret"}, {"expires_in", 60}}, &token)
            .isEmpty());
    QVERIFY(oauth::masked(token).value("hasAccessToken").toBool());
  }
  void openapi32AndComplexSerialization() {
    const QByteArray bytes =
        R"json({"openapi":"3.2.0","info":{"title":"复杂参数","version":"1"},"paths":{"/search":{"get":{"parameters":[{"name":"tags","in":"query","style":"pipeDelimited","explode":false,"schema":{"type":"array","items":{"type":"string"}},"example":["a","b"]},{"name":"filter","in":"query","style":"deepObject","explode":true,"schema":{"type":"object","properties":{"name":{"type":"string"}}},"example":{"name":"Alice"}},{"name":"X-Flags","in":"header","schema":{"type":"array","items":{"type":"string"}},"example":["one","two"]}],"responses":{"200":{"description":"ok"}}}}}})json";
    const auto d = openapi::parse(bytes, "http://localhost:8000/openapi.json");
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.version, "3.2.0");
    QVERIFY(d.operations.first().importable);
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("complex.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    QString error;
    QVERIFY(page.importBackendApiProject(
        projectDoc(d, 0, "http://localhost:8000"), &error));
    auto *q = get<QTableWidget>(page, "protocolQuery");
    q->item(0, 0)->setCheckState(Qt::Checked);
    q->item(1, 0)->setCheckState(Qt::Checked);
    q->item(0, 2)->setText("[\"red\",\"blue\"]");
    q->item(1, 2)->setText("{\"name\":\"Ada Lovelace\"}");
    auto *h = get<QTableWidget>(page, "protocolHeaders");
    h->item(0, 0)->setCheckState(Qt::Checked);
    h->item(0, 2)->setText("[\"a\",\"b\"]");
    const auto resolved = page.requestParameters(&error);
    QVERIFY2(!resolved.isEmpty(), qPrintable(error));
    QCOMPARE(resolved.value("url").toString(),
             QString("http://localhost:8000/"
                     "search?tags=red%7Cblue&filter%5Bname%5D=Ada%20Lovelace"));
    QCOMPARE(resolved.value("headers").toObject().value("X-Flags").toString(),
             QString("a,b"));
  }
  void yamlMappingAndLimits() {
    QFile f(QStringLiteral(PORTBRIDGE_TEST_SOURCE_DIR
                           "/tests/fixtures/backend-api-openapi31.yaml"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const auto bytes = f.readAll();
    const auto d = openapi::parse(bytes, "http://localhost:8000/openapi.yaml");
    QVERIFY2(d.error.isEmpty(), qPrintable(d.error));
    QCOMPARE(d.operations.size(), 2);
    QString error;
    const auto root = openapi::structuredDocument(bytes, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto get = root.value("paths")
                         .toObject()
                         .value("/users/{id}")
                         .toObject()
                         .value("get")
                         .toObject();
    QVERIFY(get.value("parameters")
                .toArray()
                .first()
                .toObject()
                .value("required")
                .toBool());
    QCOMPARE(get.value("parameters")
                 .toArray()
                 .last()
                 .toObject()
                 .value("example")
                 .toString(),
             "007");
    QVERIFY(!QJsonDocument(d.operations[0].documentation)
                 .toJson()
                 .contains("PRIVATE_YAML_TOKEN"));
    for (const QByteArray input :
         {QByteArray("a: 1\na: 2\n"), QByteArray("a: &a {}\nb: *a\n"),
          QByteArray("a: {<<: {b: 1}}\n"), QByteArray("a: !private abc\n"),
          QByteArray("a: 1\n---\nb: 2\n"), QByteArray("a: .nan\n"),
          QByteArray("a: !!int abc\n")}) {
      QVERIFY(openapi::structuredDocument(input, &error).isEmpty());
      QVERIFY2(!error.isEmpty(), input.constData());
    }
    QByteArray deep;
    for (int i = 0; i < 40; ++i)
      deep += QByteArray(i * 2, ' ') + "a:\n";
    QVERIFY(openapi::structuredDocument(deep, &error).isEmpty());
    QVERIFY(error.contains("32"));
    QVERIFY(openapi::structuredDocument(
                QByteArray("a: '") + QByteArray(1, char(0xff)) + "'\n", &error)
                .isEmpty());
  }
  void yamlFetchImportAndRealSend() {
    Server server;
    QFile f(QStringLiteral(PORTBRIDGE_TEST_SOURCE_DIR
                           "/tests/fixtures/backend-api-openapi31.yaml"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    server.document = f.readAll();
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("yaml-http.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    BackendApiDiscovery discovery(page.backendApiSession());
    QSignalSpy done(&discovery, &BackendApiDiscovery::finished);
    QString error;
    QVERIFY(discovery.start({server.base() + "/openapi.yaml"}, {},
                            context(page.projectStore()), &error));
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 3000);
    QVERIFY2(done.first().first().toString().isEmpty(),
             qPrintable(done.first().first().toString()));
    const auto d = discovery.document();
    QVERIFY(page.importBackendApiProject(
        projectDoc(d, operation(d, "GET"), server.base() + "/app"), &error));
    QCOMPARE(server.targets.size(), 1);
    get<QTableWidget>(page, "httpPathParametersTable")
        ->item(0, 1)
        ->setText("42");
    page.triggerSend();
    QTRY_VERIFY_WITH_TIMEOUT(!page.session()->active(), 3000);
    QCOMPARE(server.targets.size(), 2);
    QCOMPARE(server.targets.last(), "/app/users/42");
    QCOMPARE(page.session()->latestResponse().value("status").toInt(), 200);
  }
  void mergePreservesLocalExecutionAndRuntime() {
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("merge.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    const QString source = "http://localhost:8000/openapi.json";
    auto d = openapi::parse(QJsonDocument(definition()).toJson(), source);
    QString error;
    QVERIFY(page.importBackendApiProject(
        projectDoc(d, operation(d, "GET"), "http://localhost:8000/app"),
        &error));
    auto *store = page.projectStore();
    auto rows = store->requests();
    auto local = rows.first().toObject();
    local["name"] = "My local name";
    local["folder"] = "Local";
    auto edit = local.value("editor").toObject();
    edit["bodyKind"] = 1;
    edit["body"] = "local Body";
    edit["authKind"] = 1;
    edit["token"] = "{{access_token}}";
    auto paths = edit.value("pathParameters").toArray();
    auto p = paths.first().toObject();
    p["value"] = "123";
    paths[0] = p;
    edit["pathParameters"] = paths;
    local["editor"] = edit;
    rows[0] = local;
    QVERIFY(store->addFolder("Local", &error));
    QVERIFY(store->setRequests(rows, &error));
    QVERIFY(
        store->extract({{"status", 200},
                        {"body", QJsonObject{{"token", "runtime-preserved"}}}},
                       QJsonArray{QJsonObject{{"source", "json"},
                                              {"path", "$.token"},
                                              {"variable", "access_token"},
                                              {"secret", true}}},
                       store->projectId(), store->environmentId(), &error));
    const auto runtime = store->runtimeVariables(), project = store->project();
    const auto savedLocal = store->requests().first().toObject();
    auto definition2 = definition();
    auto allpaths = definition2.value("paths").toObject();
    auto user = allpaths.value("/users/{id}").toObject();
    auto definitions = user.value("parameters").toArray();
    auto pathDefinition = definitions.first().toObject();
    pathDefinition["example"] = "new-document-example";
    definitions[0] = pathDefinition;
    user["parameters"] = definitions;
    auto operationGet = user.value("get").toObject();
    operationGet["summary"] = "Updated documentation";
    user["get"] = operationGet;
    allpaths["/users/{id}"] = user;
    definition2["paths"] = allpaths;
    const auto fresh =
        openapi::parse(QJsonDocument(definition2).toJson(), source);
    openapi::ImportOptions o;
    o.projectName = "incoming";
    o.baseUrl = "http://localhost:8000/app";
    const auto incoming = openapi::project(
        fresh, {operation(fresh, "GET"), operation(fresh, "POST")}, o, &error);
    QVERIFY2(!incoming.isEmpty(), qPrintable(error));
    const auto plan =
        openapi::mergePlan(store->requests(), store->projectId(), incoming);
    QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
    QCOMPARE(plan.updated, 1);
    QCOMPARE(plan.added, 1);
    const auto revision = store->revision();
    QVERIFY(store->mergeBackendApi(incoming, store->projectId(),
                                   store->environmentId(), revision, &error));
    auto updated = store->requests().first().toObject();
    QCOMPARE(updated.value("id"), savedLocal.value("id"));
    QCOMPARE(
        updated.value("documentation").toObject().value("summary").toString(),
        "Updated documentation");
    updated.remove("documentation");
    auto before = savedLocal;
    before.remove("documentation");
    QCOMPARE(updated, before);
    QCOMPARE(store->runtimeVariables(), runtime);
    QCOMPARE(
        store->environment().value("id"),
        project.value("environments").toArray().first().toObject().value("id"));
    const auto second =
        openapi::mergePlan(store->requests(), store->projectId(), incoming);
    QCOMPARE(second.added, 0);
    QCOMPARE(second.updated, 0);
    QCOMPARE(second.unchanged, 2);
    const auto all = store->requests();
    QVERIFY(!store->mergeBackendApi(incoming, store->projectId(),
                                    store->environmentId(), revision, &error));
    QCOMPARE(store->requests(), all);
    auto duplicates = all;
    auto duplicate = all.first().toObject();
    duplicate["id"] = "duplicate-local";
    duplicates.append(duplicate);
    QVERIFY(!openapi::mergePlan(duplicates, store->projectId(), incoming)
                 .error.isEmpty());
    const auto onlyPost =
        projectDoc(fresh, operation(fresh, "POST"), o.baseUrl);
    const auto retain = openapi::mergePlan(all, store->projectId(), onlyPost);
    QCOMPARE(retain.retained, 1);
    QCOMPARE(retain.requests.size(), all.size());
    QVERIFY(page.loadDraft(store->requests().first().toObject(), &error));
    QCOMPARE(
        get<QTableWidget>(page, "httpPathParametersTable")->item(0, 1)->text(),
        QString("123"));
    QTimer::singleShot(0, [] {
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *box = qobject_cast<QMessageBox *>(w))
          if (box->objectName() == "httpDocumentExampleConfirmation")
            for (auto *button : box->buttons())
              if (button->text() == QStringLiteral("替换当前值")) {
                button->click();
                return;
              }
    });
    get<QPushButton>(page, "httpApplyDocumentExample")->click();
    QCOMPARE(
        get<QTableWidget>(page, "httpPathParametersTable")->item(0, 1)->text(),
        QString("new-document-example"));
    const auto stored = store->requests();
    for (int i = store->project().value("folders").toArray().size(); i < 128;
         ++i)
      QVERIFY(store->addFolder(QString("reserved-%1").arg(i), &error));
    auto overBudget = onlyPost;
    auto extra = overBudget.value("requests").toArray();
    auto newRequest = extra.first().toObject();
    auto metadata = newRequest.value("documentation").toObject();
    metadata["path"] = "/new-overflow";
    newRequest["documentation"] = metadata;
    newRequest["folder"] = "overflow";
    extra[0] = newRequest;
    overBudget["requests"] = extra;
    QVERIFY(!store->mergeBackendApi(overBudget, store->projectId(),
                                    store->environmentId(), store->revision(),
                                    &error));
    QCOMPARE(store->requests(), stored);
    HttpProjectStore again(&settings);
    QCOMPARE(again.requests(), store->requests());
  }
  void mergeConfirmationCancelAndContextFence() {
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("confirm.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    const auto d = openapi::parse(QJsonDocument(definition()).toJson(),
                                  "http://localhost:8000/openapi.json");
    QString error;
    const auto incoming =
        projectDoc(d, operation(d, "GET"), "http://localhost:8000/app");
    QVERIFY(page.importBackendApiProject(incoming, &error));
    auto *store = page.projectStore();
    const auto before = store->requests();
    QTimer::singleShot(0, [&] {
      for (auto *w : QApplication::topLevelWidgets())
        if (w->objectName() == "backendApiMergeDialog")
          get<QPushButton>(*w, "backendApiMergeCancel")->click();
    });
    QVERIFY(!confirmBackendApiMerge(&page, store, incoming, &error));
    QCOMPARE(store->requests(), before);
    QTimer::singleShot(0, [&] {
      store->renameProject("changed during confirmation");
      for (auto *w : QApplication::topLevelWidgets())
        if (w->objectName() == "backendApiMergeDialog")
          get<QPushButton>(*w, "backendApiMergeApply")->click();
    });
    QVERIFY(!confirmBackendApiMerge(&page, store, incoming, &error));
    QVERIFY(error.contains(QStringLiteral("变化")));
    QCOMPARE(store->requests(), before);
  }
  void requiredRequestBodyChecks() {
    auto def = definition();
    auto components = def.value("components").toObject();
    auto schemas = components.value("schemas").toObject();
    auto user = schemas.value("User").toObject();
    user["required"] = QJsonArray{"id", "name"};
    schemas["User"] = user;
    components["schemas"] = schemas;
    def["components"] = components;
    const auto doc = openapi::parse(QJsonDocument(def).toJson());
    QVERIFY(doc.error.isEmpty());
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("bodies.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    QString error;
    int create = -1;
    for (int i = 0; i < doc.operations.size(); ++i)
      if (doc.operations[i].method == "POST" &&
          doc.operations[i].path == "/users")
        create = i;
    QVERIFY(create >= 0);
    QVERIFY(page.importBackendApiProject(
        projectDoc(doc, create, "http://127.0.0.1:1"), &error));
    get<QPlainTextEdit>(page, "protocolRequestBody")->setPlainText("{}");
    QVERIFY(page.requestParameters(&error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("name")));
    get<QPlainTextEdit>(page, "protocolRequestBody")
        ->setPlainText("{\"name\":\"Alice\"}");
    QVERIFY2(!page.requestParameters(&error).isEmpty(), qPrintable(error));
    QVERIFY(page.session()->entries().isEmpty());
    get<QComboBox>(page, "protocolBodyKind")->setCurrentIndex(0);
    QVERIFY(page.requestParameters(&error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("请求体")));
  }
  void recoverableFetchFailures() {
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("errors.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    Server server;
    BackendApiDiscovery discovery(page.backendApiSession());
    QSignalSpy done(&discovery, &BackendApiDiscovery::finished);
    QString error;
    const auto url = server.base() + "/definition";
    for (int code : {401, 403, 404, 503}) {
      server.code = code;
      done.clear();
      QVERIFY(discovery.start({url}, {}, context(page.projectStore()), &error));
      QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 3000);
      QVERIFY2(done.first().first().toString().contains(QString::number(code)),
               qPrintable(done.first().first().toString()));
      QVERIFY(!discovery.busy());
      QVERIFY(page.backendApiSession()->requestSnapshot().isEmpty());
      QVERIFY(page.backendApiSession()->entries().isEmpty());
    }
    server.code = 200;
    for (const QByteArray body :
         {QByteArray("<html>Swagger UI</html>"), QByteArray("not json"),
          QByteArray("{\"openapi\":\"3.2.0\",\"paths\":{}}")}) {
      server.document = body;
      done.clear();
      QVERIFY(discovery.start({url}, {}, context(page.projectStore()), &error));
      QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 3000);
      QVERIFY(!done.first().first().toString().isEmpty());
      QVERIFY(discovery.document().operations.isEmpty());
    }
    server.document = QJsonDocument(definition()).toJson();
    done.clear();
    QVERIFY(discovery.start({url}, {}, context(page.projectStore()), &error));
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 3000);
    QVERIFY(done.first().first().toString().isEmpty());
    QCOMPARE(discovery.document().operations.size(), 3);
    const int count = server.targets.size();
    QStringList excessive;
    for (int i = 0; i < 13; ++i)
      excessive << url;
    QVERIFY(
        !discovery.start(excessive, {}, context(page.projectStore()), &error));
    QCOMPARE(server.targets.size(), count);
    QVERIFY(
        !openapi::parse(QByteArray(8 * 1024 * 1024 + 1, ' ')).error.isEmpty());
  }
  void credentialOriginIsolation() {
    Server first, second;
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("origins.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    BackendApiImportDialog dialog(
        page.backendApiSession(), [&] { return context(page.projectStore()); },
        [] { return 512; }, {}, true);
    dialog.show();
    get<QLineEdit>(dialog, "backendApiDocumentUrl")
        ->setText(first.base() + "/definition");
    get<QGroupBox>(dialog, "backendApiAccessSettings")->setChecked(true);
    get<QComboBox>(dialog, "backendApiAuthentication")->setCurrentIndex(1);
    get<QLineEdit>(dialog, "backendApiToken")
        ->setText("document-only-test-token");
    get<QPushButton>(dialog, "backendApiFetch")->click();
    QTRY_COMPARE_WITH_TIMEOUT(
        get<QStackedWidget>(dialog, "backendApiSteps")->currentIndex(), 1,
        3000);
    QCOMPARE(first.headers.size(), 1);
    QVERIFY(first.headers.first().contains(
        "Authorization: Bearer document-only-test-token"));
    get<QPushButton>(dialog, "backendApiBack")->click();
    get<QLineEdit>(dialog, "backendApiDocumentUrl")
        ->setText(second.base() + "/definition");
    get<QPushButton>(dialog, "backendApiFetch")->click();
    QVERIFY(get<QLineEdit>(dialog, "backendApiToken")->text().isEmpty());
    QCOMPARE(second.targets.size(), 0);
    get<QPushButton>(dialog, "backendApiFetch")->click();
    QTRY_COMPARE_WITH_TIMEOUT(second.targets.size(), 1, 3000);
    QVERIFY(!second.headers.first().contains("Authorization:"));
    QTRY_VERIFY_WITH_TIMEOUT(!page.backendApiSession()->active(), 3000);
  }
  void realActivityOwnershipGuards() {
    Server server;
    server.hold = true;
    SessionController controller;
    MainWindow window(&controller);
    auto *page = get<ProtocolDebugPage>(window, "httpDebugPage");
    QVERIFY(page->session()->start({{"url", server.base() + "/held"}}));
    const auto epoch = page->session()->epoch();
    auto keep = [] {
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *m = qobject_cast<QMessageBox *>(w)) {
          if (m->objectName() == "manualProtocolResourceConfirmation") {
            m->defaultButton()->click();
            return;
          }
        }
    };
    QTimer::singleShot(0, keep);
    BackendApiDiscovery discovery(page->backendApiSession());
    QString error;
    QVERIFY(!discovery.start({server.base() + "/v3/api-docs"}, {},
                             context(page->projectStore()), &error));
    QVERIFY(page->session()->active());
    QCOMPARE(page->session()->epoch(), epoch);
    QVERIFY(!page->backendApiSession()->active());
    page->session()->cancel();
    QVERIFY(discovery.start({server.base() + "/v3/api-docs"}, {},
                            context(page->projectStore()), &error));
    QTimer::singleShot(0, keep);
    QVERIFY(!page->session()->start({{"url", server.base() + "/business"}},
                                    &error));
    QVERIFY(discovery.busy());
    QVERIFY(page->backendApiSession()->active());
    discovery.cancel();
    QVERIFY(!page->backendApiSession()->active());
  }
  void realFrameworkAcceptance() {
    const auto address = qEnvironmentVariable("PORTBRIDGE_FRAMEWORK_BASE_URL");
    if (address.isEmpty())
      QSKIP("External framework URL not configured");
    QTemporaryDir tmp;
    QSettings settings(tmp.filePath("framework.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    BackendApiDiscovery discovery(page.backendApiSession());
    QSignalSpy done(&discovery, &BackendApiDiscovery::finished);
    QString error;
    const auto path = qEnvironmentVariable("PORTBRIDGE_FRAMEWORK_DOCUMENT_PATH",
                                           "/openapi.json");
    QVERIFY2(discovery.start({address + path}, {}, context(page.projectStore()),
                             &error),
             qPrintable(error));
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
    QVERIFY2(done.first().first().toString().isEmpty(),
             qPrintable(done.first().first().toString()));
    if (!discovery.groups().isEmpty()) {
      QVERIFY(discovery.document().operations.isEmpty());
      const auto groupUrl =
          discovery.groups().first().toObject().value("url").toString();
      done.clear();
      QVERIFY2(
          discovery.start({groupUrl}, {}, context(page.projectStore()), &error),
          qPrintable(error));
      QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
      QVERIFY2(done.first().first().toString().isEmpty(),
               qPrintable(done.first().first().toString()));
    }
    const auto &doc = discovery.document();
    QVERIFY(!doc.operations.isEmpty());
    int chosen = -1;
    for (int i = 0; i < doc.operations.size(); ++i)
      if (doc.operations[i].path == "/api/users/{id}" &&
          doc.operations[i].method == "GET")
        chosen = i;
    QVERIFY(chosen >= 0);
    QVERIFY2(doc.operations[chosen].importable,
             qPrintable(doc.operations[chosen].warnings.join('\n')));
    QVERIFY2(
        page.importBackendApiProject(projectDoc(doc, chosen, address), &error),
        qPrintable(error));
    get<QTableWidget>(page, "httpPathParametersTable")
        ->item(0, 1)
        ->setText("42");
    page.triggerSend();
    QTRY_VERIFY_WITH_TIMEOUT(!page.session()->active(), 10000);
    QVERIFY2(page.session()->lastError().isEmpty(),
             qPrintable(page.session()->lastError()));
    QCOMPARE(page.session()->latestResponse().value("status").toInt(), 200);
    QCOMPARE(page.session()
                 ->latestResponse()
                 .value("body")
                 .toObject()
                 .value("id")
                 .toInt(),
             42);
  }
  void nativeMergeFlowAndScreenshots() {
    Server server;
    SessionController controller;
    MainWindow window(&controller);
    window.resize(1440, 1000);
    window.show();
    QTest::qWait(60);
    get<QPushButton>(window, "httpWorkspaceMode")->click();
    auto &page = *get<ProtocolDebugPage>(window, "httpDebugPage");
    QString error;
    const auto doc =
        openapi::parse(server.document, server.base() + "/definition");
    QVERIFY(page.importBackendApiProject(
        projectDoc(doc, operation(doc, "GET"), server.base() + "/app"),
        &error));
    const auto pid = page.projectStore()->projectId(), rid = page.projectStore()
                                                                 ->requests()
                                                                 .first()
                                                                 .toObject()
                                                                 .value("id")
                                                                 .toString();
    const auto output = qEnvironmentVariable(
        "PORTBRIDGE_BACKEND_API_SCREENSHOT_DIR",
        qEnvironmentVariable("PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR"));
    const auto scale = qEnvironmentVariable("QT_SCALE_FACTOR", "1");
    auto captureContext = [&](const QSize &requestedSize) {
      const auto actualSize = window.size();
      auto context =
          QString("%1x%2").arg(actualSize.width()).arg(actualSize.height());
      if (actualSize != requestedSize)
        context += QString("-requested-%1x%2")
                       .arg(requestedSize.width())
                       .arg(requestedSize.height());
      return context;
    };
    if (!output.isEmpty())
      QDir().mkpath(output);
    for (bool dark : {true, false}) {
      if (window.property("darkTheme").toBool() != dark)
        get<QPushButton>(window, "themeButton")->click();
      auto root = definition();
      auto paths = root.value("paths").toObject();
      auto users = paths.value("/users/{id}").toObject();
      auto changedGet = users.value("get").toObject();
      changedGet["summary"] = dark ? "Refreshed dark" : "Refreshed light";
      users["get"] = changedGet;
      paths["/users/{id}"] = users;
      root["paths"] = paths;
      server.document = QJsonDocument(root).toJson();
      int stage = 0;
      bool capturedMergeAdvanced = false;
      QTimer driver;
      driver.setInterval(30);
      connect(&driver, &QTimer::timeout, &window, [&] {
        auto *dialog = window.findChild<BackendApiImportDialog *>();
        if (!dialog)
          return;
        auto *primary = get<QPushButton>(*dialog, "backendApiFetch");
        auto *steps = get<QStackedWidget>(*dialog, "backendApiSteps");
        if (stage == 0) {
          if (!output.isEmpty())
            QVERIFY(dialog->grab().save(
                output + QString("/refresh-source-%1-%2-scale-%3.png")
                             .arg(dark ? "dark" : "light")
                             .arg(captureContext(QSize(1440, 1000)), scale)));
          primary->click();
          stage = 1;
        } else if (stage == 1 && steps->currentIndex() == 1) {
          stage = 2;
        } else if (stage == 2 && steps->currentIndex() == 1) {
          get<QLineEdit>(*dialog, "backendApiSearch")->setText("/users/{id}");
          get<QPushButton>(*dialog, "backendApiSelectVisible")->click();
          primary->click();
          stage = 3;
        } else if (stage == 3) {
          for (auto *w : QApplication::topLevelWidgets())
            if (w->objectName() == "backendApiMergeDialog") {
              driver.stop();
              auto *merge = qobject_cast<QDialog *>(w);
              QVERIFY(merge);
              const auto closeOnReturn = qScopeGuard([merge] {
                if (merge->isVisible())
                  merge->reject();
              });
              if (!output.isEmpty())
                QVERIFY(merge->grab().save(
                    output +
                    QString("/merge-%1-%2-scale-%3.png")
                        .arg(dark ? "dark" : "light")
                        .arg(captureContext(QSize(1440, 1000)), scale)));
              const auto targetsBefore = server.targets.size();
              const auto requestsBefore = page.projectStore()->requests();
              const auto runtimeBefore =
                  page.projectStore()->runtimeVariables();
              auto *advanced =
                  get<QGroupBox>(*merge, "backendApiMergeAdvancedPolicies");
              auto *scroll =
                  get<QScrollArea>(*merge, "backendApiMergePolicyContent");
              advanced->setChecked(true);
              for (const auto requestedSize :
                   {QSize(1440, 1000), QSize(1024, 768)}) {
                window.resize(requestedSize);
                // Native desktops can constrain logical size at higher scale.
                QTest::qWait(60);
                const auto size = window.size();
                QVERIFY(merge->screen());
                const auto available = merge->screen()->availableGeometry();
                qInfo() << "Native merge capture:" << (dark ? "dark" : "light")
                        << "requested" << requestedSize << "actual" << size
                        << "available" << available << "frame"
                        << window.frameGeometry() << "scale" << scale
                        << "devicePixelRatio" << window.devicePixelRatioF();
                QVERIFY2(
                    size.width() >= 1024 && size.height() >= 768,
                    "Native MainWindow must provide at least 1024x768 logical "
                    "pixels; see the requested/actual/available geometry "
                    "above.");
                const auto context = captureContext(requestedSize);
                const auto bounds =
                    available
                        .intersected(
                            QRect(window.mapToGlobal(QPoint()), window.size()))
                        .adjusted(20, 20, -20, -20);
                merge->resize(
                    std::min(size.width() - 40, bounds.width() - 20),
                    std::min(size.height() - 60, bounds.height() - 40));
                merge->move(bounds.center() -
                            QPoint(merge->frameGeometry().width() / 2,
                                   merge->frameGeometry().height() / 2));
                QCoreApplication::processEvents();
                QCOMPARE(window.size(), size);
                QVERIFY(available.contains(merge->frameGeometry()));
                QVERIFY(merge->width() <= size.width() - 40);
                QVERIFY(merge->height() <= size.height() - 60);
                QVERIFY(advanced->isChecked());
                QVERIFY(scroll->isVisible());
                QVERIFY(scroll->viewport()->isVisible());
                QVERIFY(scroll->viewport()->width() > 0);
                QVERIFY(scroll->viewport()->height() > 0);
                QVERIFY(merge->rect().contains(
                    QRect(scroll->viewport()->mapTo(merge, QPoint()),
                          scroll->viewport()->size())));
                for (const auto *id :
                     {"backendApiMergeApply", "backendApiMergeCancel"}) {
                  auto *control = get<QPushButton>(*merge, id);
                  QVERIFY(control->isVisible());
                  QVERIFY(control->isEnabled());
                  QVERIFY(control->width() >=
                          control->minimumSizeHint().width());
                  QVERIFY(merge->rect().contains(
                      QRect(control->mapTo(merge, QPoint()), control->size())));
                }
                auto capture = [&](const QString &position) {
                  if (output.isEmpty())
                    return;
                  const auto suffix = QString("-%1-%2-%3-scale-%4.png")
                                          .arg(dark ? "dark" : "light")
                                          .arg(context)
                                          .arg(position, scale);
                  QVERIFY(merge->grab().save(
                      output + "/merge-advanced-expanded-panel" + suffix));
                  QVERIFY(scroll->viewport()->grab().save(
                      output + "/merge-advanced-policy-viewport" + suffix));
                  // Two real native widget captures, not a single OS
                  // screenshot.
                  auto backdrop = window.grab();
                  QPainter painter(&backdrop);
                  painter.drawPixmap(merge->mapToGlobal(QPoint()) -
                                         window.mapToGlobal(QPoint()),
                                     merge->grab());
                  painter.end();
                  QVERIFY(backdrop.save(output +
                                        "/merge-advanced-expanded-native-panel-"
                                        "on-mainwindow-composite" +
                                        suffix));
                };
                scroll->verticalScrollBar()->setValue(0);
                QCoreApplication::processEvents();
                capture("top");
                auto *auth =
                    get<QComboBox>(*merge, "backendApiMergePolicy-auth");
                scroll->ensureWidgetVisible(auth, 0, 0);
                QCoreApplication::processEvents();
                QVERIFY(scroll->viewport()->rect().contains(QRect(
                    auth->mapTo(scroll->viewport(), QPoint()), auth->size())));
                capture("bottom");
                for (const auto *key : {"name", "folder", "address",
                                        "parameters", "body", "auth"})
                  QCOMPARE(
                      get<QComboBox>(
                          *merge,
                          qPrintable(
                              QString("backendApiMergePolicy-%1").arg(key)))
                          ->currentData()
                          .toString(),
                      QString("keep"));
                QCOMPARE(server.targets.size(), targetsBefore);
                QCOMPARE(page.projectStore()->requests(), requestsBefore);
                QCOMPARE(page.projectStore()->runtimeVariables(),
                         runtimeBefore);
                QVERIFY(page.session()->entries().isEmpty());
              }
              capturedMergeAdvanced = true;
              stage = 4;
              get<QPushButton>(*merge, "backendApiMergeApply")->click();
              window.resize(1440, 1000);
              QTest::qWait(60);
              break;
            }
        }
      });
      QTimer watchdog;
      watchdog.setSingleShot(true);
      connect(&watchdog, &QTimer::timeout, &window, [&] {
        if (stage < 4) {
          for (auto *w : QApplication::topLevelWidgets())
            if (auto *dialog = qobject_cast<QDialog *>(w))
              dialog->done(QDialog::Rejected);
        }
      });
      watchdog.start(10000);
      driver.start();
      get<QAction>(page, "httpBackendApiRefresh")->trigger();
      driver.stop();
      watchdog.stop();
      QCOMPARE(stage, 4);
      QVERIFY(capturedMergeAdvanced);
      QCOMPARE(page.projectStore()->projectId(), pid);
      QCOMPARE(page.projectStore()->requests().size(), 1);
      QCOMPARE(page.projectStore()
                   ->requests()
                   .first()
                   .toObject()
                   .value("id")
                   .toString(),
               rid);
      QCOMPARE(page.projectStore()
                   ->requests()
                   .first()
                   .toObject()
                   .value("documentation")
                   .toObject()
                   .value("summary"),
               changedGet.value("summary"));
      if (!output.isEmpty())
        QVERIFY(window.grab().save(
            output + QString("/refreshed-editor-%1-%2-scale-%3.png")
                         .arg(dark ? "dark" : "light")
                         .arg(captureContext(QSize(1440, 1000)), scale)));
    }
    QCOMPARE(server.targets.size(), 2);
    QVERIFY(page.session()->entries().isEmpty());
  }
  void nativeDialogFlowAndScreenshots() {
    Server server;
    SessionController controller;
    MainWindow window(&controller);
    window.resize(1440, 1000);
    window.show();
    get<QPushButton>(window, "httpWorkspaceMode")->click();
    auto &page = *get<ProtocolDebugPage>(window, "httpDebugPage");
    const auto output =
        qEnvironmentVariable("PORTBRIDGE_BACKEND_API_SCREENSHOT_DIR");
    if (!output.isEmpty())
      QDir().mkpath(output);
    for (bool dark : {true, false}) {
      if (window.property("darkTheme").toBool() != dark)
        get<QPushButton>(window, "themeButton")->click();
      BackendApiImportDialog dialog(
          page.backendApiSession(),
          [&] { return context(page.projectStore()); },
          [&] { return 512 - page.projectStore()->requests().size(); },
          [&](const QJsonObject &doc, QString *error) {
            return page.importBackendApiProject(doc, error);
          },
          dark, &page);
      dialog.resize(dark ? 1120 : 980, dark ? 760 : 690);
      dialog.show();
      QTest::qWait(30);
      auto capture = [&](const QString &name) {
        if (!output.isEmpty())
          QVERIFY(dialog.grab().save(output + '/' + name +
                                     (dark ? "-dark.png" : "-light.png")));
      };
      get<QLineEdit>(dialog, "backendApiDocumentUrl")
          ->setText(server.base() + "/v3/api-docs");
      capture("source");
      auto *action = get<QPushButton>(dialog, "backendApiFetch");
      action->click();
      QTRY_COMPARE_WITH_TIMEOUT(
          get<QStackedWidget>(dialog, "backendApiSteps")->currentIndex(), 1,
          5000);
      auto *table = get<QTableView>(dialog, "backendApiOperations");
      QVERIFY(table->model()->rowCount() == 3);
      for (int i = 0; i < table->model()->rowCount(); ++i)
        if (table->model()->index(i, 1).data().toString() == "GET")
          QVERIFY(table->model()->setData(table->model()->index(i, 0),
                                          Qt::Checked, Qt::CheckStateRole));
      get<QLineEdit>(dialog, "backendApiSearch")->setText("upload");
      QVERIFY(
          get<QLabel>(dialog, "backendApiFooterStatus")->text().contains("1"));
      get<QLineEdit>(dialog, "backendApiSearch")->clear();
      capture("preview");
      action->click();
      get<QCheckBox>(dialog, "backendApiConfirmTarget")->setChecked(true);
      QVERIFY(action->isEnabled());
      capture("import");
      QVERIFY(dialog.rect().contains(
          QRect(action->mapTo(&dialog, QPoint()), action->size())));
      const int before = server.targets.size();
      action->click();
      QTRY_COMPARE(dialog.result(), int(QDialog::Accepted));
      QCOMPARE(server.targets.size(), before);
      QVERIFY(page.session()->latestResponse().isEmpty());
      get<QToolButton>(page, "httpDocumentationMode")->click();
      if (!output.isEmpty())
        QVERIFY(window.grab().save(
            output + "/editor" +
            (dark ? QString("-dark.png") : QString("-light.png"))));
    }
  }
};
QTEST_MAIN(BackendApiTest)
#include "test_backend_api.moc"
