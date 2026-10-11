#include "portbridge/session_controller.hpp"
#include "ui/backend_api_discovery.hpp"
#include "ui/backend_api_external_refs.hpp"
#include "ui/backend_api_merge.hpp"
#include "ui/backend_api_merge_dialog.hpp"
#include "ui/backend_api_sync.hpp"
#include "ui/backend_api_sync_dialog.hpp"
#include "ui/http_project_store.hpp"
#include "ui/http_request_resolver.hpp"
#include "ui/http_template_preview.hpp"
#include "ui/main_window.hpp"
#include "ui/oauth_login.hpp"
#include "ui/protocol_debug_page.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QtTest>
using namespace portbridge;
#ifndef Q_MOC_RUN
namespace {
void put(const QString &file, const QByteArray &bytes) {
  QFile f(file);
  if (!f.open(QIODevice::WriteOnly))
    qFatal("fixture file");
  f.write(bytes);
}
struct Server {
  QTcpServer listener;
  QList<QByteArray> requests;
  bool hold = false;
  std::function<QByteArray(const QByteArray &)> response;
  Server() {
    if (!listener.listen(QHostAddress::LocalHost, 0))
      qFatal("fixture listen");
    QObject::connect(&listener, &QTcpServer::newConnection, &listener, [this] {
      while (listener.hasPendingConnections()) {
        auto *s = listener.nextPendingConnection();
        auto buffer = std::make_shared<QByteArray>();
        QObject::connect(s, &QTcpSocket::disconnected, s,
                         &QObject::deleteLater);
        QObject::connect(s, &QTcpSocket::readyRead, s, [this, s, buffer] {
          *buffer += s->readAll();
          int split = buffer->indexOf("\r\n\r\n");
          if (split < 0)
            return;
          int length = 0;
          for (auto line : buffer->left(split).split('\n'))
            if (line.toLower().startsWith("content-length:"))
              length = line.mid(15).trimmed().toInt();
          if (buffer->size() < split + 4 + length)
            return;
          s->disconnect(s);
          requests << *buffer;
          if (hold)
            return;
          QByteArray output =
              response ? response(*buffer)
                       : QByteArray("HTTP/1.1 200 OK\r\nContent-Length: "
                                    "2\r\nConnection: close\r\n\r\n{}");
          s->write(output);
          s->disconnectFromHost();
        });
      }
    });
  }
  QString base() const {
    return QString("http://127.0.0.1:%1").arg(listener.serverPort());
  }
};
QByteArray ok(const QByteArray &body) {
  return "HTTP/1.1 200 OK\r\nContent-Type: "
         "application/json\r\nContent-Length: " +
         QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" +
         body;
}
QByteArray definition() {
  return R"json({"openapi":"3.2.0","info":{"title":"advanced","version":"1"},"paths":{"/upload":{"post":{"operationId":"upload","requestBody":{"required":true,"content":{"multipart/form-data":{"schema":{"type":"object","required":["file"],"properties":{"file":{"type":"string","format":"binary"},"note":{"type":"string"}}}}}},"responses":{"200":{"description":"ok"}}}}}})json";
}
QJsonObject imported(const QString &base,
                     const QByteArray &bytes = definition()) {
  const auto d = openapi::parse(bytes, base + "/openapi.json");
  openapi::ImportOptions options;
  options.baseUrl = base;
  options.projectName = "advanced";
  QString error;
  return openapi::project(d, {0}, options, &error);
}
} // namespace
#endif
#ifdef Q_MOC_RUN
class BackendApiAdvancedTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase();
  void oauthProviderBindingAndRefreshEndpoint();
  void oauthAuthorizationParametersUnique();
  void multipartCredentialsMaskedBeforeEncoding();
  void sensitiveSchemaConstantsMasked();
  void mergePolicyValidationAndNativeDefaults();
  void swaggerCollectionFormats();
  void multipleOfDecimalPrecisionAndMediaTypes();
  void syncIntervalEditorRequiresPause();
  void init();
  void nestedFileRefsAndCancellation();
  void networkLimitsRedirectsAndCancel();
  void oauthCallbackExchangeRefreshAndOidc();
  void multipartBinaryRoundtrip();
  void syncBackoffStopAndNotify();
  void mergeRenameMoveAndConflicts();
  void nativeAdvancedDialogs();
  void syncWindowFetchNotifyAndMerge();
  void destructionCancelsWithoutUiCallbacks();
  void authenticationOwnershipAndMainWindowGuard();
  void schemaValidationBoundariesAndRequestResolution();
  void referenceLiteralsContextsAndExpansionBudget();
};
#else
class BackendApiAdvancedTest final : public QObject {
  Q_OBJECT
  QTemporaryDir data;
private slots:
#include "test_backend_api_audit_regressions.hpp"
  void initTestCase() {
    QCoreApplication::setOrganizationName("PortBridgeAdvancedTests");
    QCoreApplication::setApplicationName("BackendApiAdvanced");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, data.path());
  }
  void init() {
    QSettings s;
    s.clear();
    s.setValue("storage/directory", data.filePath("storage"));
  }
  void nestedFileRefsAndCancellation() {
    QTemporaryDir tmp;
    put(tmp.filePath("root.json"),
        R"json({"openapi":"3.2.0","info":{"title":"nested","version":"1"},"paths":{"/x":{"get":{"parameters":[{"$ref":"parameters.json#/parameter"}],"responses":{"200":{"description":"OK"}}}}}})json");
    put(tmp.filePath("parameters.json"),
        R"json({"parameter":{"name":"id","in":"query","schema":{"$ref":"types.json#/type"}}})json");
    put(tmp.filePath("types.json"),
        R"json({"type":{"$ref":"#/string"},"string":{"type":"string"}})json");
    QFile f(tmp.filePath("root.json"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    ExternalReferencePolicy policy;
    policy.allowedFileRoots = {tmp.path()};
    BackendApiExternalRefs refs;
    QSignalSpy done(&refs, &BackendApiExternalRefs::finished);
    QString error;
    QVERIFY(refs.startBundle(f.readAll(),
                             QUrl::fromLocalFile(f.fileName()).toString(),
                             policy, &error));
    QTRY_COMPARE(done.count(), 1);
    QVERIFY2(done.last()[0].toString().isEmpty(),
             qPrintable(done.last()[0].toString()));
    const auto doc = openapi::parse(
        refs.rootBytes(), QUrl::fromLocalFile(f.fileName()).toString(),
        refs.documents());
    QVERIFY2(doc.error.isEmpty(), qPrintable(doc.error));
    QVERIFY(doc.operations.first().importable);
    QVERIFY(refs.start({"types.json"},
                       QUrl::fromLocalFile(f.fileName()).toString(), policy,
                       &error));
    refs.cancel();
    QCOMPARE(done.count(), 2);
    QTest::qWait(150);
    QCOMPARE(done.count(), 2);
    QVERIFY(refs.documents().isEmpty());
    const auto unsafe = QJsonDocument::fromJson(definition()).object();
    auto withRef = unsafe;
    auto paths = withRef.value("paths").toObject();
    auto item = paths.value("/upload").toObject();
    auto operation = item.value("post").toObject();
    operation["parameters"] = QJsonArray{QJsonObject{
        {"name", "filter"},
        {"in", "query"},
        {"schema",
         QJsonObject{{"type", "string"},
                     {"$ref",
                      "https://docs.invalid/"
                      "params.json?api_key=PRIVATE_REF_CREDENTIAL#/p"}}}}};
    item["post"] = operation;
    paths["/upload"] = item;
    withRef["paths"] = paths;
    const auto sensitive = openapi::parse(QJsonDocument(withRef).toJson());
    QVERIFY(sensitive.error.isEmpty());
    QVERIFY(!sensitive.operations.isEmpty());
    QVERIFY(!QJsonDocument(sensitive.operations.first().documentation)
                 .toJson()
                 .contains("PRIVATE_REF_CREDENTIAL"));
    QVERIFY(!sensitive.operations.first().importable);
    QVERIFY(!QJsonDocument(
                 QJsonObject{{"query", sensitive.operations.first().query}})
                 .toJson()
                 .contains("PRIVATE_REF_CREDENTIAL"));
    openapi::ImportOptions privateOptions;
    privateOptions.projectName = QStringLiteral("privacy-check");
    privateOptions.baseUrl = QStringLiteral("http://localhost:8000");
    const auto generated =
        openapi::project(sensitive, {0}, privateOptions, &error);
    QVERIFY(generated.isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(!error.contains("PRIVATE_REF_CREDENTIAL"));
    ProtocolDebugSession activity(ProtocolDebugSession::Mode::Http);
    BackendApiDiscovery discovery(&activity);
    discovery.setExternalReferencePolicy(policy, true);
    QSignalSpy discovered(&discovery, &BackendApiDiscovery::finished);
    QVERIFY(discovery.readFile(f.fileName(), {}, &error));
    QTRY_COMPARE(discovered.count(), 1);
    QVERIFY2(discovered.last()[0].toString().isEmpty(),
             qPrintable(discovered.last()[0].toString()));
    QVERIFY(discovery.document().operations.first().importable);
  }
  void networkLimitsRedirectsAndCancel() {
    Server server;
    server.response = [&](const QByteArray &req) {
      if (req.startsWith("GET /redirect "))
        return QByteArray(
            "HTTP/1.1 302 Found\r\nLocation: /schema\r\nContent-Length: "
            "0\r\nConnection: close\r\n\r\n");
      if (req.startsWith("GET /big "))
        return ok(QByteArray(2048, 'x'));
      return ok("{\"type\":\"string\"}");
    };
    BackendApiExternalRefs refs;
    ExternalReferencePolicy policy;
    policy.allowNetwork = true;
    policy.allowedOrigins = {server.base()};
    policy.maxBytes = 1024;
    QSignalSpy done(&refs, &BackendApiExternalRefs::finished);
    QString error;
    QVERIFY(refs.start({"/redirect"}, server.base() + "/root", policy, &error));
    QTRY_COMPARE(done.count(), 1);
    QVERIFY2(done.last()[0].toString().isEmpty(),
             qPrintable(done.last()[0].toString()));
    QVERIFY(refs.documents().contains("/redirect"));
    QCOMPARE(server.requests.size(), 2);
    QVERIFY(refs.start({"/big"}, server.base() + "/root", policy, &error));
    QTRY_COMPARE(done.count(), 2);
    QVERIFY(!done.last()[0].toString().isEmpty());
    server.hold = true;
    QVERIFY(refs.start({"/held"}, server.base() + "/root", policy, &error));
    QTRY_VERIFY(refs.busy());
    refs.cancel();
    QTRY_COMPARE(done.count(), 3);
    QTest::qWait(50);
    QCOMPARE(done.count(), 3);
    auto denied = policy;
    denied.allowedOrigins = {"https://example.invalid:443"};
    const auto before = server.requests.size();
    QVERIFY(refs.start({"/schema"}, server.base(), denied, &error));
    QCOMPARE(done.count(), 4);
    QCOMPARE(server.requests.size(), before);
    Server cookieSource, cookiePeer;
    cookieSource.response = [&](const QByteArray &) {
      auto output =
          ok(QJsonDocument(QJsonObject{{"$ref", cookiePeer.base() + "/child"}})
                 .toJson());
      output.replace("\r\nContent-Length:",
                     "\r\nSet-Cookie: documentation_secret=PRIVATE_COOKIE; "
                     "Path=/\r\nContent-Length:");
      return output;
    };
    cookiePeer.response = [](const QByteArray &) {
      return ok("{\"type\":\"string\"}");
    };
    ExternalReferencePolicy cookiePolicy;
    cookiePolicy.allowNetwork = true;
    cookiePolicy.allowedOrigins = {cookieSource.base(), cookiePeer.base()};
    BackendApiExternalRefs cookieRefs;
    QSignalSpy cookieDone(&cookieRefs, &BackendApiExternalRefs::finished);
    QVERIFY(cookieRefs.startBundle(
        QJsonDocument(
            QJsonObject{{"schema", QJsonObject{{"$ref", cookieSource.base() +
                                                            "/schema"}}}})
            .toJson(),
        cookieSource.base() + "/root", cookiePolicy, &error));
    QTRY_COMPARE(cookieDone.count(), 1);
    QVERIFY2(cookieDone.last()[0].toString().isEmpty(),
             qPrintable(cookieDone.last()[0].toString()));
    QCOMPARE(cookiePeer.requests.size(), 1);
    QVERIFY(!cookiePeer.requests.first().toLower().contains("cookie:"));
  }
  void oauthCallbackExchangeRefreshAndOidc() {
    Server server;
    server.response = [&](const QByteArray &req) {
      if (req.startsWith("GET /issuer/.well-known/openid-configuration")) {
        auto response =
            ok(QJsonDocument(
                   QJsonObject{
                       {"issuer", server.base() + "/issuer"},
                       {"authorization_endpoint", server.base() + "/authorize"},
                       {"token_endpoint", server.base() + "/token"}})
                   .toJson());
        response.replace("\r\nContent-Length:",
                         "\r\nSet-Cookie: discovery_secret=PRIVATE_COOKIE; "
                         "Path=/\r\nContent-Length:");
        return response;
      }
      return ok(
          "{\"access_token\":\"access-secret\",\"refresh_token\":\"refresh-"
          "secret\",\"token_type\":\"Bearer\",\"expires_in\":60}");
    };
    auto schemeDocument = QJsonDocument::fromJson(definition()).object();
    const QJsonObject codeFlow{
        {"authorizationUrl", server.base() + "/authorize"},
        {"tokenUrl", server.base() + "/token"},
        {"scopes", QJsonObject{}}};
    const QJsonObject authScheme{
        {"type", "oauth2"},
        {"flows", QJsonObject{{"authorizationCode", codeFlow}}}};
    schemeDocument["components"] =
        QJsonObject{{"securitySchemes", QJsonObject{{"login", authScheme}}}};
    schemeDocument["security"] =
        QJsonArray{QJsonObject{{"login", QJsonArray{}}}};
    const auto parsedScheme =
        openapi::parse(QJsonDocument(schemeDocument).toJson(),
                       server.base() + "/openapi.json");
    QVERIFY2(parsedScheme.error.isEmpty(), qPrintable(parsedScheme.error));
    QVERIFY(parsedScheme.operations.first().importable);
    const auto savedScheme = parsedScheme.operations.first()
                                 .documentation.value("securitySchemes")
                                 .toObject()
                                 .value("login")
                                 .toObject();
    QCOMPARE(oauth::fromScheme(savedScheme).tokenUrl, server.base() + "/token");
    QTemporaryDir authSettingsDirectory;
    QSettings authSettings(authSettingsDirectory.filePath("auth.ini"),
                           QSettings::IniFormat);
    ProtocolDebugPage authPage(ProtocolDebugSession::Mode::Http, &authSettings);
    QVERIFY(authPage.authenticationSession() != authPage.backendApiSession());
    QVERIFY(authPage.authenticationSession() != authPage.session());
    auto *authenticationActivity = authPage.authenticationSession();
    OAuthLoginSession login(authenticationActivity);
    QSignalSpy done(&login, &OAuthLoginSession::finished);
    QString error;
    QVERIFY(login.discover(server.base() +
                               "/issuer/.well-known/openid-configuration",
                           {}, &error));
    QTRY_COMPARE(done.count(), 1);
    QVERIFY2(done.last()[0].toString().isEmpty(),
             qPrintable(done.last()[0].toString()));
    auto flow = login.discoveredFlow();
    QCOMPARE(flow.tokenUrl, server.base() + "/token");
    QVERIFY(login.authorize(flow, "client", "read", {}, false, &error));
    QVERIFY(authenticationActivity->active());
    QVERIFY(!authPage.backendApiSession()->active());
    QVERIFY(!authPage.session()->active());
    const QUrlQuery authorize(QUrl(login.authorizationUrl()));
    QNetworkAccessManager manager;
    QUrl invalid(login.callbackUrl());
    QUrlQuery bad;
    bad.addQueryItem("state", "wrong");
    bad.addQueryItem("code", "invalid");
    invalid.setQuery(bad);
    auto *badReply = manager.get(QNetworkRequest(invalid));
    QSignalSpy badDone(badReply, &QNetworkReply::finished);
    QTRY_COMPARE(badDone.count(), 1);
    QVERIFY(login.busy());
    QCOMPARE(server.requests.size(), 1);
    badReply->deleteLater();
    QUrl callback(login.callbackUrl());
    QUrlQuery query;
    query.addQueryItem("state", authorize.queryItemValue("state"));
    query.addQueryItem("code", "code with+symbol");
    callback.setQuery(query);
    auto *reply = manager.get(QNetworkRequest(callback));
    QSignalSpy returned(reply, &QNetworkReply::finished);
    QTRY_COMPARE(done.count(), 2);
    QVERIFY2(done.last()[0].toString().isEmpty(),
             qPrintable(done.last()[0].toString()));
    QTRY_COMPARE(returned.count(), 1);
    reply->deleteLater();
    QVERIFY(server.requests.last().contains("grant_type=authorization_code"));
    QVERIFY(server.requests.last().contains("code_verifier="));
    QCOMPARE(login.token().accessToken, QString("access-secret"));
    QVERIFY(!server.requests.last().toLower().contains("cookie:"));
    QVERIFY(authenticationActivity->entries().isEmpty());
    QVERIFY(!authenticationActivity->active());
    QVERIFY(login.refresh(&error));
    QTRY_COMPARE(done.count(), 3);
    QVERIFY(server.requests.last().contains("grant_type=refresh_token"));
    QVERIFY(server.requests.last().contains("refresh-secret"));
    QVERIFY(login.authorize(flow, "client", "read", {}, false, &error));
    authenticationActivity->cancel();
    QTRY_COMPARE(done.count(), 4);
    QVERIFY(!login.busy());
  }
  void multipartBinaryRoundtrip() {
    Server server;
    QSettings settings(data.filePath("multipart.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    QString error;
    QVERIFY2(page.importBackendApiProject(imported(server.base()), &error),
             qPrintable(error));
    auto requests = page.projectStore()->requests();
    QVERIFY(!requests.isEmpty());
    QVERIFY(page.loadDraft(requests.first().toObject(), &error));
    auto *table = page.findChild<QTableWidget *>("protocolFormBody");
    QVERIFY(table);
    QVERIFY(server.requests.isEmpty());
    QByteArray fileBytes;
    fileBytes.append(char(0));
    fileBytes.append(char(255));
    fileBytes.append(char(128));
    fileBytes += "Binary\r\n";
    const auto filename = data.filePath("binary.png");
    put(filename, fileBytes);
    const QJsonObject swaggerParameter{{"name", "file"},
                                       {"in", "formData"},
                                       {"type", "file"},
                                       {"required", true},
                                       {"default", filename}};
    const QJsonObject swaggerOperation{
        {"parameters", QJsonArray{swaggerParameter}},
        {"responses",
         QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}};
    const QJsonObject swagger{
        {"swagger", "2.0"},
        {"info", QJsonObject{{"title", "file defaults"}, {"version", "1"}}},
        {"consumes", QJsonArray{"multipart/form-data"}},
        {"paths",
         QJsonObject{{"/upload", QJsonObject{{"post", swaggerOperation}}}}}};
    const auto swaggerDoc = openapi::parse(QJsonDocument(swagger).toJson(),
                                           server.base() + "/swagger.json");
    QVERIFY2(swaggerDoc.error.isEmpty(), qPrintable(swaggerDoc.error));
    QVERIFY(swaggerDoc.operations.first().importable);
    const auto importedFile =
        swaggerDoc.operations.first().form.first().toObject();
    QCOMPARE(importedFile.value("kind").toString(), QString("file"));
    QVERIFY(importedFile.value("value").toString().isEmpty());
    for (int row = 0; row < table->rowCount(); ++row) {
      if (table->item(row, 1)->text() == "file") {
        table->item(row, 0)->setCheckState(Qt::Checked);
        table->item(row, 2)->setText(filename);
      }
    }
    const auto parameters = page.requestParameters(&error);
    QVERIFY2(!parameters.isEmpty(), qPrintable(error));
    const auto binary = QByteArray::fromBase64(
        parameters.value("bodyBase64").toString().toLatin1());
    QVERIFY(binary.contains(fileBytes));
    QVERIFY(binary.contains("Content-Type: image/png"));
    page.triggerSend();
    QTRY_COMPARE(server.requests.size(), 1);
    QVERIFY(server.requests.first().contains(fileBytes));
    QTRY_VERIFY(!page.session()->active());
  }
  void syncBackoffStopAndNotify() {
    BackendApiSyncController sync;
    sync.setSource("http://localhost/schema", {{"revision", 1}});
    sync.setIntervalMs(1000);
    QSignalSpy checks(&sync, &BackendApiSyncController::checkRequested),
        changes(&sync, &BackendApiSyncController::changed),
        failures(&sync, &BackendApiSyncController::failed);
    QString error;
    QVERIFY(sync.start(&error));
    QTRY_COMPARE(checks.count(), 1);
    sync.reportResult(false, "offline");
    QCOMPARE(failures.count(), 1);
    QCOMPARE(sync.failures(), 1);
    QTest::qWait(1100);
    QCOMPARE(checks.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(checks.count(), 2, 2000);
    sync.reportResult(true);
    QCOMPARE(changes.count(), 1);
    QCOMPARE(sync.failures(), 0);
    sync.stop();
    QTest::qWait(1100);
    QCOMPARE(checks.count(), 2);
    sync.reportResult(true);
    QCOMPARE(changes.count(), 1);
  }
  void mergeRenameMoveAndConflicts() {
    const auto original = imported("http://localhost:8000");
    auto requests = original.value("requests").toArray();
    auto local = requests.first().toObject();
    local["projectId"] = "p";
    const auto id = local.value("id");
    auto editor = local.value("editor").toObject();
    editor["body"] = "my local body";
    local["editor"] = editor;
    requests[0] = local;
    auto remote = original;
    auto incoming = remote.value("requests").toArray();
    auto r = incoming.first().toObject();
    r["name"] = "renamed";
    r["folder"] = "new-folder";
    auto d = r.value("documentation").toObject();
    d["path"] = "/upload/new";
    r["documentation"] = d;
    auto e = r.value("editor").toObject();
    e["body"] = "remote body";
    r["editor"] = e;
    incoming[0] = r;
    remote["requests"] = incoming;
    auto keep = openapi::mergePlan(requests, "p", remote);
    QCOMPARE(keep.added, 1);
    remote["backendApiMergeOptions"] = QJsonObject{{"matchOperationId", true},
                                                   {"name", "safe"},
                                                   {"folder", "remote"},
                                                   {"body", "safe"}};
    const auto safe = openapi::mergePlan(requests, "p", remote);
    QVERIFY2(safe.error.isEmpty(), qPrintable(safe.error));
    QCOMPARE(safe.added, 0);
    QCOMPARE(safe.requests.first().toObject().value("id"), id);
    QCOMPARE(safe.requests.first().toObject().value("name").toString(),
             QString("renamed"));
    QCOMPARE(safe.requests.first().toObject().value("folder").toString(),
             QString("new-folder"));
    QCOMPARE(safe.requests.first()
                 .toObject()
                 .value("editor")
                 .toObject()
                 .value("body")
                 .toString(),
             QString("my local body"));
    QVERIFY(!safe.conflicts.isEmpty());
    remote["backendApiMergeOptions"] =
        QJsonObject{{"matchOperationId", true}, {"body", "remote"}};
    const auto forced = openapi::mergePlan(requests, "p", remote);
    QCOMPARE(forced.requests.first()
                 .toObject()
                 .value("editor")
                 .toObject()
                 .value("body")
                 .toString(),
             QString("remote body"));
  }
  void schemaValidationBoundariesAndRequestResolution() {
    auto schema = [](const QByteArray &text) -> QJsonValue {
      return QJsonDocument::fromJson(text).object();
    };
    QVERIFY(openapi::validateSchemaInstance(42, false).contains("false"));
    QVERIFY(openapi::validateSchemaInstance(42, true).isEmpty());
    const auto nullable = schema(R"({"type":["string","null"]})");
    QVERIFY(
        openapi::validateSchemaInstance(QJsonValue(QJsonValue::Null), nullable)
            .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance(42, nullable).isEmpty());
    QVERIFY(openapi::validateSchemaInstance(
                QJsonValue(QJsonValue::Null),
                schema(R"({"type":"string","nullable":true})"))
                .isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(0, schema(R"({"exclusiveMinimum":0})"))
             .isEmpty());
    QVERIFY(
        openapi::validateSchemaInstance(0.3, schema(R"({"multipleOf":0.1})"))
            .isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(0.35, schema(R"({"multipleOf":0.1})"))
             .isEmpty());
    QVERIFY(
        openapi::validateSchemaInstance(
            QString::fromUtf8("😀"), schema(R"({"minLength":1,"maxLength":1})"))
            .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance("2023-02-29",
                                             schema(R"({"format":"date"})"))
                 .isEmpty());
    QVERIFY(openapi::validateSchemaInstance("2024-02-29T12:34:56.123456Z",
                                            schema(R"({"format":"date-time"})"))
                .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance(
                 "2024-02-29T12:34:56", schema(R"({"format":"date-time"})"))
                 .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance("999.1.2.3",
                                             schema(R"({"format":"ipv4"})"))
                 .isEmpty());
    QVERIFY(
        openapi::validateSchemaInstance("::1", schema(R"({"format":"ipv6"})"))
            .isEmpty());
    const auto patterned = schema(
        R"({"type":"object","patternProperties":{"^x-":{"type":"integer"}},"additionalProperties":false})");
    QVERIFY(openapi::validateSchemaInstance(QJsonObject{{"x-a", 3}}, patterned)
                .isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(QJsonObject{{"x-a", "3"}}, patterned)
             .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance(QJsonObject{{"y", 3}}, patterned)
                 .isEmpty());
    const auto object = schema(
        R"({"additionalProperties":{"type":"integer"},"dependentRequired":{"a":["b"]}})");
    QVERIFY(
        openapi::validateSchemaInstance(QJsonObject{{"a", 1}, {"b", 2}}, object)
            .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance(QJsonObject{{"a", 1}}, object)
                 .isEmpty());
    const auto array = schema(
        R"({"type":"array","items":{"type":"integer","minimum":1},"uniqueItems":true})");
    QVERIFY(openapi::validateSchemaInstance(QJsonArray{1, 2}, array).isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(QJsonArray{1, 1}, array).isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(QJsonArray{0, 2}, array).isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(
             QJsonArray{1, 2},
             schema(R"({"prefixItems":[{"type":"integer"}],"items":false})"))
             .isEmpty());
    QVERIFY(
        openapi::validateSchemaInstance(
            QJsonArray{1, "a"},
            schema(
                R"({"contains":{"type":"string"},"minContains":1,"maxContains":1})"))
            .isEmpty());
    const auto conditional = schema(
        R"({"if":{"required":["a"]},"then":{"required":["b"]},"else":{"not":{"required":["b"]}}})");
    QVERIFY(!openapi::validateSchemaInstance(QJsonObject{{"a", 1}}, conditional)
                 .isEmpty());
    QVERIFY(openapi::validateSchemaInstance(QJsonObject{{"a", 1}, {"b", 2}},
                                            conditional)
                .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance(QJsonObject{{"b", 2}}, conditional)
                 .isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance(1, schema(R"({"oneOf":[true,true]})"))
             .isEmpty());
    QVERIFY(
        openapi::validateSchemaInstance(1, schema(R"({"anyOf":[false,true]})"))
            .isEmpty());
    QVERIFY(
        !openapi::validateSchemaInstance("bad", schema(R"({"pattern":"["})"))
             .isEmpty());
    QVERIFY(!openapi::validateSchemaInstance(QString(10000, 'a') + "!",
                                             schema(R"({"pattern":"^(a+)+$"})"))
                 .isEmpty());
    QJsonValue deep = true;
    for (int i = 0; i < 40; ++i)
      deep = QJsonObject{{"allOf", QJsonArray{deep}}};
    QVERIFY(openapi::validateSchemaInstance(1, deep).contains(
        QStringLiteral("预算")));
    QJsonArray alternatives;
    for (int i = 0; i < 5000; ++i)
      alternatives.append(QJsonObject{{"type", "string"}, {"pattern", "^ok$"}});
    QVERIFY(openapi::validateSchemaInstance(
                QString(65536, 'a'), QJsonObject{{"anyOf", alternatives}})
                .contains(QStringLiteral("预算")));
    auto warnings = openapi::unsupportedSchemaKeywords(schema(
        R"({"properties":{"example":{"unevaluatedProperties":false}},"example":{"$dynamicRef":"literal"}})"));
    QCOMPARE(warnings.size(), 1);
    QVERIFY(warnings.first().contains("unevaluatedProperties"));
    QTemporaryDir temp;
    QSettings settings(temp.path() + "/schema.ini", QSettings::IniFormat);
    HttpProjectStore store(&settings);
    QString error;
    QJsonObject request{
        {"protocol", "http"},
        {"name", "array validation"},
        {"params",
         QJsonObject{{"url", "http://127.0.0.1:9/check"}, {"method", "POST"}}},
        {"bodyKind", 2},
        {"body", "[1,2]"},
        {"documentation",
         QJsonObject{
             {"schemaVersion", 1},
             {"path", "/check"},
             {"method", "POST"},
             {"requestBody",
              QJsonObject{{"content",
                           QJsonObject{{"application/json",
                                        QJsonObject{{"schema", array}}}}}}}}}};
    request["schemaVersion"] = 1;
    request["kind"] = "http";
    request["editor"] = QJsonObject{{"bodyKind", 2}, {"body", "[1,2]"}};
    QVERIFY2(!resolveHttpRequest(request, store, &error).isEmpty(),
             qPrintable(error));
    request["editor"] = QJsonObject{{"bodyKind", 2}, {"body", "[0,2]"}};
    QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
    QVERIFY(error.contains("minimum"));
    request["editor"] = QJsonObject{{"bodyKind", 2}, {"body", "[1,2]"}};
    auto doc = request.value("documentation").toObject();
    doc["requestBody"] = QJsonObject{
        {"content",
         QJsonObject{{"application/json", QJsonObject{{"schema", false}}}}}};
    request["documentation"] = doc;
    QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
    QVERIFY(error.contains("false"));
    QCOMPARE(externalReferenceOrigin(QUrl("http://[::1]:8080/doc")),
             QString("http://[::1]:8080"));
  }
  void referenceLiteralsContextsAndExpansionBudget() {
    Server server;
    server.response = [](const QByteArray &) { return ok("{}"); };
    const QJsonObject literal{{"$ref", server.base() + "/business"}};
    const QJsonObject schema{
        {"type", "object"},
        {"properties", QJsonObject{{"$ref", QJsonObject{{"type", "string"}}}}},
        {"example", literal}};
    const QJsonObject content{
        {"application/json",
         QJsonObject{
             {"schema", schema},
             {"examples",
              QJsonObject{{"named", QJsonObject{{"value", literal}}}}}}}};
    const QJsonObject operation{
        {"requestBody", QJsonObject{{"content", content}}},
        {"responses",
         QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}};
    const QJsonObject root{
        {"openapi", "3.2.0"},
        {"info", QJsonObject{{"title", "literal refs"}, {"version", "1"}}},
        {"paths", QJsonObject{{"/x", QJsonObject{{"post", operation}}}}}};
    ExternalReferencePolicy policy;
    policy.allowNetwork = true;
    policy.allowedOrigins = {server.base()};
    BackendApiExternalRefs refs;
    QSignalSpy done(&refs, &BackendApiExternalRefs::finished);
    QString error;
    QVERIFY(refs.startBundle(QJsonDocument(root).toJson(),
                             server.base() + "/openapi.json", policy, &error));
    QTRY_COMPARE(done.count(), 1);
    QVERIFY2(done.last()[0].toString().isEmpty(),
             qPrintable(done.last()[0].toString()));
    QVERIFY(server.requests.isEmpty());
    const auto parsed = openapi::parse(
        refs.rootBytes(), server.base() + "/openapi.json", refs.documents());
    QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
    QVERIFY(parsed.operations.first().importable);
    QCOMPARE(QJsonDocument::fromJson(parsed.operations.first().body.toUtf8())
                 .object(),
             literal);
    const auto raw = QByteArray(
        R"json({"openapi":"3.2.0","info":{"title":"local contexts","version":"1"},"paths":{"/x":{"post":{"requestBody":{"content":{"application/json":{"schema":{"$ref":"schemas/models.json#/type"}}}},"responses":{"200":{"description":"ok"}}}}}})json");
    openapi::ExternalDocuments documents;
    documents["schemas/models.json"] =
        QJsonDocument::fromJson(
            R"json({"type":{"$ref":"#/base"},"base":{"type":"object","properties":{"example":{"$ref":"sub.json#/type"}}}})json")
            .object();
    documents["schemas/sub.json"] =
        QJsonDocument::fromJson(
            R"json({"type":{"type":"string","default":"visible"}})json")
            .object();
    const auto local =
        openapi::parse(raw, server.base() + "/openapi.json", documents);
    QVERIFY2(local.error.isEmpty(), qPrintable(local.error));
    QVERIFY(local.operations.first().importable);
    QCOMPARE(QJsonDocument::fromJson(local.operations.first().body.toUtf8())
                 .object()
                 .value("example")
                 .toString(),
             QString("visible"));
    QJsonArray expansions;
    for (int i = 0; i < 16; ++i)
      expansions.append(QJsonObject{{"$ref", "#/type"}});
    const QJsonObject expansion{{"type", QJsonObject{{"type", "string"}}},
                                {"references", expansions}};
    auto limited = policy;
    limited.maxBytes = 1024;
    limited.maxTotalBytes = 2048;
    QVERIFY(refs.startBundle(QJsonDocument(expansion).toJson(),
                             server.base() + "/" + QString(512, 'a'), limited,
                             &error));
    QTRY_COMPARE(done.count(), 2);
    QVERIFY(done.last()[0].toString().contains(QStringLiteral("预算")));
    QVERIFY(refs.documents().isEmpty());
    QVERIFY(server.requests.isEmpty());
  }
  void destructionCancelsWithoutUiCallbacks() {
    QObject observer;
    int stateChanges = 0;
    auto *controller = new BackendApiSyncController;
    connect(controller, &BackendApiSyncController::stateChanged, &observer,
            [&] { ++stateChanges; });
    controller->setSource("http://localhost:8000/openapi.json", {});
    QString error;
    QVERIFY(controller->start(&error));
    const auto prior = stateChanges;
    delete controller;
    QCOMPARE(stateChanges, prior);
    Server server;
    server.response = [](const QByteArray &) { return QByteArray(); };
    ProtocolDebugSession activity(ProtocolDebugSession::Mode::Http);
    auto *discovery = new BackendApiDiscovery(&activity);
    int changes = 0, finishes = 0;
    connect(discovery, &BackendApiDiscovery::changed, &observer,
            [&] { ++changes; });
    connect(discovery, &BackendApiDiscovery::finished, &observer,
            [&](const QString &) { ++finishes; });
    QVERIFY2(
        discovery->start({server.base() + "/openapi.json"}, {}, {}, &error),
        qPrintable(error));
    QVERIFY(discovery->busy());
    const auto before = changes;
    delete discovery;
    QCOMPARE(changes, before);
    QCOMPARE(finishes, 0);
    QVERIFY(!activity.active());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QTest::qWait(10);
    QCOMPARE(finishes, 0);
  }
  void authenticationOwnershipAndMainWindowGuard() {
    SessionController raw;
    MainWindow window(&raw);
    window.show();
    auto *page = window.findChild<ProtocolDebugPage *>("httpDebugPage");
    QVERIFY(page);
    auto *auth = page->authenticationSession();
    QString error;
    QVERIFY(auth->acquireActivity("oauth-test", {}, &error));
    QVERIFY(!page->backendApiSession()->active());
    QTimer::singleShot(40, &window, [] {
      auto *box =
          qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      QVERIFY(box);
      QCOMPARE(box->objectName(),
               QString("manualProtocolResourceConfirmation"));
      box->reject();
    });
    QVERIFY(
        !page->backendApiSession()->acquireActivity("doc-test", {}, &error));
    QVERIFY(auth->active());
    QTimer::singleShot(40, &window, [] {
      auto *box =
          qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      QVERIFY(box);
      for (auto *button : box->buttons())
        if (box->buttonRole(button) == QMessageBox::AcceptRole) {
          button->click();
          return;
        }
      QFAIL("accept role missing");
    });
    QVERIFY2(page->backendApiSession()->acquireActivity("doc-test", {}, &error),
             qPrintable(error));
    QVERIFY(!auth->active());
    page->backendApiSession()->cancel();
    QVERIFY(auth->acquireActivity("oauth-test", {}, &error));
    QTimer::singleShot(40, &window, [] {
      auto *box =
          qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
      QVERIFY(box);
      QCOMPARE(box->objectName(), QString("manualProtocolExitConfirmation"));
      box->reject();
    });
    QVERIFY(!window.close());
    QVERIFY(auth->active());
    auth->cancel();
    QVERIFY(window.close());
    QVERIFY(!raw.connected());
  }
  void syncWindowFetchNotifyAndMerge() {
    Server server;
    QByteArray refreshed = definition();
    refreshed.replace(
        "\"operationId\":\"upload\"",
        "\"summary\":\"new documentation\",\"operationId\":\"upload\"");
    server.response = [&](const QByteArray &) { return ok(refreshed); };
    QSettings settings(data.filePath("sync-ui.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    page.setDarkTheme(true);
    QString error;
    QVERIFY2(page.importBackendApiProject(imported(server.base()), &error),
             qPrintable(error));
    const int requests = page.projectStore()->requests().size();
    showBackendApiSync(&page, page.projectStore(), page.backendApiSession(),
                       [&](const QJsonObject &incoming, QString *why) {
                         return page.importBackendApiProject(incoming, why);
                       });
    auto *dialog = page.findChild<QDialog *>("backendApiSyncDialog");
    QVERIFY(dialog);
    auto *start = dialog->findChild<QPushButton *>("backendApiSyncStart"),
         *review = dialog->findChild<QPushButton *>("backendApiSyncReview");
    QVERIFY(start);
    QVERIFY(review);
    start->click();
    QTRY_VERIFY(review->isEnabled());
    QCOMPARE(server.requests.size(), 1);
    QVERIFY(server.requests.first().startsWith("GET /openapi.json "));
    auto *entry = page.findChild<QPushButton *>("httpBackendApiSync");
    QVERIFY(entry);
    QVERIFY(entry->text().contains(QStringLiteral("有更新")));
    const auto output =
        qEnvironmentVariable("PORTBRIDGE_ADVANCED_SCREENSHOT_DIR");
    if (!output.isEmpty())
      QVERIFY(dialog->grab().save(output + "/sync-update-dark.png"));
    QTimer::singleShot(50, &page, [&] {
      auto *merge = page.findChild<QDialog *>("backendApiMergeDialog");
      QVERIFY(merge);
      auto *apply = merge->findChild<QPushButton *>("backendApiMergeApply");
      QVERIFY(apply);
      apply->click();
    });
    review->click();
    QVERIFY(!review->isEnabled());
    QCOMPARE(page.projectStore()->requests().size(), requests);
    const auto fingerprint =
        openapi::parse(refreshed, server.base() + "/openapi.json").fingerprint;
    bool updated = false;
    for (const auto &r : page.projectStore()->requests()) {
      const auto request = r.toObject();
      if (request.value("projectId") == page.projectStore()->projectId())
        updated |=
            request.value("documentation").toObject().value("fingerprint") ==
            fingerprint;
    }
    QVERIFY(updated);
    QVERIFY(!entry->text().contains(QStringLiteral("有更新")));
    QCOMPARE(server.requests.size(), 1);
    dialog->reject();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }
  void nativeAdvancedDialogs() {
    QSettings settings(data.filePath("native.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    page.resize(1180, 900);
    QString error;
    QVERIFY(page.importBackendApiProject(imported("http://localhost:8000"),
                                         &error));
    const auto output =
        qEnvironmentVariable("PORTBRIDGE_ADVANCED_SCREENSHOT_DIR");
    if (!output.isEmpty())
      QVERIFY(QDir().mkpath(output));
    for (const bool dark : {true, false}) {
      page.setDarkTheme(dark);
      page.show();
      QTest::qWait(50);
      const auto suffix = dark ? "-dark" : "-light";
      showBackendApiSync(&page, page.projectStore(), page.backendApiSession(),
                         [](const QJsonObject &, QString *) { return false; });
      auto *sync = page.findChild<QDialog *>("backendApiSyncDialog");
      QVERIFY(sync);
      QVERIFY(sync->findChild<QPushButton *>("backendApiSyncStart"));
      QTest::qWait(50);
      if (!output.isEmpty())
        QVERIFY(sync->grab().save(output + "/sync" + suffix + ".png"));
      sync->reject();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      QTimer::singleShot(60, &page, [&] {
        auto *dialog = page.findChild<QDialog *>("oauthLoginDialog");
        QVERIFY(dialog);
        QVERIFY(dialog->findChild<QPushButton *>("oauthLogin"));
        if (!output.isEmpty())
          QVERIFY(dialog->grab().save(output + "/oauth" + suffix + ".png"));
        dialog->reject();
      });
      showOAuthLogin(&page, page.authenticationSession(), {}, {},
                     [](const QString &) {});
      QTimer::singleShot(60, &page, [&] {
        auto *dialog = page.findChild<QDialog *>("backendApiMergeDialog");
        QVERIFY(dialog);
        QVERIFY(dialog->findChild<QComboBox *>("backendApiMergePolicy-auth"));
        if (!output.isEmpty())
          QVERIFY(dialog->grab().save(output + "/merge" + suffix + ".png"));
        dialog->reject();
      });
      QVERIFY(!confirmBackendApiMerge(&page, page.projectStore(),
                                      imported("http://localhost:8000"),
                                      &error));
    }
  }
};
#endif
QTEST_MAIN(BackendApiAdvancedTest)
#include "test_backend_api_advanced.moc"
