// Regression scenarios from the phase-three completion audit. Included in
// BackendApiAdvancedTest so the same isolated settings and loopback fixtures
// apply.
void oauthProviderBindingAndRefreshEndpoint() {
  Server a, b;
  bool badDiscovery = false;
  a.response = [](const QByteArray &) {
    return ok(
        R"({"access_token":"access-A","refresh_token":"refresh-A","token_type":"Bearer"})");
  };
  const auto bBase = b.base();
  b.response = [&](const QByteArray &request) {
    if (request.startsWith("GET ")) {
      if (badDiscovery)
        return QByteArray("HTTP/1.1 401 Unauthorized\r\nContent-Length: "
                          "0\r\nConnection: close\r\n\r\n");
      return ok(QJsonDocument(QJsonObject{{"issuer", bBase + "/issuer"},
                                          {"authorization_endpoint",
                                           bBase + "/authorize"},
                                          {"token_endpoint", bBase + "/token"}})
                    .toJson());
    }
    return ok(R"({"access_token":"access-B","token_type":"Bearer"})");
  };
  ProtocolDebugSession activity(ProtocolDebugSession::Mode::Http);
  OAuthLoginSession login(&activity);
  QSignalSpy done(&login, &OAuthLoginSession::finished);
  QNetworkAccessManager manager;
  oauth::Flow flow;
  flow.kind = "oauth2";
  flow.authorizationUrl = a.base() + "/authorize";
  flow.tokenUrl = a.base() + "/token";
  flow.refreshUrl = a.base() + "/refresh";
  QString error;
  auto callback = [&] {
    QUrl url(login.callbackUrl());
    QUrlQuery query;
    query.addQueryItem(
        "state",
        QUrlQuery(QUrl(login.authorizationUrl())).queryItemValue("state"));
    query.addQueryItem("code", "test-code");
    url.setQuery(query);
    auto *reply = manager.get(QNetworkRequest(url));
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
  };
  QVERIFY(login.authorize(flow, "client-A", "read", {}, false, &error));
  callback();
  QTRY_COMPARE(done.count(), 1);
  QCOMPARE(login.token().refreshToken, QString("refresh-A"));
  QVERIFY(login.refresh(&error));
  QTRY_COMPARE(done.count(), 2);
  QVERIFY(a.requests.last().startsWith("POST /refresh "));
  QVERIFY(a.requests.last().contains("client_id=client-A"));
  QCOMPARE(login.token().refreshToken, QString("refresh-A"));
  QVERIFY(login.discover(b.base() + "/issuer/.well-known/openid-configuration",
                         {}, &error));
  QVERIFY(login.token().accessToken.isEmpty());
  QVERIFY(
      !login.authorize(flow, "other", "", {{"revision", 9}}, false, &error));
  QTRY_COMPARE(done.count(), 3);
  QVERIFY2(done.last()[0].toString().isEmpty(),
           qPrintable(done.last()[0].toString()));
  QVERIFY(!login.refresh(&error));
  QCOMPARE(b.requests.size(), 1);
  QVERIFY(b.requests.first().startsWith("GET "));
  QVERIFY(login.authorize(flow, "client-A", "read", {}, false, &error));
  callback();
  QTRY_COMPARE(done.count(), 4);
  QVERIFY(!login.token().accessToken.isEmpty());
  auto other = login.discoveredFlow();
  other.authorizationUrl = b.base() + "/authorize";
  other.tokenUrl = b.base() + "/token";
  other.refreshUrl.clear();
  QVERIFY(login.authorize(other, "client-B", "read", {}, false, &error));
  QVERIFY(login.token().refreshToken.isEmpty());
  login.cancel();
  QVERIFY(!login.refresh(&error));
  QVERIFY(login.authorize(flow, "client-A", "read", {}, false, &error));
  callback();
  QTRY_COMPARE(done.count(), 6);
  QVERIFY(login.authorize(flow, "client-new", "read", {}, false, &error));
  QVERIFY(login.token().accessToken.isEmpty());
  login.cancel();
  QVERIFY(!login.refresh(&error));
  QVERIFY(login.authorize(flow, "client-A", "read", {}, false, &error));
  callback();
  QTRY_COMPARE(done.count(), 8);
  badDiscovery = true;
  QVERIFY(login.discover(b.base() + "/issuer/.well-known/openid-configuration",
                         {}, &error));
  QTRY_COMPARE(done.count(), 9);
  QVERIFY(!done.last()[0].toString().isEmpty());
  QVERIFY(login.token().accessToken.isEmpty());
  QVERIFY(!login.refresh(&error));
  flow.refreshUrl = "http://remote.example/refresh";
  QVERIFY(!login.authorize(flow, "client", "", {}, false, &error));
  for (const auto &request : b.requests)
    QVERIFY(!request.contains("refresh-A"));
}
void oauthAuthorizationParametersUnique() {
  oauth::Flow flow;
  flow.kind = "oauth2";
  flow.authorizationUrl =
      "https://provider.example/"
      "authorize?state=old&state=older&redirect_uri=https%3A%2F%2Fother."
      "example&code_challenge=old&code_challenge_method=plain&client_id=old&"
      "response_type=token&scope=old&tenant=chosen";
  const auto pending =
      oauth::begin(flow, "http://127.0.0.1:23456/oauth/callback");
  const QUrlQuery query(
      QUrl(oauth::authorizationUrl(pending, "new-client", "read")));
  for (const auto *key :
       {"state", "redirect_uri", "code_challenge", "code_challenge_method",
        "client_id", "response_type", "scope"})
    QCOMPARE(query.allQueryItemValues(key).size(), 1);
  QCOMPARE(query.queryItemValue("state"), pending.state);
  QCOMPARE(query.queryItemValue("redirect_uri", QUrl::FullyDecoded),
           pending.redirectUri);
  QCOMPARE(query.queryItemValue("code_challenge"), pending.challenge);
  QCOMPARE(query.queryItemValue("code_challenge_method"), QString("S256"));
  QCOMPARE(query.queryItemValue("client_id"), QString("new-client"));
  QCOMPARE(query.queryItemValue("response_type"), QString("code"));
  QCOMPARE(query.queryItemValue("tenant"), QString("chosen"));
  const QUrlQuery noScope(QUrl(oauth::authorizationUrl(pending, "client", "")));
  QVERIFY(!noScope.hasQueryItem("scope"));
}
void multipartCredentialsMaskedBeforeEncoding() {
  QSettings settings(data.filePath("multipart-audit.ini"),
                     QSettings::IniFormat);
  HttpProjectStore store(&settings);
  QString error;
  QJsonObject edit{
      {"bodyKind", 3},
      {"headers", QJsonArray{QJsonObject{{"key", "Content-Type"},
                                         {"value", "multipart/form-data"},
                                         {"enabled", true}}}},
      {"formBody", QJsonArray{QJsonObject{{"key", "password"},
                                          {"value", "PRIVATE_MULTIPART_VALUE"},
                                          {"enabled", true}}}}};
  QJsonObject request{
      {"schemaVersion", 1},
      {"kind", "http"},
      {"params",
       QJsonObject{{"url", "http://127.0.0.1:9/upload"}, {"method", "POST"}}},
      {"editor", edit}};
  const auto resolved = resolveHttpRequest(request, store, &error);
  QVERIFY2(!resolved.isEmpty(), qPrintable(error));
  QCOMPARE(resolved.value("credentialSamples")
               .toObject()
               .value("password")
               .toString(),
           QString("PRIVATE_MULTIPART_VALUE"));
  workflowUi::SecretSamples samples;
  workflowUi::collectSecrets(resolved, samples);
  const auto echo =
      workflowUi::redact(QJsonObject{{"echo", "PRIVATE_MULTIPART_VALUE"}}, {},
                         samples)
          .toObject();
  QVERIFY(!echo.value("echo").toString().contains("PRIVATE_MULTIPART_VALUE"));
  QVERIFY(workflowUi::redact(resolved, {}, samples)
              .toObject()
              .value("bodyBase64") != resolved.value("bodyBase64"));
  auto rows = edit.value("formBody").toArray();
  auto row = rows[0].toObject();
  row["value"] = QStringLiteral("[已遮蔽]");
  rows[0] = row;
  edit["formBody"] = rows;
  request["editor"] = edit;
  QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
  QVERIFY(error.contains(QStringLiteral("遮蔽")));
  QVERIFY(store.setProjectVariables(
      QJsonArray{QJsonObject{{"name", "masked"},
                             {"value", QStringLiteral("[已遮蔽]")},
                             {"secret", true}}},
      &error));
  row["value"] = "{{masked}}";
  rows[0] = row;
  edit["formBody"] = rows;
  request["editor"] = edit;
  QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
  QVERIFY(error.contains(QStringLiteral("遮蔽")));
  row["kind"] = "file";
  row["value"] = QStringLiteral("[已遮蔽]");
  rows[0] = row;
  edit["formBody"] = rows;
  request["editor"] = edit;
  QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
  QVERIFY(error.contains(QStringLiteral("遮蔽")));
}
void sensitiveSchemaConstantsMasked() {
  const QJsonObject secret{{"type", "string"},
                           {"minLength", 2},
                           {"const", "PRIVATE_CONST"},
                           {"enum", QJsonArray{"PRIVATE_ENUM"}},
                           {"default", "PRIVATE_DEFAULT"}};
  const QJsonObject schema{
      {"type", "object"},
      {"properties",
       QJsonObject{
           {"password", secret},
           {"api_key", QJsonObject{{"allOf", QJsonArray{secret}}}},
           {"secret_flag", QJsonObject{{"type", "boolean"}, {"const", true}}},
           {"password_blocked", false},
           {"public", QJsonObject{{"const", "public-value"}}}}}};
  const auto safe = openapi::safeMetadata(schema);
  const auto bytes = QJsonDocument(safe.toObject()).toJson();
  QVERIFY(!bytes.contains("PRIVATE_"));
  const auto properties = safe.toObject().value("properties").toObject();
  const auto password = properties.value("password").toObject();
  QCOMPARE(password.value("type"), QJsonValue("string"));
  QVERIFY(!password.contains("const"));
  QVERIFY(!password.contains("enum"));
  QVERIFY(password.value("x-portbridge-redacted-constraints")
              .toArray()
              .contains("const"));
  QCOMPARE(properties.value("secret_flag").toObject().value("type"),
           QJsonValue("boolean"));
  QCOMPARE(properties.value("password_blocked"), QJsonValue(false));
  QVERIFY(!openapi::unsupportedSchemaKeywords(safe).isEmpty());
  QVERIFY(openapi::validateSchemaInstance(
              QJsonObject{{"password", "actual-user-value"},
                          {"secret_flag", false},
                          {"public", "public-value"}},
              safe)
              .isEmpty());
  QVERIFY(!openapi::validateSchemaInstance(QJsonObject{{"password", "x"}}, safe)
               .isEmpty());
  QVERIFY(!openapi::validateSchemaInstance(
               QJsonObject{{"secret_flag", "false"}}, safe)
               .isEmpty());
  QCOMPARE(openapi::safeMetadata(safe), safe);
  const QJsonObject parameter{
      {"name", "api_key"}, {"in", "query"}, {"schema", secret}};
  QVERIFY(!QJsonDocument(openapi::safeMetadata(parameter).toObject())
               .toJson()
               .contains("PRIVATE_"));
  QJsonObject operation{
      {"parameters", QJsonArray{parameter}},
      {"requestBody",
       QJsonObject{
           {"content", QJsonObject{{"application/json",
                                    QJsonObject{{"schema", schema}}}}}}},
      {"responses", QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}};
  const QJsonObject document{
      {"openapi", "3.2.0"},
      {"info", QJsonObject{{"title", "private schema"}, {"version", "1"}}},
      {"paths", QJsonObject{{"/x", QJsonObject{{"post", operation}}}}}};
  const auto parsed = openapi::parse(QJsonDocument(document).toJson());
  QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
  QVERIFY(parsed.operations.first().warnings.join(' ').contains(
      QStringLiteral("服务端验证")));
  QVERIFY(!QJsonDocument(parsed.operations.first().documentation)
               .toJson()
               .contains("PRIVATE_"));
  QVERIFY(!QJsonDocument(QJsonObject{{"rows", parsed.operations.first().query}})
               .toJson()
               .contains("PRIVATE_"));
  QString error;
  openapi::ImportOptions options;
  options.baseUrl = "http://localhost:8000";
  options.projectName = "private schema regression";
  const auto project = openapi::project(parsed, {0}, options, &error);
  QVERIFY2(!project.isEmpty(), qPrintable(error));
  QVERIFY(!QJsonDocument(project).toJson().contains("PRIVATE_"));
}
void mergePolicyValidationAndNativeDefaults() {
  QSettings settings(data.filePath("merge-audit.ini"), QSettings::IniFormat);
  HttpProjectStore store(&settings);
  QString error;
  auto local = imported("http://localhost:8000")
                   .value("requests")
                   .toArray()
                   .first()
                   .toObject();
  local["id"] = "local-audit";
  local["projectId"] = store.projectId();
  local["name"] = "local name";
  QVERIFY2(store.setRequests(QJsonArray{local}, &error), qPrintable(error));
  auto remote = local;
  remote["name"] = "remote name";
  auto params = remote.value("params").toObject();
  params["url"] = "http://localhost:8000/moved";
  remote["params"] = params;
  auto edit = remote.value("editor").toObject();
  edit["baseUrl"] = "http://localhost:8000/moved";
  remote["editor"] = edit;
  auto doc = remote.value("documentation").toObject();
  doc["path"] = "/moved";
  remote["documentation"] = doc;
  QJsonObject incoming{
      {"schemaVersion", 2},
      {"type", "portbridge-http-project"},
      {"requests", QJsonArray{remote}},
      {"backendApiMergeOptions",
       QJsonObject{{"matchOperationId", true}, {"address", "invalid-mode"}}}};
  const auto before = store.requests();
  const auto revision = store.revision();
  QVERIFY(
      !openapi::mergePlan(before, store.projectId(), incoming).error.isEmpty());
  QVERIFY(!store.mergeBackendApi(incoming, store.projectId(),
                                 store.environmentId(), revision, &error));
  QCOMPARE(store.requests(), before);
  QCOMPARE(store.revision(), revision);
  for (const auto &bad : QJsonArray{false, 42, QJsonObject{{"address", false}},
                                    QJsonObject{{"matchOperationId", "true"}},
                                    QJsonObject{{"unknown", "remote"}}}) {
    incoming["backendApiMergeOptions"] = bad;
    QVERIFY(!openapi::mergePlan(before, store.projectId(), incoming)
                 .error.isEmpty());
  }
  // Same identity exercises keep/remote without the independent move opt-in.
  remote["documentation"] = local.value("documentation");
  incoming["requests"] = QJsonArray{remote};
  incoming["backendApiMergeOptions"] =
      QJsonObject{{"name", "remote"}, {"address", "remote"}};
  QWidget parent;
  bool sawKeep = false;
  QTimer::singleShot(30, &parent, [&] {
    auto *dialog = parent.findChild<QDialog *>("backendApiMergeDialog");
    if (!dialog)
      return;
    const auto *choice =
        dialog->findChild<QComboBox *>("backendApiMergePolicy-address");
    sawKeep = choice && choice->currentData() == "keep";
    dialog->findChild<QPushButton *>("backendApiMergeApply")->click();
  });
  QVERIFY2(confirmBackendApiMerge(&parent, &store, incoming, &error),
           qPrintable(error));
  QVERIFY(sawKeep);
  QCOMPARE(store.requests().first().toObject().value("params"),
           local.value("params"));
  QCOMPARE(store.requests().first().toObject().value("name"),
           local.value("name"));
  QTimer::singleShot(30, &parent, [&] {
    auto *dialog = parent.findChild<QDialog *>("backendApiMergeDialog");
    if (!dialog)
      return;
    for (const auto *group : {"address", "name"}) {
      auto *choice = dialog->findChild<QComboBox *>(
          QString("backendApiMergePolicy-") + group);
      choice->setCurrentIndex(choice->findData("remote"));
    }
    dialog->findChild<QPushButton *>("backendApiMergeApply")->click();
  });
  QVERIFY2(confirmBackendApiMerge(&parent, &store, incoming, &error),
           qPrintable(error));
  QCOMPARE(store.requests().first().toObject().value("params"),
           remote.value("params"));
  QCOMPARE(store.requests().first().toObject().value("editor").toObject().value(
               "baseUrl"),
           edit.value("baseUrl"));
  QCOMPARE(store.requests().first().toObject().value("name"),
           remote.value("name"));
}
void swaggerCollectionFormats() {
  QSettings settings(data.filePath("swagger-audit.ini"), QSettings::IniFormat);
  HttpProjectStore store(&settings);
  QString error;
  const QList<QPair<QString, QString>> formats{
      {"csv", "1,2"},  {"", "1,2"},      {"ssv", "1 2"},
      {"tsv", "1\t2"}, {"pipes", "1|2"}, {"multi", ""}};
  for (const auto &format : formats) {
    QJsonObject parameter{{"name", "ids"},
                          {"in", "query"},
                          {"type", "array"},
                          {"items", QJsonObject{{"type", "integer"}}}};
    if (!format.first.isEmpty())
      parameter["collectionFormat"] = format.first;
    QJsonObject operation{
        {"parameters", QJsonArray{parameter}},
        {"responses",
         QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}};
    QJsonObject document{
        {"swagger", "2.0"},
        {"info", QJsonObject{{"title", "formats"}, {"version", "1"}}},
        {"paths", QJsonObject{{"/x", QJsonObject{{"get", operation}}}}}};
    auto parsed = openapi::parse(QJsonDocument(document).toJson());
    QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
    QVERIFY(parsed.operations.first().importable);
    auto row = parsed.operations.first().query.first().toObject();
    row["value"] = "[1,2]";
    row["enabled"] = true;
    QJsonObject request{{"schemaVersion", 1},
                        {"kind", "http"},
                        {"params", QJsonObject{{"url", "http://127.0.0.1:9/x"},
                                               {"method", "GET"}}},
                        {"editor", QJsonObject{{"query", QJsonArray{row}}}}};
    const auto resolved = resolveHttpRequest(request, store, &error);
    QVERIFY2(!resolved.isEmpty(), qPrintable(error));
    const QUrlQuery query(QUrl(resolved.value("url").toString()));
    if (format.first == "multi")
      QCOMPARE(query.allQueryItemValues("ids", QUrl::FullyDecoded),
               QStringList({"1", "2"}));
    else
      QCOMPARE(query.queryItemValue("ids", QUrl::FullyDecoded), format.second);
    if (format.first != "multi") {
      parameter["in"] = "header";
      operation["parameters"] = QJsonArray{parameter};
      document["paths"] = QJsonObject{{"/x", QJsonObject{{"get", operation}}}};
      parsed = openapi::parse(QJsonDocument(document).toJson());
      row = parsed.operations.first().headers.first().toObject();
      row["value"] = "[1,2]";
      row["enabled"] = true;
      request["editor"] = QJsonObject{{"headers", QJsonArray{row}}};
      const auto header = resolveHttpRequest(request, store, &error);
      QVERIFY2(!header.isEmpty(), qPrintable(error));
      QCOMPARE(header.value("headers").toObject().value("ids").toString(),
               format.second);
    }
  }
}
void multipleOfDecimalPrecisionAndMediaTypes() {
  for (const auto number : {10000000000.5, -10000000000.5, 0.5, 1.0000000001})
    QVERIFY(
        !openapi::validateSchemaInstance(number, QJsonObject{{"multipleOf", 1}})
             .isEmpty());
  for (const auto number : {10000000000.0, -10000000000.0, 0.0})
    QVERIFY(
        openapi::validateSchemaInstance(number, QJsonObject{{"multipleOf", 1}})
            .isEmpty());
  for (const auto number : {0.3, 0.6, -0.3, 10000000000.5})
    QVERIFY(openapi::validateSchemaInstance(number,
                                            QJsonObject{{"multipleOf", 0.1}})
                .isEmpty());
  QVERIFY(
      !openapi::validateSchemaInstance(0.31, QJsonObject{{"multipleOf", 0.1}})
           .isEmpty());
  QVERIFY(openapi::validateSchemaInstance(1e100,
                                          QJsonObject{{"multipleOf", 1e-100}})
              .isEmpty());
  QVERIFY(
      !openapi::validateSchemaInstance(1, QJsonObject{{"multipleOf", 1e100}})
           .isEmpty());
  QVERIFY(!openapi::validateSchemaInstance(1, QJsonObject{{"multipleOf", 0}})
               .isEmpty());
  const auto large =
      QJsonDocument::fromJson("[9223372036854775807]").array().first();
  QVERIFY(openapi::validateSchemaInstance(large, QJsonObject{{"multipleOf", 1}})
              .isEmpty());
  QVERIFY(
      !openapi::validateSchemaInstance(large, QJsonObject{{"multipleOf", 2}})
           .isEmpty());
  QSettings settings(data.filePath("media-audit.ini"), QSettings::IniFormat);
  HttpProjectStore store(&settings);
  QString error;
  const QJsonObject model{{"type", "object"}, {"required", QJsonArray{"id"}}};
  QJsonObject content{{"application/json", QJsonObject{{"schema", model}}}};
  QJsonObject edit{{"bodyKind", 2}, {"body", "{}"}};
  QJsonObject request{
      {"schemaVersion", 1},
      {"kind", "http"},
      {"params",
       QJsonObject{{"url", "http://127.0.0.1:9/x"}, {"method", "POST"}}},
      {"editor", edit},
      {"documentation",
       QJsonObject{{"requestBody", QJsonObject{{"content", content}}}}}};
  QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
  edit["headers"] =
      QJsonArray{QJsonObject{{"key", "Content-Type"},
                             {"value", "application/vnd.test+json"},
                             {"enabled", true}}};
  request["editor"] = edit;
  QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
  QVERIFY(error.contains(QStringLiteral("未在接口定义中声明")));
  content["application/vnd.test+json"] = QJsonObject{{"schema", model}};
  request["documentation"] =
      QJsonObject{{"requestBody", QJsonObject{{"content", content}}}};
  QVERIFY(resolveHttpRequest(request, store, &error).isEmpty());
  QVERIFY(error.contains("id"));
  edit["body"] = "{\"id\":42}";
  request["editor"] = edit;
  QVERIFY2(!resolveHttpRequest(request, store, &error).isEmpty(),
           qPrintable(error));
  request.remove("documentation");
  edit["body"] = "{}";
  request["editor"] = edit;
  QVERIFY2(!resolveHttpRequest(request, store, &error).isEmpty(),
           qPrintable(error));
}
void syncIntervalEditorRequiresPause() {
  Server server;
  server.response = [](const QByteArray &) { return ok(definition()); };
  QSettings settings(data.filePath("sync-interval-audit.ini"),
                     QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  QString error;
  QVERIFY(page.importBackendApiProject(imported(server.base()), &error));
  showBackendApiSync(&page, page.projectStore(), page.backendApiSession(),
                     [](const QJsonObject &, QString *) { return false; });
  auto *dialog = page.findChild<QDialog *>("backendApiSyncDialog");
  QVERIFY(dialog);
  auto *minutes = dialog->findChild<QSpinBox *>("backendApiSyncMinutes");
  QVERIFY(minutes);
  auto *start = dialog->findChild<QPushButton *>("backendApiSyncStart");
  auto *stop = dialog->findChild<QPushButton *>("backendApiSyncStop");
  auto *controller = dialog->findChild<BackendApiSyncController *>();
  QVERIFY(controller);
  minutes->setValue(1);
  QVERIFY(minutes->isEnabled());
  start->click();
  QVERIFY(controller->active());
  QVERIFY(!minutes->isEnabled());
  QTRY_COMPARE(server.requests.size(), 1);
  QTRY_VERIFY(!page.backendApiSession()->active());
  stop->click();
  QVERIFY(!controller->active());
  QVERIFY(minutes->isEnabled());
  minutes->setValue(1440);
  start->click();
  QVERIFY(!minutes->isEnabled());
  QTRY_COMPARE(server.requests.size(), 2);
  for (const auto &request : server.requests)
    QVERIFY(request.startsWith("GET /openapi.json "));
  dialog->reject();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}
