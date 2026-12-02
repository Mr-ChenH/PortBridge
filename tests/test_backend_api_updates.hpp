void apiKeyIdentifiersSurviveImportAndPersistence() {
  Server server;
  for (const auto &entry : QList<QPair<QString, QString>>{
           {"header", "X-API-Key"}, {"header", "Authorization"},
           {"query", "api_key"}}) {
    const QJsonObject scheme{{"type", "apiKey"}, {"in", entry.first},
                             {"name", entry.second}};
    const QJsonObject root{{"openapi", "3.1.0"},
        {"info", QJsonObject{{"title", "ApiKey identifiers"}, {"version", "1"}}},
        {"components", QJsonObject{{"securitySchemes", QJsonObject{{"ApiKeyAuth", scheme}}}}},
        {"security", QJsonArray{QJsonObject{{"ApiKeyAuth", QJsonArray{}}}}},
        {"paths", QJsonObject{{"/echo", QJsonObject{{"get", QJsonObject{
            {"responses", QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}}}}}}}};
    const auto parsed = openapi::parse(QJsonDocument(root).toJson(), server.base() + "/definition");
    QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
    const auto tableName = entry.first == "header" ? "headers" : "query";
    const auto widgetName = entry.first == "header" ? "protocolHeaders" : "protocolQuery";
    QString error;
    const auto incoming = projectDoc(parsed, 0, server.base());
    auto request = incoming.value("requests").toArray().first().toObject();
    auto safe = httpTemplate::safeRequest(request);
    QCOMPARE(safe.value("editor").toObject().value(tableName).toArray().first().toObject().value("key").toString(), entry.second);
    QCOMPARE(safe.value("editor").toObject().value(tableName).toArray().first().toObject().value("value").toString(), QString("{{api_key}}"));
    // Real literal values remain masked; only the protocol identifier survives.
    auto editor = request.value("editor").toObject();
    auto rows = editor.value(tableName).toArray();
    auto row = rows[0].toObject();
    row["value"] = "literal-private-api-key";
    rows[0] = row;
    editor[tableName] = rows;
    request["editor"] = editor;
    safe = httpTemplate::safeRequest(request);
    QCOMPARE(safe.value("editor").toObject().value(tableName).toArray().first().toObject().value("key").toString(), entry.second);
    QVERIFY(!QJsonDocument(safe).toJson().contains("literal-private-api-key"));
    QTemporaryDir dir;
    QSettings settings(dir.filePath("header.ini"), QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    QVERIFY2(page.importBackendApiProject(incoming, &error), qPrintable(error));
    auto stored = page.projectStore()->requests().first().toObject();
    QCOMPARE(stored.value("editor").toObject().value(tableName).toArray().first().toObject().value("key").toString(), entry.second);
    QVERIFY(page.loadDraft(stored, &error));
    auto *table = get<QTableWidget>(page, widgetName);
    QCOMPARE(table->item(0, 1)->text(), entry.second);
    QCOMPARE(table->item(0, 2)->text(), QString("{{api_key}}"));
    const QJsonArray variables{QJsonObject{{"name", "base_url"}, {"value", server.base()}},
        QJsonObject{{"name", "api_key"}, {"value", "wire-private-api-key"}, {"secret", true}}};
    QVERIFY(page.projectStore()->setEnvironmentVariables(variables, &error));
    const auto execution = page.requestParameters(&error);
    QVERIFY2(!execution.isEmpty(), qPrintable(error));
    if (entry.first == "header")
      QCOMPARE(execution.value("headers").toObject().value(entry.second).toString(), QString("wire-private-api-key"));
    else
      QVERIFY(execution.value("url").toString().contains("api_key=wire-private-api-key"));
    QVERIFY(page.saveDraft(&error));
    stored = page.projectStore()->requests().first().toObject();
    QCOMPARE(stored.value("editor").toObject().value(tableName).toArray().first().toObject().value("key").toString(), entry.second);
    QVERIFY(!settings.value("manual/httpProjectsV2").toByteArray().contains("wire-private-api-key"));
    ProtocolDebugPage reopened(ProtocolDebugSession::Mode::Http, &settings);
    QVERIFY(reopened.loadDraft(stored, &error));
    QCOMPARE(get<QTableWidget>(reopened, widgetName)->item(0, 1)->text(), entry.second);
  }
  QVERIFY(server.targets.isEmpty());
}
void workbenchRejectedLeafRestoresSelection() {
  Server server;
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("rejected-leaf.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  page.resize(1440, 1000);
  page.show();
  QString error;
  QVERIFY(page.createSavedRequest("Good current request",
                                  server.base() + "/good", &error));
  const auto good = page.exportDraft(&error);
  const auto goodId = good.value("id").toString();
  auto bad = good;
  bad["id"] = "bad-timeout";
  bad["name"] = "Bad editor timeout";
  auto params = bad.value("params").toObject();
  params["timeoutMs"] = 60001; // Store accepts this; editor rejects it.
  bad["params"] = params;
  auto *store = page.projectStore();
  QVERIFY2(store->setRequests({good, bad}, &error), qPrintable(error));
  QVERIFY(page.loadDraft(good, &error));
  auto *tree = get<HttpRequestLibrary>(page, "protocolLibrary");
  auto *search = get<QLineEdit>(page, "protocolLibrarySearch");
  auto leaf = [&](const QString &id) {
    for (int f = 0; f < tree->model()->rowCount(); ++f) {
      const auto folder = tree->model()->index(f, 0);
      for (int r = 0; r < tree->model()->rowCount(folder); ++r) {
        const auto index = tree->model()->index(r, 0, folder);
        if (index.data(HttpRequestLibrary::RequestIdRole).toString() == id)
          return index;
      }
    }
    return QModelIndex();
  };
  const auto original = page.exportDraft(&error);
  const auto stored = store->requests();
  const auto runtime = store->runtimeVariables();
  auto verifyPreserved = [&] {
    QCOMPARE(tree->currentRequestId(), goodId);
    QCOMPARE(page.property("httpCurrentRequestId").toString(), goodId);
    QCOMPARE(get<QLabel>(page, "protocolTitle")->text(),
             good.value("name").toString());
    QCOMPARE(page.exportDraft(&error), original);
    QCOMPARE(store->requests(), stored);
    QCOMPARE(store->runtimeVariables(), runtime);
    QVERIFY(!page.dirty());
    QVERIFY(server.targets.isEmpty());
  };
  tree->expand(leaf("bad-timeout").parent());
  QCoreApplication::processEvents();
  QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                    tree->visualRect(leaf("bad-timeout")).center());
  verifyPreserved();
  QCOMPARE(
      tree->currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(),
      goodId);
  QVERIFY(get<QLabel>(page, "protocolWarning")
              ->text()
              .contains(QStringLiteral("超时")));
  tree->setCurrentIndex(leaf("bad-timeout"));
  QTest::keyClick(tree, Qt::Key_Return);
  verifyPreserved();
  search->setText("Bad editor");
  QCOMPARE(tree->requestCount(), 1);
  tree->setCurrentIndex(leaf("bad-timeout"));
  QTest::keyClick(tree, Qt::Key_Return);
  verifyPreserved();
  QVERIFY(!tree->currentIndex()
               .isValid()); // A is hidden, never highlight rejected B.
  search->clear();
  QCOMPARE(
      tree->currentIndex().data(HttpRequestLibrary::RequestIdRole).toString(),
      goodId);
  auto missing = good;
  missing["id"] = "missing-leaf";
  missing["name"] = "Missing catalogue request";
  tree->setRequests({good, bad, missing}, store->projectId());
  tree->expand(leaf("missing-leaf").parent());
  QCoreApplication::processEvents();
  QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                    tree->visualRect(leaf("missing-leaf")).center());
  verifyPreserved();
  QVERIFY(get<QLabel>(page, "protocolWarning")
              ->text()
              .contains(QStringLiteral("已不存在")));
  QVERIFY(page.session()->entries().isEmpty());
}
void workbenchFileExamplesPreserveUploadSelection() {
  Server server;
  QTemporaryDir tmp;
  const auto examplePath = tmp.filePath("external-example-sentinel.bin");
  const auto selectedPath = tmp.filePath("explicit-user-selection.bin");
  for (const auto &path : {examplePath, selectedPath}) {
    QFile sentinel(path);
    QVERIFY(sentinel.open(QIODevice::WriteOnly));
    QCOMPARE(sentinel.write("UPLOAD_READ_SENTINEL"), qint64(20));
  }
  for (bool legacy : {false, true}) {
    QJsonObject root;
    if (legacy) {
      root =
          QJsonDocument::fromJson(
              QByteArray(
                  R"({"swagger":"2.0","info":{"title":"Upload examples","version":"1"},"paths":{"/upload":{"post":{"consumes":["multipart/form-data"],"parameters":[{"name":"q","in":"query","type":"string","example":"safe-query"},{"name":"upload","in":"formData","type":"file"},{"name":"note","in":"formData","type":"string","example":"safe-note"}],"responses":{"200":{"description":"ok"}}}}}})"))
              .object();
      auto paths = root.value("paths").toObject();
      auto upload = paths.value("/upload").toObject();
      auto post = upload.value("post").toObject();
      auto parameters = post.value("parameters").toArray();
      auto file = parameters[1].toObject();
      file["example"] = examplePath;
      file["default"] = examplePath;
      parameters[1] = file;
      post["parameters"] = parameters;
      upload["post"] = post;
      paths["/upload"] = upload;
      root["paths"] = paths;
    } else {
      root =
          QJsonDocument::fromJson(
              QByteArray(
                  R"({"openapi":"3.1.0","info":{"title":"Upload examples","version":"1"},"paths":{"/upload":{"post":{"parameters":[{"name":"q","in":"query","schema":{"type":"string"},"example":"safe-query"}],"requestBody":{"content":{"multipart/form-data":{"schema":{"type":"object","properties":{"upload":{"type":"string","format":"binary"},"note":{"type":"string","example":"safe-note"}}}}}},"responses":{"200":{"description":"ok"}}}}}})"))
              .object();
      auto paths = root.value("paths").toObject();
      auto upload = paths.value("/upload").toObject();
      auto post = upload.value("post").toObject();
      auto body = post.value("requestBody").toObject();
      auto content = body.value("content").toObject();
      auto media = content.value("multipart/form-data").toObject();
      auto schema = media.value("schema").toObject();
      auto properties = schema.value("properties").toObject();
      auto binary = properties.value("upload").toObject();
      binary["example"] = examplePath;
      binary["default"] = examplePath;
      properties["upload"] = binary;
      schema["properties"] = properties;
      media["schema"] = schema;
      content["multipart/form-data"] = media;
      body["content"] = content;
      post["requestBody"] = body;
      upload["post"] = post;
      paths["/upload"] = upload;
      root["paths"] = paths;
    }
    const auto parsed = openapi::parse(QJsonDocument(root).toJson());
    QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
    QVERIFY(parsed.operations.first().importable);
    QSettings settings(
        tmp.filePath(legacy ? "legacy-upload.ini" : "upload.ini"),
        QSettings::IniFormat);
    ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
    page.show();
    QString error;
    QVERIFY2(page.importBackendApiProject(projectDoc(parsed, 0, server.base()),
                                          &error),
             qPrintable(error));
    auto *form = get<QTableWidget>(page, "protocolFormBody");
    auto *query = get<QTableWidget>(page, "protocolQuery");
    int fileRow = -1, textRow = -1;
    for (int r = 0; r < form->rowCount(); ++r) {
      if (form->item(r, 1)->text() == "upload")
        fileRow = r;
      if (form->item(r, 1)->text() == "note")
        textRow = r;
    }
    QVERIFY(fileRow >= 0);
    QVERIFY(textRow >= 0);
    const auto fileMetadata =
        QJsonDocument::fromJson(
            form->item(fileRow, 1)->data(Qt::UserRole).toByteArray())
            .object();
    QCOMPARE(fileMetadata.value("kind").toString(), QString("file"));
    const auto stored = page.projectStore()->requests();
    const auto runtime = page.projectStore()->runtimeVariables();
    for (bool replace : {false, true})
      for (const auto &path : {QString(), selectedPath}) {
        form->item(fileRow, 2)->setText(path);
        form->item(textRow, 2)->setText(replace ? "local-note" : "");
        query->item(0, 2)->setText(replace ? "local-query" : "");
        QTimer::singleShot(0, &page, [&page, replace] {
          auto *dialog =
              get<QMessageBox>(page, "httpDocumentExampleConfirmation");
          const auto role =
              replace ? QMessageBox::DestructiveRole : QMessageBox::AcceptRole;
          for (auto *button : dialog->buttons())
            if (dialog->buttonRole(button) == role) {
              button->click();
              return;
            }
          QFAIL("Example confirmation choice missing");
        });
        auto *apply = get<QPushButton>(page, "httpApplyDocumentExample");
        QVERIFY(apply->isEnabled());
        apply->click();
        QCOMPARE(form->item(fileRow, 2)->text(), path);
        QCOMPARE(form->item(textRow, 2)->text(), QString("safe-note"));
        QCOMPARE(query->item(0, 2)->text(), QString("safe-query"));
        QCOMPARE(page.projectStore()->requests(), stored);
        QCOMPARE(page.projectStore()->runtimeVariables(), runtime);
        QVERIFY(server.targets.isEmpty());
        QVERIFY(page.session()->requestSnapshot().isEmpty());
        QVERIFY(page.session()->entries().isEmpty());
      }
    // Fill-empty preserves nonempty user text too, without resolving uploads.
    form->item(textRow, 2)->setText("explicit-note");
    get<HttpDocumentationView>(page, "httpRequestDocumentation")
        ->applyExamples(false);
    QCOMPARE(form->item(textRow, 2)->text(), QString("explicit-note"));
    QCOMPARE(form->item(fileRow, 2)->text(), selectedPath);
    auto *documentation =
        get<HttpDocumentationView>(page, "httpRequestDocumentation");
    auto metadata = documentation->documentation();
    metadata["parameters"] = QJsonArray{};
    metadata["bodyExample"] = QStringLiteral("[已遮蔽]");
    metadata["formExamples"] = QJsonArray{
        QJsonObject{{"key", "note"}, {"example", "[结构过深]"}},
        QJsonObject{
            {"key", "upload"}, {"kind", "file"}, {"example", examplePath}}};
    documentation->setDocumentation(metadata);
    documentation->applyExamples(true);
    QCOMPARE(form->item(textRow, 2)->text(), QString("explicit-note"));
    QCOMPARE(form->item(fileRow, 2)->text(), selectedPath);
    auto examples = metadata.value("formExamples").toArray();
    auto textExample = examples[0].toObject();
    textExample["example"] = "{{message}}";
    examples[0] = textExample;
    metadata["formExamples"] = examples;
    documentation->setDocumentation(metadata);
    documentation->applyExamples(true);
    QCOMPARE(form->item(textRow, 2)->text(), QString("{{message}}"));
    QCOMPARE(form->item(fileRow, 2)->text(), selectedPath);
    QCOMPARE(page.projectStore()->requests(), stored);
    QCOMPARE(page.projectStore()->runtimeVariables(), runtime);
    QVERIFY(server.targets.isEmpty());
    QVERIFY(page.session()->requestSnapshot().isEmpty());
  }
}
void workbenchSelectedFailureCancelAndOmittedStatus() {
  Server server;
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("selected-status.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  page.resize(1440, 1000);
  page.show();
  QString error;
  QVERIFY(page.createSavedRequest("Historical status request",
                                  server.base() + "/status", &error));
  const auto environment =
      page.projectStore()->environment().value("name").toString();
  QTcpServer unusedPort;
  QVERIFY(unusedPort.listen(QHostAddress::LocalHost, 0));
  const auto closedPort = unusedPort.serverPort();
  unusedPort.close();
  auto *url = get<QLineEdit>(page, "protocolUrl");
  url->setText(QString("http://127.0.0.1:%1/error").arg(closedPort));
  page.triggerSend();
  QTRY_VERIFY_WITH_TIMEOUT(!page.session()->active(), 3000);
  QVERIFY(!page.session()->lastError().isEmpty());
  url->setText(server.base() + "/cancel");
  server.hold = true;
  page.triggerSend();
  QTRY_COMPARE_WITH_TIMEOUT(server.targets.size(), 1, 3000);
  page.session()->cancel();
  server.hold = false;
  url->setText(server.base() + "/success");
  page.triggerSend();
  QTRY_VERIFY_WITH_TIMEOUT(
      !page.session()->active() && server.targets.size() == 2, 3000);
  QCOMPARE(page.session()->latestResponse().value("status").toInt(), 200);
  get<QToolButton>(page, "httpHistoryToggle")->setChecked(true);
  auto *history = get<QTableView>(page, "protocolHistory");
  QTRY_COMPARE(history->model()->rowCount(), 3);
  const auto epoch = page.session()->epoch();
  for (int row : {0, 1}) {
    history->setCurrentIndex(history->model()->index(row, 0));
    const auto marker =
        row == 0 ? QStringLiteral("失败") : QStringLiteral("已取消");
    auto verifySelected = [&] {
      const auto header = get<QLabel>(page, "protocolStatus")->text();
      QVERIFY(header.contains(marker));
      QVERIFY(!header.contains("HTTP 200"));
      QVERIFY(!header.contains("Body"));
      QVERIFY(get<QPlainTextEdit>(page, "protocolResponseBody")
                  ->toPlainText()
                  .contains(row == 0 ? page.session()->entries()[0].detail
                                     : QStringLiteral("已取消")));
      QVERIFY(get<QLabel>(page, "httpResponseRecordContext")
                  ->text()
                  .contains(environment));
      QVERIFY(get<QPlainTextEdit>(page, "protocolSentRequest")
                  ->toPlainText()
                  .contains(QStringLiteral("仅保留最近一次")));
      QCOMPARE(server.targets.size(), 2);
      QCOMPARE(page.session()->epoch(), epoch);
    };
    verifySelected();
    page.setDarkTheme(
        false); // controls() and refresh() must retain the selected state.
    verifySelected();
    page.setDarkTheme(true);
    verifySelected();
  }
  // A real oversized retained response becomes metadata only under the existing
  // 16MiB history budget, while the next operation remains fully available.
  server.document =
      QJsonDocument(QJsonObject{{"padding", QString(2 * 1024 * 1024, 'x')}})
          .toJson(QJsonDocument::Compact);
  get<QSpinBox>(page, "protocolCapacity")->setValue(8192);
  url->setText(server.base() + "/large-history");
  page.triggerSend();
  QTRY_VERIFY_WITH_TIMEOUT(
      !page.session()->active() && server.targets.size() == 3, 5000);
  QVERIFY(page.session()->omitted() > 0);
  server.document = "{\"ok\":true}";
  url->setText(server.base() + "/later-success");
  page.triggerSend();
  QTRY_VERIFY_WITH_TIMEOUT(
      !page.session()->active() && server.targets.size() == 4, 3000);
  QTRY_COMPARE(history->model()->rowCount(), page.session()->entries().size());
  int omitted = -1;
  for (int i = 0; i < page.session()->entries().size(); ++i) {
    const auto &entry = page.session()->entries()[i];
    if (entry.direction == "HTTP" && entry.response.isEmpty() &&
        entry.operationId != page.session()->latestOperation())
      omitted = i;
  }
  QVERIFY(omitted >= 0);
  history->setCurrentIndex(history->model()->index(omitted, 0));
  QVERIFY(get<QLabel>(page, "protocolStatus")
              ->text()
              .contains(QStringLiteral("未保留")));
  QVERIFY(!get<QLabel>(page, "protocolStatus")->text().contains("HTTP 200"));
  QVERIFY(get<QPlainTextEdit>(page, "protocolResponseBody")
              ->toPlainText()
              .contains(QStringLiteral("未保留")));
  QVERIFY(get<QPlainTextEdit>(page, "protocolSentRequest")
              ->toPlainText()
              .contains(QStringLiteral("仅保留最近一次")));
  page.setDarkTheme(false);
  QVERIFY(get<QLabel>(page, "protocolStatus")
              ->text()
              .contains(QStringLiteral("未保留")));
  QCOMPARE(server.targets.size(), 4);
}
void workbenchMainWindowShortcutRouting() {
  QTest::failOnWarning(QRegularExpression(QStringLiteral(".*[Aa]mbiguous.*")));
  Server server;
  SessionController controller;
  MainWindow window(&controller);
  window.resize(1440, 1000);
  window.show();
  window.activateWindow();
  get<QPushButton>(window, "httpWorkspaceMode")->click();
  auto *page = get<ProtocolDebugPage>(window, "httpDebugPage");
  const auto parsed = openapi::parse(QByteArray(
      R"({"openapi":"3.1.0","info":{"title":"Shortcuts","version":"1"},"paths":{"/first":{"get":{"summary":"First shortcut request","responses":{"200":{"description":"ok"}}}},"/second":{"get":{"summary":"Second shortcut request","responses":{"200":{"description":"ok"}}}}}})"));
  QVERIFY(parsed.error.isEmpty());
  openapi::ImportOptions options;
  options.projectName = "Shortcuts";
  options.baseUrl = server.base();
  QString error;
  QVERIFY2(page->importBackendApiProject(
               openapi::project(parsed, {0, 1}, options, &error), &error),
           qPrintable(error));
  auto *modes = get<QStackedWidget>(*page, "httpWorkspaceModes");
  QCOMPARE(modes->currentIndex(), 0);
  const bool hasNativeFocus =
      QGuiApplication::platformName() != QStringLiteral("offscreen");
  // Offscreen can deliver keys without a native focus widget. Keep every
  // routing/state/network assertion, and require focus identity on native Qt.
  int sendRegistrations = 0;
  QAction *sendAction = nullptr;
  for (auto *action : window.findChildren<QAction *>())
    if (action->shortcut() == QKeySequence("Ctrl+Return")) {
      ++sendRegistrations;
      sendAction = action;
    }
  for (const auto *shortcut : window.findChildren<QShortcut *>())
    if (shortcut->key() == QKeySequence("Ctrl+Return"))
      ++sendRegistrations;
  QCOMPARE(sendRegistrations, 1);
  QVERIFY(sendAction);
  QVERIFY(window.actions().contains(sendAction));
  auto pressSendShortcut = [&](QWidget *control) {
    QTest::keyClick(control, Qt::Key_Return, Qt::ControlModifier);
    // Match the offscreen search fallback using the registered send action.
    if (!hasNativeFocus)
      sendAction->trigger();
  };
  const auto original = page->exportDraft(&error);
  const auto epoch = page->session()->epoch();
  // These controls are outside the page's descendant ShortcutOverride filter.
  for (const auto *id : {"themeButton", "workspaceNavigation",
                         "httpWorkspaceMode"}) {
    auto *control = get<QPushButton>(window, id);
    QVERIFY(!page->isAncestorOf(control));
    control->setFocus();
    if (hasNativeFocus)
      QTRY_COMPARE(QApplication::focusWidget(), control);
    pressSendShortcut(control);
    QTest::qWait(80);
    QCOMPARE(modes->currentIndex(), 0);
    QCOMPARE(page->session()->epoch(), epoch);
    QVERIFY(page->session()->entries().isEmpty());
    QVERIFY(server.targets.isEmpty());
  }
  QVERIFY(page->backendApiSession()->entries().isEmpty());
  QVERIFY(page->authenticationSession()->entries().isEmpty());
  QCOMPARE(page->exportDraft(&error), original);

  int searchRegistrations = 0;
  QAction *searchAction = nullptr;
  for (auto *action : window.findChildren<QAction *>())
    if (action->shortcut() == QKeySequence("Ctrl+K")) {
      ++searchRegistrations;
      searchAction = action;
    }
  for (const auto *shortcut : window.findChildren<QShortcut *>())
    if (shortcut->key() == QKeySequence("Ctrl+K"))
      ++searchRegistrations;
  QCOMPARE(searchRegistrations, 1);
  QVERIFY(searchAction);
  QVERIFY(window.actions().contains(searchAction));
  auto pressSearchShortcut = [&](QWidget *control) {
    QTest::keyClick(control, Qt::Key_K, Qt::ControlModifier);
    // Without native focus, offscreen cannot dispatch a window shortcut.
    // Exercise the exact registered action and all its product routing checks.
    if (!hasNativeFocus)
      searchAction->trigger();
  };
  auto *collapse = get<QToolButton>(*page, "protocolLibraryToggle");
  auto *search = get<QLineEdit>(*page, "protocolLibrarySearch");
  auto *tree = get<HttpRequestLibrary>(*page, "protocolLibrary");
  collapse->setChecked(true);
  auto *theme = get<QPushButton>(window, "themeButton");
  theme->setFocus();
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), theme);
  pressSearchShortcut(theme);
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), search);
  QVERIFY(!collapse->isChecked());
  QVERIFY(tree->isVisible());
  QTest::keyClicks(search, "First shortcut");
  QCOMPARE(tree->requestCount(), 1);
  QCOMPARE(page->exportDraft(&error), original);
  QVERIFY(server.targets.isEmpty());
  search->clear();
  pressSearchShortcut(search);
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), search);

  get<QToolButton>(*page, "httpDebugMode")->click();
  for (bool collapsed : {false, true}) {
    collapse->setChecked(collapsed);
    auto *url = get<QLineEdit>(*page, "protocolUrl");
    url->setFocus();
    if (hasNativeFocus)
      QTRY_COMPARE(QApplication::focusWidget(), url);
    pressSearchShortcut(url);
    if (hasNativeFocus)
      QTRY_COMPARE(QApplication::focusWidget(), search);
    QVERIFY(!collapse->isChecked());
    QCOMPARE(page->exportDraft(&error), original);
    QVERIFY(server.targets.isEmpty());
  }
  // QPlainTextEdit has built-in key handling; Ctrl+K must still reach the
  // MainWindow search action from the visible Body editor.
  auto *body = get<QPlainTextEdit>(*page, "protocolRequestBody");
  auto *bodyKind = get<QComboBox>(*page, "protocolBodyKind");
  auto *requestTabs = get<QTabWidget>(*page, "protocolRequestTabs");
  const auto previousBodyKind = bodyKind->currentIndex();
  const auto previousTab = requestTabs->currentIndex();
  int bodyTab = -1;
  for (int i = 0; i < requestTabs->count(); ++i)
    if (requestTabs->widget(i)->isAncestorOf(body))
      bodyTab = i;
  QVERIFY(bodyTab >= 0);
  bodyKind->setCurrentIndex(1);
  requestTabs->setCurrentIndex(bodyTab);
  QVERIFY(body->isVisible());
  const auto bodyDraft = page->exportDraft(&error);
  collapse->setChecked(true);
  body->setFocus();
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), body);
  pressSearchShortcut(body);
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), search);
  QVERIFY(!collapse->isChecked());
  QVERIFY(tree->isVisible());
  QCOMPARE(modes->currentIndex(), 1);
  QCOMPARE(page->exportDraft(&error), bodyDraft);
  QCOMPARE(page->session()->epoch(), epoch);
  QVERIFY(page->session()->entries().isEmpty());
  QVERIFY(server.targets.isEmpty());
  bodyKind->setCurrentIndex(previousBodyKind);
  requestTabs->setCurrentIndex(previousTab);
  QCOMPARE(page->exportDraft(&error), original);
  theme->setFocus();
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), theme);
  pressSendShortcut(theme);
  QTRY_VERIFY_WITH_TIMEOUT(
      !page->session()->active() && server.targets.size() == 1, 3000);
  QCOMPARE(modes->currentIndex(), 1);
  get<QPushButton>(*page, "protocolPrimary")->click();
  QTRY_VERIFY_WITH_TIMEOUT(
      !page->session()->active() && server.targets.size() == 2, 3000);
  get<QToolButton>(*page, "httpDocumentationMode")->click();
  QCOMPARE(modes->currentIndex(), 0);
  page->triggerSend(); // Public explicit-send contract still enters debugging.
  QTRY_VERIFY_WITH_TIMEOUT(
      !page->session()->active() && server.targets.size() == 3, 3000);
  QCOMPARE(modes->currentIndex(), 1);
  server.hold = true;
  get<QPushButton>(*page, "protocolPrimary")->click();
  QTRY_COMPARE_WITH_TIMEOUT(server.targets.size(), 4, 3000);
  QVERIFY(page->session()->active());
  theme->setFocus();
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), theme);
  pressSendShortcut(theme);
  QTRY_VERIFY(!page->session()->active());
  QCOMPARE(page->session()->entries().back().direction, QString("CANCEL"));
  server.hold = false;

  get<QPushButton>(window, "webSocketWorkspaceMode")->click();
  auto *ws = get<ProtocolDebugPage>(window, "webSocketDebugPage");
  auto *wsUrl = get<QLineEdit>(*ws, "protocolUrl");
  wsUrl->setText("ws://127.0.0.1:1/shortcut");
  theme->setFocus();
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), theme);
  pressSearchShortcut(theme);
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), wsUrl);
  QCOMPARE(wsUrl->selectedText(), wsUrl->text());
  QVERIFY(ws->session()->entries().isEmpty());
  get<QPushButton>(window, "rawWorkspaceMode")->click();
  auto *filter = get<QLineEdit>(window, "recordFilter");
  filter->setText("sample filter");
  theme->setFocus();
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), theme);
  pressSearchShortcut(theme);
  if (hasNativeFocus)
    QTRY_COMPARE(QApplication::focusWidget(), filter);
  QCOMPARE(filter->selectedText(), filter->text());
  QCOMPARE(server.targets.size(), 4);
}
void workbenchNavigationDraftAndHistory() {
  Server server;
  server.document = R"({"access_token":"WORKBENCH_RESPONSE_SECRET","ok":true})";
  const auto parsed = openapi::parse(
      QByteArray(
          R"({"openapi":"3.1.0","info":{"title":"Workspace","version":"1"},"paths":{"/one":{"get":{"summary":"First request","tags":["Accounts"],"responses":{"200":{"description":"ok"}}}},"/two":{"post":{"summary":"Second request","tags":["Accounts"],"responses":{"200":{"description":"ok"}}}},"/three":{"get":{"summary":"Third request","tags":["Health"],"responses":{"200":{"description":"ok"}}}}}})"),
      server.base() + "/openapi.json");
  QVERIFY(parsed.error.isEmpty());
  openapi::ImportOptions options;
  options.projectName = "Workspace";
  options.baseUrl = server.base();
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("workbench.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  page.resize(1440, 1000);
  page.show();
  auto *tree = get<HttpRequestLibrary>(page, "protocolLibrary");
  auto *collapse = get<QToolButton>(page, "protocolLibraryToggle");
  auto *empty = get<QLabel>(page, "protocolLibraryEmpty");
  auto *panel = get<QWidget>(page, "protocolLibraryPanel");
  auto *search = get<QLineEdit>(page, "protocolLibrarySearch");
  auto *filter = get<QComboBox>(page, "httpFolderFilter");
  QSignalSpy directoryActivation(tree, &HttpRequestLibrary::requestActivated);
  QCoreApplication::processEvents();
  const int reopenTop = collapse->mapTo(panel, QPoint()).y();
  QString error;
  auto reopenDirectory = [&](int matchingLeaves) {
    const auto draft = page.exportDraft(&error);
    const auto requests = page.projectStore()->requests();
    const auto runtime = page.projectStore()->runtimeVariables();
    const auto requestId = page.property("httpCurrentRequestId");
    const auto selectedId = tree->currentRequestId();
    const auto searchText = search->text();
    const auto category = filter->currentData();
    const auto emptyText = empty->text();
    const int activations = directoryActivation.count();
    QCOMPARE(tree->requestCount(), matchingLeaves);
    QCOMPARE(empty->isVisible(), matchingLeaves == 0);
    QTest::mouseClick(collapse, Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(collapse->isChecked());
    QVERIFY(collapse->isVisible());
    QVERIFY(!tree->isVisible());
    QVERIFY(!empty->isVisible());
    QCOMPARE(collapse->mapTo(panel, QPoint()).y(), reopenTop);
    QTest::mouseClick(collapse, Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(!collapse->isChecked());
    QVERIFY(tree->isVisible());
    QCOMPARE(empty->isVisible(), matchingLeaves == 0);
    QCOMPARE(empty->text(), emptyText);
    QCOMPARE(tree->requestCount(), matchingLeaves);
    QCOMPARE(search->text(), searchText);
    QCOMPARE(filter->currentData(), category);
    QCOMPARE(tree->currentRequestId(), selectedId);
    QCOMPARE(page.property("httpCurrentRequestId"), requestId);
    QCOMPARE(page.exportDraft(&error), draft);
    QCOMPARE(page.projectStore()->requests(), requests);
    QCOMPARE(page.projectStore()->runtimeVariables(), runtime);
    QCOMPARE(directoryActivation.count(), activations);
    QVERIFY(server.targets.isEmpty());
    QVERIFY(page.session()->entries().isEmpty());
    QVERIFY(page.backendApiSession()->entries().isEmpty());
    QVERIFY(page.authenticationSession()->entries().isEmpty());
  };
  // A truly empty project must restore its empty state after reopening too.
  reopenDirectory(0);
  QVERIFY2(page.importBackendApiProject(
               openapi::project(parsed, {0, 1, 2}, options, &error), &error),
           qPrintable(error));
  auto *modes = get<QStackedWidget>(page, "httpWorkspaceModes");
  QCOMPARE(modes->currentIndex(), 0);
  QCOMPARE(tree->requestCount(), 3);
  QCOMPARE(tree->model()->rowCount(), 2);
  auto findLeaf = [&](const QString &id) {
    for (int f = 0; f < tree->model()->rowCount(); ++f) {
      const auto folder = tree->model()->index(f, 0);
      for (int i = 0; i < tree->model()->rowCount(folder); ++i) {
        const auto leaf = tree->model()->index(i, 0, folder);
        if (leaf.data(HttpRequestLibrary::RequestIdRole).toString() == id)
          return leaf;
      }
    }
    return QModelIndex();
  };
  const auto requests = page.projectStore()->requests();
  QString firstId, secondId;
  for (const auto &value : requests) {
    const auto request = value.toObject();
    const auto path =
        request.value("documentation").toObject().value("path").toString();
    if (path == "/one")
      firstId = request.value("id").toString();
    if (path == "/two")
      secondId = request.value("id").toString();
  }
  QVERIFY(!firstId.isEmpty());
  QVERIFY(!secondId.isEmpty());
  const auto original = page.exportDraft(&error);
  const auto folder = findLeaf(firstId).parent();
  tree->collapse(folder);
  QCOMPARE(page.exportDraft(&error), original);
  QVERIFY(server.targets.isEmpty());
  // Matching leaves still exist when their category is collapsed.
  reopenDirectory(3);
  QVERIFY(!tree->isExpanded(folder));
  search->setText("POST");
  QCOMPARE(tree->requestCount(), 1);
  QCOMPARE(page.exportDraft(&error), original);
  reopenDirectory(1);
  search->setText("no matching workbench request");
  reopenDirectory(0);
  search->clear();
  const int healthCategory = filter->findData("Health");
  QVERIFY(healthCategory >= 0);
  filter->setCurrentIndex(healthCategory);
  reopenDirectory(1);
  search->setText("POST");
  reopenDirectory(0);
  search->clear();
  filter->setCurrentIndex(filter->findData("*"));
  tree->expand(findLeaf(secondId).parent());
  QCoreApplication::processEvents();
  QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier,
                    tree->visualRect(findLeaf(secondId)).center());
  QCOMPARE(page.property("httpCurrentRequestId").toString(), secondId);
  QCOMPARE(get<QLabel>(page, "protocolTitle")->text(),
           QString("Second request"));
  QCOMPARE(tree->currentRequestId(), secondId);
  QVERIFY(server.targets.isEmpty());
  tree->setCurrentIndex(findLeaf(firstId));
  QTest::keyClick(tree, Qt::Key_Return);
  QCOMPARE(page.property("httpCurrentRequestId").toString(), firstId);
  QCOMPARE(tree->currentRequestId(), firstId);
  QVERIFY(server.targets.isEmpty());
  auto modalChoice = [&](QMessageBox::StandardButton choice) {
    QTimer::singleShot(0, &page, [&page, choice] {
      auto *dialog =
          page.findChild<QMessageBox *>("protocolDraftReplaceConfirmation");
      QVERIFY(dialog);
      QVERIFY(dialog->button(choice));
      dialog->button(choice)->click();
    });
  };
  get<QLineEdit>(page, "protocolName")->setText("Unsaved first");
  modalChoice(QMessageBox::Cancel);
  tree->requestActivated(secondId);
  QCOMPARE(tree->currentRequestId(), firstId);
  QCOMPARE(page.property("httpCurrentRequestId").toString(), firstId);
  QVERIFY(page.dirty());
  modalChoice(QMessageBox::Discard);
  tree->requestActivated(secondId);
  QCOMPARE(page.property("httpCurrentRequestId").toString(), secondId);
  QVERIFY(!page.dirty());
  get<QLineEdit>(page, "protocolName")->setText("Saved second");
  modalChoice(QMessageBox::Save);
  tree->requestActivated(firstId);
  for (const auto &value : page.projectStore()->requests())
    if (value.toObject().value("id").toString() == secondId)
      QCOMPARE(value.toObject().value("name").toString(),
               QString("Saved second"));
  QCOMPARE(page.property("httpCurrentRequestId").toString(), firstId);
  QCOMPARE(modes->currentIndex(), 0);
  const auto runtime = page.projectStore()->runtimeVariables();
  get<QToolButton>(page, "httpDebugMode")->click();
  get<QPlainTextEdit>(page, "protocolRequestBody")
      ->setPlainText("draft body preserved");
  const auto debugDraft = page.exportDraft(&error);
  get<QToolButton>(page, "httpDocumentationMode")->click();
  QCOMPARE(page.exportDraft(&error), debugDraft);
  QShortcut sendShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), &page);
  connect(&sendShortcut, &QShortcut::activated, &page,
          [&] { page.triggerSend(); });
  tree->setFocus();
  QTest::keyClick(tree, Qt::Key_Return, Qt::ControlModifier);
  QCoreApplication::processEvents();
  QVERIFY(server.targets.isEmpty());
  get<QToolButton>(page, "httpDebugMode")->click();
  QCOMPARE(page.exportDraft(&error), debugDraft);
  QCOMPARE(page.projectStore()->runtimeVariables(), runtime);
  const auto beforeIdentity = page.exportDraft(&error);
  QTimer::singleShot(0, &page, [&] {
    auto *dialog = get<QDialog>(page, "httpRequestIdentityDialog");
    get<QLineEdit>(*dialog, "protocolName")->setText("Canceled rename");
    dialog->reject();
  });
  get<QAction>(page, "httpRequestIdentity")->trigger();
  QCOMPARE(page.exportDraft(&error), beforeIdentity);
  QTimer::singleShot(0, &page, [&] {
    auto *dialog = get<QDialog>(page, "httpRequestIdentityDialog");
    get<QLineEdit>(*dialog, "protocolName")->setText("Renamed first request");
    auto *category = get<QComboBox>(*dialog, "httpRequestFolder");
    category->setCurrentIndex(category->findData("Health"));
    dialog->accept();
  });
  get<QAction>(page, "httpRequestIdentity")->trigger();
  QVERIFY(page.dirty());
  QVERIFY2(page.saveDraft(&error), qPrintable(error));
  QCOMPARE(page.property("httpCurrentRequestId").toString(), firstId);
  QVERIFY(
      get<QLabel>(page, "httpRequestBreadcrumb")->text().contains("Health"));
  QVERIFY(get<QLabel>(page, "protocolTitle")->text().contains("Renamed first"));
  reopenDirectory(3);
  QCOMPARE(page.property("httpCurrentRequestId").toString(), firstId);
  QVERIFY(server.targets.isEmpty());
  for (const auto *action :
       {"httpBackendApiRefresh", "httpBackendApiSyncAction",
        "httpProjectImport", "httpProjectExport", "httpBackendApiCategorize",
        "httpRequestIdentity", "protocolImportAction", "protocolExportAction",
        "protocolDeleteAction", "httpSequenceRunAction"})
    QVERIFY2(page.findChild<QAction *>(action), action);
  auto *auth = get<QComboBox>(page, "protocolAuthKind");
  auth->setCurrentIndex(1);
  get<QLineEdit>(page, "protocolBearer")->setText("WORKBENCH_FIRST_AUTH");
  server.hold = true;
  get<QPushButton>(page, "protocolPrimary")->click();
  QTRY_COMPARE(server.targets.size(), 1);
  QVERIFY(page.session()->active());
  tree->requestActivated(secondId);
  QCOMPARE(tree->currentRequestId(), firstId);
  QCOMPARE(page.property("httpCurrentRequestId").toString(), firstId);
  page.session()->cancel();
  server.hold = false;
  get<QPushButton>(page, "protocolPrimary")->click();
  QTRY_VERIFY(!page.session()->active());
  QTRY_VERIFY(!page.session()->latestResponse().isEmpty());
  QTRY_VERIFY(get<QPlainTextEdit>(page, "protocolResponseBody")
                  ->toPlainText()
                  .contains("ok"));
  QVERIFY(!get<QTableView>(page, "protocolHistory")->isVisible());
  QVERIFY(!get<QCheckBox>(page, "protocolShowSensitive")->isChecked());
  QVERIFY(!get<QPlainTextEdit>(page, "protocolResponseBody")
               ->toPlainText()
               .contains("WORKBENCH_RESPONSE_SECRET"));
  get<QCheckBox>(page, "protocolShowSensitive")->setChecked(true);
  QVERIFY(get<QPlainTextEdit>(page, "protocolResponseBody")
              ->toPlainText()
              .contains("WORKBENCH_RESPONSE_SECRET"));
  const auto firstEnvironment =
      page.projectStore()->environment().value("name").toString();
  QVERIFY(page.projectStore()->createEnvironment("Later environment", &error));
  get<HttpProjectPanel>(page, "httpProjectPanel")->refresh();
  get<QLineEdit>(page, "protocolUrl")->setText(server.base() + "/one");
  get<QLineEdit>(page, "protocolBearer")->setText("WORKBENCH_LATEST_AUTH");
  get<QPushButton>(page, "protocolPrimary")->click();
  QTRY_VERIFY(!page.session()->active());
  QTRY_COMPARE(server.targets.size(), 3);
  QTest::qWait(80);
  get<QToolButton>(page, "httpHistoryToggle")->setChecked(true);
  auto *history = get<QTableView>(page, "protocolHistory");
  QVERIFY(history->isVisible());
  int earlierResponse = -1;
  for (int i = 0; i < history->model()->rowCount(); ++i)
    if (history->model()->index(i, 1).data().toString() ==
        QStringLiteral("已响应")) {
      earlierResponse = i;
      break;
    }
  QVERIFY(earlierResponse >= 0);
  history->setCurrentIndex(history->model()->index(earlierResponse, 0));
  QVERIFY(get<QPlainTextEdit>(page, "protocolSentRequest")
              ->toPlainText()
              .contains(QStringLiteral("仅保留最近一次")));
  QVERIFY(!get<QPlainTextEdit>(page, "protocolSentRequest")
               ->toPlainText()
               .contains("WORKBENCH_LATEST_AUTH"));
  const auto recordLabel =
      get<QLabel>(page, "httpResponseRecordContext")->text();
  QVERIFY(recordLabel.contains(firstEnvironment));
  QVERIFY(recordLabel.contains("Later environment"));
  QCOMPARE(server.targets.size(), 3);
  const auto sameDraft = page.exportDraft(&error);
  get<QToolButton>(page, "httpDocumentationMode")->click();
  get<QToolButton>(page, "httpDebugMode")->click();
  QCOMPARE(page.exportDraft(&error), sameDraft);
  QCOMPARE(server.targets.size(), 3);
  ProtocolDebugPage noStorage(ProtocolDebugSession::Mode::Http, nullptr);
  QVERIFY(noStorage.loadDraft(
      page.projectStore()->requests().first().toObject(), &error));
  get<QLineEdit>(noStorage, "protocolName")->setText("Unsaved with no storage");
  const auto unsaved = noStorage.exportDraft(&error);
  QVERIFY(!noStorage.saveDraft(&error));
  QVERIFY(!error.isEmpty());
  QVERIFY(noStorage.dirty());
  QCOMPARE(noStorage.exportDraft(&error), unsaved);
  QCOMPARE(noStorage.property("httpCurrentRequestId").toString(),
           unsaved.value("id").toString());
}
void workbenchNativeScreenshots() {
  const auto output =
      qEnvironmentVariable("PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR");
  if (output.isEmpty())
    QSKIP("Set PORTBRIDGE_WORKBENCH_SCREENSHOT_DIR for workbench captures.");
  QVERIFY2(QDir().mkpath(output), qPrintable(output));
  SessionController controller;
  MainWindow window(&controller);
  window.show();
  get<QPushButton>(window, "httpWorkspaceMode")->click();
  auto *page = get<ProtocolDebugPage>(window, "httpDebugPage");
  Server server;
  const auto parsed = openapi::parse(QJsonDocument(definition()).toJson(),
                                     server.base() + "/openapi.json");
  QString error;
  openapi::ImportOptions options;
  options.projectName = QStringLiteral("账户服务 / 本地工作台");
  options.baseUrl = server.base() + "/app";
  QVERIFY2(
      page->importBackendApiProject(
          openapi::project(
              parsed, {operation(parsed, "GET"), operation(parsed, "POST")},
              options, &error),
          &error),
      qPrintable(error));
  // Import order is not a selection contract: the first request can be POST
  // /users with no path rows. Select the GET fixture before editing its id.
  QString getRequestId;
  for (const auto &value : page->projectStore()->requests()) {
    const auto request = value.toObject();
    const auto documentation = request.value("documentation").toObject();
    if (documentation.value("method").toString() == "GET" &&
        documentation.value("path").toString() == "/users/{id}")
      getRequestId = request.value("id").toString();
  }
  QVERIFY(!getRequestId.isEmpty());
  get<HttpRequestLibrary>(*page, "protocolLibrary")
      ->requestActivated(getRequestId);
  QCOMPARE(page->property("httpCurrentRequestId").toString(), getRequestId);
  auto *pathTable = get<QTableWidget>(*page, "httpPathParametersTable");
  QCOMPARE(pathTable->rowCount(), 1);
  QVERIFY(pathTable->item(0, 0));
  QCOMPARE(pathTable->item(0, 0)->text(), QString("id"));
  QVERIFY(pathTable->item(0, 1));
  auto *queryTable = get<QTableWidget>(*page, "protocolQuery");
  int queryRow = -1;
  for (int row = 0; row < queryTable->rowCount(); ++row)
    if (queryTable->item(row, 1) && queryTable->item(row, 1)->text() == "q")
      queryRow = row;
  QVERIFY(queryRow >= 0);
  QVERIFY(queryTable->item(queryRow, 2));
  auto *parametersScroll = get<QScrollArea>(*page, "httpParametersScroll");
  auto *queryAdd = get<QPushButton>(*page, "protocolQueryAdd");
  auto *queryRemove = get<QPushButton>(*page, "protocolQueryRemove");
  const auto savedRequests = page->projectStore()->requests();
  const auto runtime = page->projectStore()->runtimeVariables();
  const auto scale = qEnvironmentVariable("QT_SCALE_FACTOR", "1");
  // isVisible() alone misses clipping by a scroll viewport or tab/splitter.
  auto fullyVisible = [&](QWidget *widget, const QRect &rect) {
    if (rect.isEmpty())
      return false;
    for (auto *ancestor = widget; ancestor;
         ancestor = ancestor->parentWidget()) {
      if (!ancestor->isVisible() ||
          !ancestor->rect().contains(
              QRect(widget->mapTo(ancestor, rect.topLeft()), rect.size())))
        return false;
      if (ancestor == &window)
        return true;
    }
    return false;
  };
  auto editVisibleCell = [&](QTableWidget *table, int row, int column,
                             const QString &value) {
    auto *item = table->item(row, column);
    QVERIFY(item);
    table->scrollToItem(item, QAbstractItemView::PositionAtCenter);
    QCoreApplication::processEvents();
    auto cell = table->visualItemRect(item);
    const auto center =
        table->viewport()->mapTo(parametersScroll->widget(), cell.center());
    parametersScroll->ensureVisible(center.x(), center.y(),
                                    cell.width() / 2 + 4,
                                    cell.height() / 2 + 4);
    QCoreApplication::processEvents();
    cell = table->visualItemRect(item);
    QVERIFY(fullyVisible(table->viewport(), cell));
    QCOMPARE(window.childAt(table->viewport()->mapTo(&window, cell.center())),
             table->viewport());
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      cell.center());
    QTest::mouseDClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                       cell.center());
    QLineEdit *cellEditor = nullptr;
    for (auto *candidate : table->viewport()->findChildren<QLineEdit *>())
      if (candidate->isVisible())
        cellEditor = candidate;
    QVERIFY(cellEditor);
    QVERIFY(fullyVisible(cellEditor, cellEditor->rect()));
    QTest::keyClick(cellEditor, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(cellEditor, value);
    QTest::keyClick(cellEditor, Qt::Key_Tab);
    QCOMPARE(item->text(), value);
  };
  auto exerciseParameters = [&](int expectedRequests, const QString &suffix) {
    QVERIFY(parametersScroll->isVisible());
    QVERIFY(parametersScroll->widgetResizable());
    QCOMPARE(parametersScroll->frameShape(), QFrame::NoFrame);
    QVERIFY(parametersScroll->widget()->isAncestorOf(pathTable));
    QVERIFY(parametersScroll->widget()->isAncestorOf(queryTable));
    QVERIFY(parametersScroll->verticalScrollBar()->maximum() > 0);
    // Imported examples do not supply editor values: enter both required
    // fields through their actual visible cell editors before explicit send.
    editVisibleCell(pathTable, 0, 1, "42");
    if (QTest::currentTestFailed())
      return;
    QVERIFY(fullyVisible(pathTable->viewport(),
                         pathTable->visualItemRect(pathTable->item(0, 0))));
    QVERIFY(window.grab().save(output + "/workbench-parameters-path" + suffix));
    editVisibleCell(queryTable, queryRow, 2, "sample");
    if (QTest::currentTestFailed())
      return;
    const auto queryKeyCell =
        queryTable->visualItemRect(queryTable->item(queryRow, 1));
    QVERIFY(fullyVisible(queryTable->viewport(), queryKeyCell));
    QVERIFY(window.grab().save(output + "/workbench-parameters-query" + suffix));
    const auto draft = page->exportDraft(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(draft.value("id").toString(), getRequestId);
    const auto editor = draft.value("editor").toObject();
    QCOMPARE(editor.value("pathParameters").toArray().at(0)
                 .toObject().value("value").toString(),
             QString("42"));
    QCOMPARE(editor.value("query").toArray().at(queryRow)
                 .toObject().value("key").toString(),
             QString("q"));
    QCOMPARE(editor.value("query").toArray().at(queryRow)
                 .toObject().value("value").toString(),
             QString("sample"));
    parametersScroll->ensureWidgetVisible(queryAdd, 4, 4);
    QCoreApplication::processEvents();
    QVERIFY(fullyVisible(queryAdd, queryAdd->rect()));
    QCOMPARE(window.childAt(queryAdd->mapTo(&window, queryAdd->rect().center())),
             queryAdd);
    const int rows = queryTable->rowCount();
    QTest::mouseClick(queryAdd, Qt::LeftButton);
    QCOMPARE(queryTable->rowCount(), rows + 1);
    parametersScroll->ensureWidgetVisible(queryRemove, 4, 4);
    QCoreApplication::processEvents();
    QVERIFY(fullyVisible(queryRemove, queryRemove->rect()));
    QCOMPARE(window.childAt(queryRemove->mapTo(
                 &window, queryRemove->rect().center())),
             queryRemove);
    QTest::mouseClick(queryRemove, Qt::LeftButton);
    QCOMPARE(queryTable->rowCount(), rows);
    QCOMPARE(page->exportDraft(&error), draft);
    QVERIFY(window.grab().save(output + "/workbench-parameters-toolbar" +
                               suffix));
    QCOMPARE(page->property("httpCurrentRequestId").toString(), getRequestId);
    QCOMPARE(pathTable->item(0, 0)->text(), QString("id"));
    QCOMPARE(queryTable->item(queryRow, 1)->text(), QString("q"));
    QCOMPARE(page->projectStore()->requests(), savedRequests);
    QCOMPARE(page->projectStore()->runtimeVariables(), runtime);
    QCOMPARE(server.targets.size(), expectedRequests);
    QVERIFY(!page->session()->active());
    QVERIFY(page->backendApiSession()->entries().isEmpty());
    QVERIFY(page->authenticationSession()->entries().isEmpty());
    auto *response = get<QPlainTextEdit>(*page, "protocolResponseBody");
    QVERIFY(fullyVisible(response->viewport(), response->viewport()->rect()));
    parametersScroll->verticalScrollBar()->setValue(0);
    QCoreApplication::processEvents();
  };
  window.resize(1024, 768);
  get<QToolButton>(*page, "httpDebugMode")->click();
  get<QTabWidget>(*page, "protocolRequestTabs")->setCurrentIndex(0);
  QTest::qWait(60);
  exerciseParameters(0, "-before-send-scale-" + scale + ".png");
  if (QTest::currentTestFailed())
    return;
  QVERIFY(page->session()->entries().isEmpty());
  const auto parameters = page->requestParameters(&error);
  QVERIFY2(error.isEmpty(), qPrintable(error));
  QVERIFY(!parameters.isEmpty());
  auto *send = get<QPushButton>(*page, "protocolPrimary");
  QVERIFY(fullyVisible(send, send->rect()));
  QVERIFY(send->isEnabled());
  QTest::mouseClick(send, Qt::LeftButton);
  QTRY_COMPARE(server.targets.size(), 1);
  QVERIFY(server.targets.first().contains("/users/42"));
  QVERIFY(server.targets.first().contains("q=sample"));
  QTRY_VERIFY(!page->session()->active());
  QTRY_VERIFY(!page->session()->latestResponse().isEmpty());
  for (bool dark : {true, false}) {
    if (window.property("darkTheme").toBool() != dark)
      get<QPushButton>(window, "themeButton")->click();
    for (const auto requestedSize : {QSize(1440, 1000), QSize(1024, 768)}) {
      window.resize(requestedSize);
      // Native window managers can constrain a logical resize at higher scale.
      // Record the settled client size and retain both requested contexts.
      QTest::qWait(60);
      const auto size = window.size();
      QVERIFY(window.screen());
      qInfo() << "Native workbench capture:" << (dark ? "dark" : "light")
              << "requested" << requestedSize << "actual" << size << "available"
              << window.screen()->availableGeometry() << "frame"
              << window.frameGeometry() << "scale" << scale
              << "devicePixelRatio" << window.devicePixelRatioF();
      QVERIFY2(
          size.width() >= 1024 && size.height() >= 768,
          "Native MainWindow must provide at least 1024x768 logical pixels; "
          "see the requested/actual/available geometry above.");
      auto context = QString("%1x%2").arg(size.width()).arg(size.height());
      if (size != requestedSize)
        context += QString("-requested-%1x%2")
                       .arg(requestedSize.width())
                       .arg(requestedSize.height());
      for (const auto mode : {0, 1}) {
        auto *currentMode = get<QToolButton>(
            *page, mode ? "httpDebugMode" : "httpDocumentationMode");
        currentMode->click();
        QVERIFY(currentMode->isChecked());
        QVERIFY(!get<QToolButton>(
                     *page, mode ? "httpDocumentationMode" : "httpDebugMode")
                     ->isChecked());
        QCOMPARE(get<QStackedWidget>(*page, "httpWorkspaceModes")
                     ->currentIndex(),
                 mode);
        QTest::qWait(60);
        if (mode) {
          // Sample the actual painted margin: a themed table can conceal a
          // stale light auto-fill palette on the surrounding scroll content.
          const auto contentImage =
              parametersScroll->widget()->grab().toImage();
          const auto viewportImage =
              parametersScroll->viewport()->grab().toImage();
          QVERIFY(!contentImage.isNull());
          QVERIFY(!viewportImage.isNull());
          const auto surface = contentImage.pixelColor(2, 2);
          QVERIFY(dark ? surface.lightness() < 80 : surface.lightness() > 200);
          QCOMPARE(viewportImage.pixelColor(2, 2), surface);
          auto *description = pathTable->parentWidget()->findChild<QLabel *>(
              QString(), Qt::FindDirectChildrenOnly);
          QVERIFY(description);
          QVERIFY(fullyVisible(description, description->rect()));
          const auto ink =
              description->palette().color(description->foregroundRole());
          QVERIFY(dark ? ink.lightness() - surface.lightness() > 100
                       : surface.lightness() - ink.lightness() > 100);
        }
        QCOMPARE(window.size(), size);
        auto *more = get<QToolButton>(*page, "httpRequestMore");
        QVERIFY(window.rect().contains(more->mapTo(&window, QPoint())));
        QVERIFY(window.rect().contains(
            more->mapTo(&window, more->rect().bottomRight())));
        if (mode && requestedSize == QSize(1024, 768)) {
          const auto suffix = QString("-%1-%2-scale-%3.png")
                                  .arg(dark ? "dark" : "light")
                                  .arg(context)
                                  .arg(scale);
          exerciseParameters(1, suffix);
          if (QTest::currentTestFailed())
            return;
        }
        const auto filename = QString("/workbench-%1-%2-%3-scale-%4.png")
                                  .arg(dark ? "dark" : "light")
                                  .arg(context)
                                  .arg(mode ? "debug" : "docs")
                                  .arg(scale);
        if (!output.isEmpty())
          QVERIFY(window.grab().save(output + filename));
      }
      get<QToolButton>(*page, "httpHistoryToggle")->setChecked(true);
      QTest::qWait(30);
      const auto suffix = QString("-%1-%2-scale-%3.png")
                              .arg(dark ? "dark" : "light")
                              .arg(context)
                              .arg(scale);
      if (!output.isEmpty())
        QVERIFY(window.grab().save(output + "/workbench-history" + suffix));
      get<QToolButton>(*page, "httpHistoryToggle")->setChecked(false);
      if (requestedSize == QSize(1024, 768)) {
        const auto draft = page->exportDraft(&error);
        const auto requestId = page->property("httpCurrentRequestId");
        auto *reopen = get<QToolButton>(*page, "protocolLibraryToggle");
        auto *library = get<HttpRequestLibrary>(*page, "protocolLibrary");
        auto *panel = get<QWidget>(*page, "protocolLibraryPanel");
        reopen->setChecked(true);
        QTest::qWait(30);
        QVERIFY(!library->isVisible());
        QVERIFY(reopen->isVisible());
        QVERIFY(reopen->isEnabled());
        QCOMPARE(reopen->text(), QStringLiteral("展开目录"));
        QVERIFY(reopen->width() >= reopen->minimumSizeHint().width());
        QVERIFY(reopen->width() >=
                reopen->fontMetrics().horizontalAdvance(reopen->text()));
        QVERIFY(panel->rect().contains(
            QRect(reopen->mapTo(panel, QPoint()), reopen->size())));
        QVERIFY(window.rect().contains(
            QRect(reopen->mapTo(&window, QPoint()), reopen->size())));
        if (!output.isEmpty()) {
          QVERIFY(window.grab().save(output + "/workbench-sidebar-collapsed" +
                                     suffix));
          QVERIFY(panel->grab().save(
              output + "/workbench-sidebar-collapsed-panel" + suffix));
        }
        QTest::mouseClick(reopen, Qt::LeftButton);
        QVERIFY(!reopen->isChecked());
        QVERIFY(library->isVisible());
        QCOMPARE(page->property("httpCurrentRequestId"), requestId);
        QCOMPARE(page->exportDraft(&error), draft);
        QCOMPARE(server.targets.size(), 1);
      }
      auto captureOverlay = [&](QWidget *overlay, const QString &prefix) {
        if (output.isEmpty())
          return;
        // Two real widget grabs composed for context, not one OS screenshot.
        auto image = window.grab();
        const auto position =
            overlay->mapToGlobal(QPoint()) - window.mapToGlobal(QPoint());
        QPainter painter(&image);
        painter.drawPixmap(position, overlay->grab());
        painter.end();
        QVERIFY(image.save(output + '/' + prefix +
                           "-native-panel-on-mainwindow-composite" + suffix));
        QVERIFY(
            overlay->grab().save(output + '/' + prefix + "-panel" + suffix));
      };
      auto *management = get<QToolButton>(*page, "httpProjectManage");
      management->menu()->popup(
          management->mapToGlobal(QPoint(0, management->height())));
      QTest::qWait(30);
      captureOverlay(management->menu(), "workbench-project-menu");
      management->menu()->hide();
      bool capturedAdvanced = false;
      // Own the callback locally: an action that returns without exec() must
      // never leave a timer using references from this capture iteration.
      QTimer captureTimer;
      captureTimer.setSingleShot(true);
      connect(&captureTimer, &QTimer::timeout, &captureTimer, [&] {
        auto *dialog = page->findChild<QDialog *>("backendApiImportDialog");
        QVERIFY(dialog);
        const auto closeOnReturn = qScopeGuard([dialog] {
          if (dialog->isVisible())
            dialog->reject();
        });
        const auto available = dialog->screen()->availableGeometry();
        const auto bounds =
            available
                .intersected(QRect(window.mapToGlobal(QPoint()), window.size()))
                .adjusted(20, 20, -20, -20);
        dialog->resize(std::min(size.width() - 40, bounds.width() - 20),
                       std::min(size.height() - 60, bounds.height() - 40));
        const auto frame=dialog->frameGeometry().size();
        auto position=bounds.center()-QPoint(frame.width()/2,frame.height()/2);
        // On multiple monitors the parent may straddle work areas. Keep this
        // deliberately positioned capture dialog inside its actual screen,
        // even when its minimum width exceeds the visible parent fragment.
        position.setX(std::clamp(position.x(),available.left(),
                                std::max(available.left(),available.right()-frame.width()+1)));
        position.setY(std::clamp(position.y(),available.top(),
                                std::max(available.top(),available.bottom()-frame.height()+1)));
        dialog->move(position);
        QCoreApplication::processEvents();
        captureOverlay(dialog, "workbench-source");
        const auto targetsBefore = server.targets.size();
        const auto backendEpoch = page->backendApiSession()->epoch();
        auto *advanced = get<QGroupBox>(*dialog, "backendApiAdvancedSettings");
        advanced->setChecked(true);
        QCoreApplication::processEvents();
        QVERIFY(advanced->isChecked());
        QVERIFY(
            get<QWidget>(*dialog, "backendApiAdvancedContent")->isVisible());
        QVERIFY(available.contains(dialog->frameGeometry()));
        QVERIFY(dialog->width() <= size.width() - 40);
        QVERIFY(dialog->height() <= size.height() - 60);
        for (const auto *id : {"backendApiFooterStatus", "backendApiFetch",
                               "backendApiCancel"}) {
          auto *control = get<QWidget>(*dialog, id);
          QVERIFY(control->isVisible());
          QVERIFY(dialog->rect().contains(
              QRect(control->mapTo(dialog, QPoint()), control->size())));
        }
        auto *read = get<QPushButton>(*dialog, "backendApiFetch");
        QVERIFY(read->isEnabled());
        QVERIFY(read->text().contains(QStringLiteral("定义")));
        QVERIFY(read->width() >= read->minimumSizeHint().width());
        QVERIFY(get<QPushButton>(*dialog, "backendApiCancel")->isEnabled());
        QCOMPARE(
            get<QStackedWidget>(*dialog, "backendApiSteps")->currentIndex(), 0);
        QScrollArea *sourceScroll = nullptr;
        for (auto *scroll : dialog->findChildren<QScrollArea *>())
          if (scroll->widget() && scroll->widget()->isAncestorOf(advanced))
            sourceScroll = scroll;
        QVERIFY(sourceScroll);
        QVERIFY(sourceScroll->viewport()->isVisible());
        sourceScroll->verticalScrollBar()->setValue(0);
        QCoreApplication::processEvents();
        captureOverlay(dialog, "workbench-source-advanced-expanded-top");
        sourceScroll->verticalScrollBar()->setValue(
            sourceScroll->verticalScrollBar()->maximum());
        QCoreApplication::processEvents();
        captureOverlay(dialog, "workbench-source-advanced-expanded-bottom");
        if (!output.isEmpty())
          QVERIFY(sourceScroll->viewport()->grab().save(
              output + "/workbench-source-advanced-scroll-viewport-bottom" +
              suffix));
        QCOMPARE(server.targets.size(), targetsBefore);
        QCOMPARE(page->backendApiSession()->epoch(), backendEpoch);
        QVERIFY(!page->backendApiSession()->active());
        capturedAdvanced = true;
      });
      captureTimer.start(50);
      get<QAction>(*page, "httpBackendApiRefresh")->trigger();
      captureTimer.stop();
      QVERIFY(capturedAdvanced);
    }
  }
  QCOMPARE(server.targets.size(), 1);
}
void importedFoldersAndGroupedLibrary() {
  const auto source = QStringLiteral("http://localhost:8000/openapi.json");
  const auto bytes = QByteArray(
      R"json({"openapi":"3.2.0","info":{"title":"分类验证","version":"1"},"paths":{"/a":{"get":{"summary":"用户一","tags":["用户","其他"],"responses":{"200":{"description":"ok"}}}},"/b":{"get":{"summary":"用户二","tags":["用户"],"responses":{"200":{"description":"ok"}}}},"/c":{"get":{"summary":"登录","tags":["认证"],"responses":{"200":{"description":"ok"}}}},"/d":{"get":{"summary":"无标签","responses":{"200":{"description":"ok"}}}}}})json");
  const auto parsed = openapi::parse(bytes, source);
  QString error;
  openapi::ImportOptions options;
  options.projectName = "classified";
  options.baseUrl = "http://localhost:8000";
  const auto incoming = openapi::project(parsed, {0, 1, 2, 3}, options, &error);
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("groups.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  page.resize(1440, 1000);
  page.show();
  QVERIFY2(page.importBackendApiProject(incoming, &error), qPrintable(error));
  QHash<QString, QString> folders;
  for (const auto &value : page.projectStore()->requests()) {
    const auto request = value.toObject();
    folders
        [request.value("documentation").toObject().value("path").toString()] =
            request.value("folder").toString();
  }
  QCOMPARE(folders.value("/a"), QString("用户"));
  QCOMPARE(folders.value("/b"), QString("用户"));
  QCOMPARE(folders.value("/c"), QString("认证"));
  QCOMPARE(folders.value("/d"), QString());
  auto *library = get<HttpRequestLibrary>(page, "protocolLibrary");
  QCOMPARE(library->requestCount(), 4);
  QCOMPARE(library->model()->rowCount(), 3);
  QSet<QString> headings, ids;
  for (int f = 0; f < library->model()->rowCount(); ++f) {
    const auto folder = library->model()->index(f, 0);
    QVERIFY(
        folder.data(HttpRequestLibrary::RequestIdRole).toString().isEmpty());
    headings.insert(folder.data(HttpRequestLibrary::FolderRole).toString());
    for (int i = 0; i < library->model()->rowCount(folder); ++i) {
      const auto leaf = library->model()->index(i, 0, folder);
      QVERIFY(leaf.parent() == folder);
      ids.insert(leaf.data(HttpRequestLibrary::RequestIdRole).toString());
    }
  }
  QCOMPARE(ids.size(), 4);
  QCOMPARE(headings.size(), 3);
  QVERIFY(get<QStackedWidget>(page, "httpWorkspaceModes")->currentIndex() == 0);
  QVERIFY(!get<QTableView>(page, "protocolHistory")->isVisible());
  auto *search = get<QLineEdit>(page, "protocolLibrarySearch");
  const auto beforeSearch = page.exportDraft(&error);
  search->setText("用户");
  QCOMPARE(library->requestCount(), 2);
  QCOMPARE(page.exportDraft(&error), beforeSearch);
  search->clear();
  auto *filter = get<QComboBox>(page, "httpFolderFilter");
  filter->setCurrentIndex(filter->findData("认证"));
  QCOMPARE(library->requestCount(), 1);
  const auto folder = library->model()->index(0, 0);
  library->expand(folder);
  QCoreApplication::processEvents();
  const auto leaf = library->model()->index(0, 0, folder);
  QTest::mouseClick(library->viewport(), Qt::LeftButton, Qt::NoModifier,
                    library->visualRect(leaf).center());
  QCOMPARE(page.exportDraft(&error)
               .value("documentation")
               .toObject()
               .value("path")
               .toString(),
           QString("/c"));
  filter->setCurrentIndex(filter->findData("*"));
  const auto output =
      qEnvironmentVariable("PORTBRIDGE_BACKEND_API_SCREENSHOT_DIR");
  if (!output.isEmpty()) {
    QDir().mkpath(output);
    for (bool dark : {true, false}) {
      page.setDarkTheme(dark);
      QTest::qWait(20);
      page.grab().save(
          output + QString("/classified-%1.png").arg(dark ? "dark" : "light"));
    }
  }
  ProtocolDebugPage reopened(ProtocolDebugSession::Mode::Http, &settings);
  QCOMPARE(reopened.projectStore()->requests(),
           page.projectStore()->requests());
  QCOMPARE(get<HttpRequestLibrary>(reopened, "protocolLibrary")->requestCount(),
           4);
  for (bool flat : {false, true}) {
    QSettings alternative(tmp.filePath(flat ? "flat.ini" : "unified.ini"),
                          QSettings::IniFormat);
    ProtocolDebugPage other(ProtocolDebugSession::Mode::Http, &alternative);
    options.noFolders = flat;
    options.folder = flat ? QString() : QString("统一");
    QVERIFY2(
        other.importBackendApiProject(
            openapi::project(parsed, {0, 1, 2, 3}, options, &error), &error),
        qPrintable(error));
    for (const auto &value : other.projectStore()->requests())
      QCOMPARE(value.toObject().value("folder").toString(), options.folder);
  }
  QVERIFY(page.session()->entries().isEmpty());
}
void legacyCategoriesRepairIsAtomic() {
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("legacy.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  const auto parsed = openapi::parse(
      QByteArray(
          R"json({"openapi":"3.2.0","info":{"title":"legacy","version":"1"},"paths":{"/a":{"get":{"tags":["用户"],"responses":{"200":{"description":"ok"}}}},"/b":{"get":{"tags":["认证"],"responses":{"200":{"description":"ok"}}}},"/c":{"get":{"responses":{"200":{"description":"ok"}}}}}})json"),
      "http://localhost:8000/openapi.json");
  openapi::ImportOptions options;
  options.projectName = "legacy";
  options.baseUrl = "http://localhost:8000";
  options.noFolders = true;
  QString error;
  QVERIFY(page.importBackendApiProject(
      openapi::project(parsed, {0, 1, 2}, options, &error), &error));
  auto *store = page.projectStore();
  QVERIFY(store->addFolder("自定义", &error));
  auto rows = store->requests();
  auto legacy = rows[0].toObject();
  auto legacyDocumentation = legacy.value("documentation").toObject();
  legacyDocumentation["source"] = ""; // Phase-one file imports lacked a source.
  legacy["documentation"] = legacyDocumentation;
  rows[0] = legacy;
  auto custom = rows[1].toObject();
  custom["folder"] = "自定义";
  rows[1] = custom;
  QVERIFY(store->setRequests(rows, &error));
  QVERIFY(store->extract(
      {{"status", 200},
       {"body", QJsonObject{{"token", "preserved-runtime-token"}}}},
      QJsonArray{QJsonObject{{"source", "json"},
                             {"path", "$.token"},
                             {"variable", "access_token"},
                             {"secret", true}}},
      store->projectId(), store->environmentId(), &error));
  const auto runtime = store->runtimeVariables();
  QVERIFY(page.loadDraft(rows[0].toObject(), &error));
  const auto currentId = page.property("httpCurrentRequestId").toString();
  const bool wasDirty = page.dirty();
  QVERIFY(get<QLabel>(page, "httpRequestBreadcrumb")
              ->text()
              .contains(QStringLiteral("未分类")));
  const auto before = store->requests();
  QVERIFY(!store->categorizeBackendApi(store->projectId(),
                                       store->environmentId(),
                                       store->revision() + 1, &error));
  QCOMPARE(store->requests(), before);
  auto *action = page.findChild<QAction *>("httpBackendApiCategorize");
  QVERIFY(action);
  QTimer::singleShot(0, [] {
    for (auto *widget : QApplication::topLevelWidgets())
      if (widget->objectName() == "httpBackendApiCategorizeConfirmation")
        qobject_cast<QMessageBox *>(widget)
            ->button(QMessageBox::Cancel)
            ->click();
  });
  action->trigger();
  QCOMPARE(store->requests(), before);
  QTimer::singleShot(0, [] {
    for (auto *widget : QApplication::topLevelWidgets())
      if (widget->objectName() == "httpBackendApiCategorizeConfirmation")
        qobject_cast<QMessageBox *>(widget)->button(QMessageBox::Ok)->click();
  });
  action->trigger();
  const auto after = store->requests();
  QCOMPARE(after[0].toObject().value("folder").toString(), QString("用户"));
  QCOMPARE(after[1], before[1]);
  QCOMPARE(after[2], before[2]);
  auto repaired = after[0].toObject(), original = before[0].toObject();
  repaired.remove("folder");
  original.remove("folder");
  QCOMPARE(repaired, original);
  QCOMPARE(store->runtimeVariables(), runtime);
  QCOMPARE(get<QComboBox>(page, "httpRequestFolder")->currentData().toString(),
           QString("用户"));
  QVERIFY(get<QLabel>(page, "httpRequestBreadcrumb")
              ->text()
              .contains(QStringLiteral("用户")));
  QCOMPARE(page.property("httpCurrentRequestId").toString(), currentId);
  QCOMPARE(get<HttpRequestLibrary>(page, "protocolLibrary")->currentRequestId(),
           currentId);
  QCOMPARE(page.dirty(), wasDirty);
  for (int i = store->project().value("folders").toArray().size(); i < 128; ++i)
    QVERIFY(store->addFolder(QString("reserved-%1").arg(i), &error));
  rows = store->requests();
  auto overflow = rows[2].toObject();
  auto metadata = overflow.value("documentation").toObject();
  metadata["tags"] = QJsonArray{"overflow"};
  overflow["documentation"] = metadata;
  rows[2] = overflow;
  QVERIFY(store->setRequests(rows, &error));
  const auto project = store->project();
  const auto revision = store->revision();
  QVERIFY(!store->categorizeBackendApi(
      store->projectId(), store->environmentId(), revision, &error));
  QCOMPARE(store->requests(), rows);
  QCOMPARE(store->project(), project);
  QCOMPARE(store->revision(), revision);
  QCOMPARE(store->runtimeVariables(), runtime);
  QVERIFY(page.session()->entries().isEmpty());
}
void updateSnapshotReportsRetentionAccurately() {
  const auto parsed = openapi::parse(QJsonDocument(definition()).toJson(),
                                     "http://localhost:8000/openapi.json");
  openapi::ImportOptions options;
  options.projectName = "snapshot";
  options.baseUrl = "http://localhost:8000";
  QString error;
  const auto original = openapi::project(
      parsed, {operation(parsed, "GET"), operation(parsed, "POST")}, options,
      &error);
  const auto pid = original.value("project").toObject().value("id").toString();
  auto existing = original.value("requests").toArray();
  for (int i = 0; i < existing.size(); ++i) {
    auto request = existing[i].toObject();
    request["projectId"] = pid;
    existing[i] = request;
  }
  auto sensitive = existing.first().toObject();
  auto metadata = sensitive.value("documentation").toObject();
  metadata["example"] = QJsonObject{{"access_token", "metadata_only_secret"}};
  sensitive["documentation"] = metadata;
  auto editor = sensitive.value("editor").toObject();
  editor["body"] = "{\"note\":\"metadata_only_secret\"}";
  sensitive["editor"] = editor;
  const auto preview = httpTemplate::safeRequest(sensitive, false);
  QVERIFY(!preview.contains("documentation"));
  QVERIFY(!QJsonDocument(preview).toJson().contains("metadata_only_secret"));
  QVERIFY(httpTemplate::safeRequest(sensitive).contains("documentation"));
  QJsonObject incoming{{"schemaVersion", 2},
                       {"type", "portbridge-http-project"},
                       {"requests", QJsonArray{}}};
  QJsonArray catalogue{QJsonObject{
      {"method", "GET"}, {"path", "/users/{id}"}, {"importable", true}}};
  incoming["backendApiSourceSnapshot"] =
      QJsonObject{{"source", parsed.source}, {"operations", catalogue}};
  auto plan = openapi::mergePlan(existing, pid, incoming);
  QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
  QCOMPARE(plan.removed, 1);
  QCOMPARE(plan.unselected, 1);
  QCOMPARE(plan.unavailable, 0);
  QCOMPARE(plan.requests, existing);
  auto row = catalogue[0].toObject();
  row["importable"] = false;
  catalogue[0] = row;
  incoming["backendApiSourceSnapshot"] =
      QJsonObject{{"source", parsed.source}, {"operations", catalogue}};
  plan = openapi::mergePlan(existing, pid, incoming);
  QCOMPARE(plan.unavailable, 1);
  QCOMPARE(plan.unselected, 0);
  QCOMPARE(plan.removed, 1);
  incoming["backendApiSourceSnapshot"] =
      QJsonObject{{"source", parsed.source}, {"operations", QJsonArray{}}};
  plan = openapi::mergePlan(existing, pid, incoming);
  QCOMPARE(plan.removed, 2);
  QCOMPARE(plan.requests, existing);
  incoming["requests"] = existing;
  QVERIFY(!openapi::mergePlan(existing, pid, incoming).error.isEmpty());
  incoming["requests"] = QJsonArray{};
  catalogue.append(catalogue[0]);
  incoming["backendApiSourceSnapshot"] =
      QJsonObject{{"source", parsed.source}, {"operations", catalogue}};
  QVERIFY(!openapi::mergePlan(existing, pid, incoming).error.isEmpty());
  row["importable"] = "true";
  incoming["backendApiSourceSnapshot"] =
      QJsonObject{{"source", parsed.source}, {"operations", QJsonArray{row}}};
  QVERIFY(!openapi::mergePlan(existing, pid, incoming).error.isEmpty());
}
void directUpdatePreservesExecutionAndToken() {
  Server server;
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("update.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  QString error;
  const auto source = server.base() + "/definition";
  auto root = definition();
  auto paths = root.value("paths").toObject();
  auto users = paths.value("/users/{id}").toObject();
  auto getOperation = users.value("get").toObject();
  getOperation["tags"] = QJsonArray{"用户"};
  users["get"] = getOperation;
  paths["/users/{id}"] = users;
  root["paths"] = paths;
  auto parsed = openapi::parse(QJsonDocument(root).toJson(), source);
  openapi::ImportOptions options;
  options.projectName = "update";
  options.baseUrl = server.base() + "/app";
  QVERIFY(page.importBackendApiProject(
      openapi::project(parsed,
                       {operation(parsed, "GET"), operation(parsed, "POST")},
                       options, &error),
      &error));
  auto *store = page.projectStore();
  QVERIFY(store->addFolder("自定义", &error));
  auto rows = store->requests();
  QString existingId;
  for (int i = 0; i < rows.size(); ++i) {
    auto r = rows[i].toObject();
    if (r.value("documentation").toObject().value("method") == "GET") {
      existingId = r.value("id").toString();
      r["folder"] = "自定义";
      r["name"] = "本地命名";
      rows[i] = r;
    }
  }
  QVERIFY(store->setRequests(rows, &error));
  QVERIFY(store->setEnvironmentVariables({}, &error));
  QVERIFY(
      store->extract({{"status", 200},
                      {"body", QJsonObject{{"token", "update-runtime-token"}}}},
                     QJsonArray{QJsonObject{{"source", "json"},
                                            {"path", "$.token"},
                                            {"variable", "access_token"},
                                            {"secret", true}}},
                     store->projectId(), store->environmentId(), &error));
  const auto runtime = store->runtimeVariables(), project = store->project();
  const auto before = store->requests();
  getOperation["summary"] = "最新说明";
  getOperation["tags"] = QJsonArray{"后端新分类"};
  users["get"] = getOperation;
  users.remove("post");
  paths.remove(parsed.operations[operation(parsed, "POST")].path);
  paths["/users/{id}"] = users;
  paths["/health"] = QJsonObject{
      {"get", QJsonObject{
                  {"tags", QJsonArray{"健康"}},
                  {"responses",
                   QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}}}};
  root["paths"] = paths;
  server.document = QJsonDocument(root).toJson();
  BackendApiImportDialog dialog(
      page.backendApiSession(), [&] { return context(store); },
      [&] { return 512 - store->requests().size(); },
      [&](const QJsonObject &document, QString *why) {
        return page.importBackendApiProject(document, why);
      },
      true, &page, store, source, true);
  dialog.show();
  auto *primary = get<QPushButton>(dialog, "backendApiFetch");
  auto *steps = get<QStackedWidget>(dialog, "backendApiSteps");
  QCOMPARE(server.targets.size(), 0);
  primary->click();
  QTRY_COMPARE_WITH_TIMEOUT(steps->currentIndex(), 1, 5000);
  QCOMPARE(primary->text(), QString("预览更新差异"));
  auto *table = get<QTableView>(dialog, "backendApiOperations");
  int selected = 0;
  for (int i = 0; i < table->model()->rowCount(); ++i)
    selected += table->model()->index(i, 0).data(Qt::CheckStateRole).toInt() ==
                Qt::Checked;
  QCOMPARE(selected, 1);
  for (int i = 0; i < table->model()->rowCount(); ++i)
    if (table->model()->index(i, 2).data().toString() == "/health") {
      QVERIFY(table->model()->index(i, 4).data().toString().startsWith("新增"));
      QVERIFY(table->model()->setData(table->model()->index(i, 0), Qt::Checked,
                                      Qt::CheckStateRole));
    }
  int confirmations = 0;
  bool accept = false, policyPreviewCorrect = false;
  QTimer driver;
  driver.setInterval(20);
  connect(&driver, &QTimer::timeout, &dialog, [&] {
    for (auto *widget : QApplication::topLevelWidgets()) {
      if (widget->objectName() != "backendApiMergeDialog")
        continue;
      QVERIFY(get<QLabel>(*widget, "backendApiMergeSummary")
                  ->text()
                  .contains("定义未返回1"));
      if (accept) {
        auto *changes = get<QTableWidget>(*widget, "backendApiMergeChanges");
        for (int i = 0; i < changes->rowCount(); ++i)
          if (changes->item(i, 1)->text() == "GET" &&
              changes->item(i, 2)->text() == "/users/{id}") {
            changes->selectRow(i);
            auto *choice =
                get<QComboBox>(*widget, "backendApiMergePolicy-name");
            choice->setCurrentIndex(2);
            const auto remotePreview =
                get<QPlainTextEdit>(*widget, "backendApiMergeDifference")
                    ->toPlainText();
            choice->setCurrentIndex(0);
            const auto keptPreview =
                get<QPlainTextEdit>(*widget, "backendApiMergeDifference")
                    ->toPlainText();
            policyPreviewCorrect = remotePreview.contains("执行配置 / name") &&
                                   !keptPreview.contains("执行配置 / name") &&
                                   changes->currentRow() == i;
            break;
          }
      }
      ++confirmations;
      get<QPushButton>(*widget, accept ? "backendApiMergeApply"
                                       : "backendApiMergeCancel")
          ->click();
    }
  });
  driver.start();
  primary->click();
  QTRY_COMPARE_WITH_TIMEOUT(confirmations, 1, 5000);
  QTRY_VERIFY_WITH_TIMEOUT(primary->isEnabled(), 5000);
  QCOMPARE(store->requests(), before);
  QCOMPARE(steps->currentIndex(), 1);
  accept = true;
  primary->click();
  QTRY_COMPARE_WITH_TIMEOUT(dialog.result(), int(QDialog::Accepted), 5000);
  driver.stop();
  QVERIFY(policyPreviewCorrect);
  QCOMPARE(store->requests().size(), 3);
  for (const auto &value : store->requests()) {
    auto request = value.toObject();
    const auto metadata = request.value("documentation").toObject();
    if (request.value("id").toString() == existingId) {
      QCOMPARE(metadata.value("summary").toString(), QString("最新说明"));
      QCOMPARE(request.value("folder").toString(), QString("自定义"));
      request.remove("documentation");
      for (const auto &previous : before) {
        auto local = previous.toObject();
        if (local.value("id").toString() == existingId) {
          local.remove("documentation");
          QCOMPARE(request, local);
        }
      }
    } else if (metadata.value("path") == "/health") {
      QCOMPARE(request.value("folder").toString(), QString("健康"));
    } else {
      QVERIFY(before.contains(value));
    }
  }
  QCOMPARE(store->environment().value("variables"),
           project.value("environments")
               .toArray()
               .first()
               .toObject()
               .value("variables"));
  QCOMPARE(store->runtimeVariables(), runtime);
  QCOMPARE(server.targets.size(), 1);
  QVERIFY(page.session()->entries().isEmpty());
}
void fileUpdateWithNoRemainingOperations() {
  QTemporaryDir tmp;
  const auto path = tmp.filePath("definition.json");
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(QJsonDocument(definition()).toJson());
  file.close();
  const auto source = QUrl::fromLocalFile(QFileInfo(path).canonicalFilePath())
                          .toString(QUrl::FullyEncoded);
  QSettings settings(tmp.filePath("empty-file.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  const auto parsed =
      openapi::parse(QJsonDocument(definition()).toJson(), source);
  QString error;
  QVERIFY(page.importBackendApiProject(
      projectDoc(parsed, operation(parsed, "GET"), "http://localhost:8000"),
      &error));
  auto *store = page.projectStore();
  const auto before = store->requests();
  auto root = definition();
  root["paths"] = QJsonObject{};
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  file.write(QJsonDocument(root).toJson());
  file.close();
  BackendApiImportDialog dialog(
      page.backendApiSession(), [&] { return context(store); },
      [&] { return 512 - store->requests().size(); },
      [&](const QJsonObject &document, QString *why) {
        return page.importBackendApiProject(document, why);
      },
      true, &page, store, source, true);
  dialog.show();
  QCOMPARE(get<QComboBox>(dialog, "backendApiSourceKind")->currentIndex(), 1);
  auto *primary = get<QPushButton>(dialog, "backendApiFetch");
  primary->click();
  QTRY_COMPARE_WITH_TIMEOUT(
      get<QStackedWidget>(dialog, "backendApiSteps")->currentIndex(), 1, 5000);
  QCOMPARE(get<QTableView>(dialog, "backendApiOperations")->model()->rowCount(),
           0);
  QVERIFY(primary->isEnabled());
  bool summaryCorrect = false;
  QTimer driver;
  driver.setInterval(20);
  connect(&driver, &QTimer::timeout, &dialog, [&] {
    for (auto *widget : QApplication::topLevelWidgets())
      if (widget->objectName() == "backendApiMergeDialog") {
        summaryCorrect = get<QLabel>(*widget, "backendApiMergeSummary")
                             ->text()
                             .contains("定义未返回1");
        get<QPushButton>(*widget, "backendApiMergeApply")->click();
      }
  });
  driver.start();
  primary->click();
  QTRY_COMPARE_WITH_TIMEOUT(dialog.result(), int(QDialog::Accepted), 5000);
  driver.stop();
  QVERIFY(summaryCorrect);
  QCOMPARE(store->requests(), before);
  QVERIFY(page.session()->entries().isEmpty());
}
