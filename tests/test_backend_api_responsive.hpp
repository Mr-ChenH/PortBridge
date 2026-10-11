void largeDefinitionResponsiveImport() {
  Server server;
  QJsonObject paths;
  for (int i = 0; i < 2000; ++i) {
    const QJsonObject response{
        {"description", "ok"},
        {"content",
         QJsonObject{
             {"application/json",
              QJsonObject{
                  {"schema",
                   QJsonObject{
                       {"type", "object"},
                       {"properties",
                        QJsonObject{
                            {"id", QJsonObject{{"type", "integer"}}},
                            {"name", QJsonObject{{"type", "string"}}}}}}}}}}}};
    const QJsonObject operation{
        {"operationId", QString("operation-%1").arg(i)},
        {"summary", QString("接口 %1").arg(i)},
        {"description", QString(2500, 'x')},
        {"tags", QJsonArray{QString("group-%1").arg(i % 7)}},
        {"responses", QJsonObject{{"200", response}}}};
    paths[QString("/many/%1").arg(i)] = QJsonObject{{"get", operation}};
  }
  server.document =
      QJsonDocument(
          QJsonObject{
              {"openapi", "3.2.0"},
              {"info",
               QJsonObject{{"title", "large definition"}, {"version", "1"}}},
              {"servers", QJsonArray{QJsonObject{{"url", server.base()}}}},
              {"paths", paths}})
          .toJson(QJsonDocument::Compact);
  qInfo() << "large stage fixture ready" << server.document.size();
  QVERIFY(server.document.size() < openapi::DocumentLimit);
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("large-import.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  int submissions = 0;
  qint64 submitMs = 0;
  BackendApiImportDialog dialog(
      page.backendApiSession(), [&] { return context(page.projectStore()); },
      [] { return 512; },
      [&](const QJsonObject &document, QString *error) {
        ++submissions;
        qInfo() << "large stage submit";
        QElapsedTimer submitClock;
        submitClock.start();
        const auto ok = page.importBackendApiProject(document, error);
        submitMs = submitClock.elapsed();
        qInfo() << "large stage submitted" << ok << *error << "submit ms"
                << submitMs;
        return ok;
      },
      true, &page);
  dialog.show();
  QTest::qWait(30);
  QVERIFY(!get<QWidget>(dialog, "backendApiAdvancedContent")->isVisible());
  QElapsedTimer clock;
  clock.start();
  qint64 previous = clock.elapsed(), maxGap = 0;
  QString maxGapStage, stage = "fetch";
  int ticks = 0;
  QTimer heartbeat;
  heartbeat.setInterval(5);
  connect(&heartbeat, &QTimer::timeout, &dialog, [&] {
    const auto now = clock.elapsed();
    if (now - previous > maxGap) {
      maxGap = now - previous;
      maxGapStage = stage;
    }
    previous = now;
    ++ticks;
  });
  heartbeat.start();
  get<QLineEdit>(dialog, "backendApiDocumentUrl")
      ->setText(server.base() + "/openapi.json");
  auto *action = get<QPushButton>(dialog, "backendApiFetch");
  auto *steps = get<QStackedWidget>(dialog, "backendApiSteps");
  qInfo() << "large stage fetch";
  action->click();
  QTRY_COMPARE_WITH_TIMEOUT(steps->currentIndex(), 1, 15000);
  qInfo() << "large stage preview";
  stage = "selection-and-settings";
  auto *table = get<QTableView>(dialog, "backendApiOperations");
  QCOMPARE(table->model()->rowCount(), 2000);
  QSignalSpy updates(table->model(), &QAbstractItemModel::dataChanged);
  QElapsedTimer selection;
  selection.start();
  get<QPushButton>(dialog, "backendApiSelectVisible")->click();
  const auto selectionMs = selection.elapsed();
  QCOMPARE(updates.count(), 1);
  int selected = 0;
  for (int i = 0; i < table->model()->rowCount(); ++i)
    selected += table->model()->index(i, 0).data(Qt::CheckStateRole).toInt() ==
                Qt::Checked;
  QCOMPARE(selected, 512);
  QVERIFY2(selectionMs < 750,
           qPrintable(QString("Bulk select blocked %1 ms").arg(selectionMs)));
  get<QComboBox>(dialog, "backendApiFilter")->setCurrentIndex(3);
  QCOMPARE(table->model()->rowCount(), 512);
  get<QPushButton>(dialog, "backendApiClearVisible")->click();
  QCOMPARE(table->model()->rowCount(), 0);
  get<QComboBox>(dialog, "backendApiFilter")->setCurrentIndex(0);
  get<QLineEdit>(dialog, "backendApiSearch")->setText("/many/1");
  get<QPushButton>(dialog, "backendApiSelectVisible")->click();
  get<QLineEdit>(dialog, "backendApiSearch")->clear();
  get<QPushButton>(dialog, "backendApiSelectVisible")->click();
  qInfo() << "large stage selected" << selectionMs;
  QElapsedTimer settingsTime;
  settingsTime.start();
  action->click();
  QCOMPARE(steps->currentIndex(), 2);
  QVERIFY(
      !get<QWidget>(dialog, "backendApiImportAdvancedContent")->isVisible());
  for (int i = 0; i < 20; ++i)
    get<QLineEdit>(dialog, "backendApiProjectName")
        ->setText(QString("large-%1").arg(i));
  get<QCheckBox>(dialog, "backendApiConfirmTarget")->setChecked(true);
  const auto settingsMs = settingsTime.elapsed();
  QVERIFY2(settingsMs < 750,
           qPrintable(QString("Settings blocked %1 ms").arg(settingsMs)));
  QVERIFY(action->isEnabled());
  const int ticksBefore = ticks;
  qInfo() << "large stage preparing" << settingsMs;
  stage = "prepare-and-submit";
  action->click();
  QCOMPARE(submissions, 0); // Preparation cannot submit inline on the GUI.
  QVERIFY(!steps->isEnabled());
  QVERIFY(action->text().contains(QStringLiteral("取消准备")));
  QTRY_COMPARE_WITH_TIMEOUT(dialog.result(), int(QDialog::Accepted), 15000);
  maxGap = std::max(maxGap, clock.elapsed() - previous);
  heartbeat.stop();
  QCOMPARE(submissions, 1);
  QCOMPARE(page.projectStore()->requests().size(), 512);
  QSet<QString> importedAddresses;
  for (const auto &value : page.projectStore()->requests()) {
    const auto request = value.toObject();
    const auto metadata = request.value("documentation").toObject();
    const auto expected = "{{base_url}}" + metadata.value("path").toString();
    QCOMPARE(request.value("params").toObject().value("url").toString(),
             expected);
    QCOMPARE(request.value("editor").toObject().value("baseUrl").toString(),
             expected);
    QCOMPARE(request.value("name").toString(),
             metadata.value("summary").toString());
    importedAddresses.insert(expected);
  }
  QCOMPARE(importedAddresses.size(), 512);
  QVERIFY(ticks > ticksBefore);
  QCOMPARE(server.targets, QStringList({"/openapi.json"}));
  QVERIFY(page.session()->latestResponse().isEmpty());
  qInfo() << "large import bytes" << server.document.size() << "select ms"
          << selectionMs << "settings ms" << settingsMs
          << "max GUI heartbeat gap ms" << maxGap << "stage" << maxGapStage
          << "submit ms" << submitMs << "ticks" << ticks;
  QVERIFY2(maxGap < 1200, qPrintable(QString("GUI stalled %1 ms").arg(maxGap)));

  // Update the same large source with a full request library. Preparing and
  // confirming a 512-request update must preserve IDs, folders and execution.
  const auto beforeUpdate = page.projectStore()->requests();
  for (auto it = paths.begin(); it != paths.end(); ++it) {
    auto item = it.value().toObject();
    auto operation = item.value("get").toObject();
    operation["summary"] = operation.value("summary").toString() + " updated";
    item["get"] = operation;
    it.value() = item;
  }
  auto root = QJsonDocument::fromJson(server.document).object();
  root["paths"] = paths;
  server.document = QJsonDocument(root).toJson(QJsonDocument::Compact);
  BackendApiImportDialog updateDialog(
      page.backendApiSession(), [&] { return context(page.projectStore()); },
      [] { return 0; },
      [&](const QJsonObject &document, QString *error) {
        return page.importBackendApiProject(document, error);
      },
      true, &page, page.projectStore(), server.base() + "/openapi.json", true);
  updateDialog.show();
  maxGap = 0;
  maxGapStage.clear();
  stage = "update-fetch";
  previous = clock.elapsed();
  heartbeat.start();
  auto *updateAction = get<QPushButton>(updateDialog, "backendApiFetch");
  updateAction->click();
  QTRY_COMPARE_WITH_TIMEOUT(
      get<QStackedWidget>(updateDialog, "backendApiSteps")->currentIndex(), 1,
      15000);
  auto *updateTable = get<QTableView>(updateDialog, "backendApiOperations");
  int updateSelected = 0;
  for (int i = 0; i < updateTable->model()->rowCount(); ++i)
    updateSelected +=
        updateTable->model()->index(i, 0).data(Qt::CheckStateRole).toInt() ==
        Qt::Checked;
  QCOMPARE(updateSelected, 512);
  QTimer confirmUpdate;
  confirmUpdate.setInterval(20);
  connect(&confirmUpdate, &QTimer::timeout, &updateDialog, [&] {
    for (auto *widget : QApplication::topLevelWidgets())
      if (widget->objectName() == "backendApiMergeDialog")
        get<QPushButton>(*widget, "backendApiMergeApply")->click();
  });
  confirmUpdate.start();
  stage = "update-prepare-confirm-commit";
  updateAction->click();
  QTRY_COMPARE_WITH_TIMEOUT(updateDialog.result(), int(QDialog::Accepted),
                            15000);
  maxGap = std::max(maxGap, clock.elapsed() - previous);
  heartbeat.stop();
  confirmUpdate.stop();
  const auto afterUpdate = page.projectStore()->requests();
  QCOMPARE(afterUpdate.size(), 512);
  for (int i = 0; i < afterUpdate.size(); ++i) {
    auto before = beforeUpdate[i].toObject(), after = afterUpdate[i].toObject();
    QVERIFY(after.value("documentation")
                .toObject()
                .value("summary")
                .toString()
                .endsWith(" updated"));
    before.remove("documentation");
    after.remove("documentation");
    QCOMPARE(after, before);
  }
  QCOMPARE(server.targets, QStringList({"/openapi.json", "/openapi.json"}));
  QVERIFY(page.session()->latestResponse().isEmpty());
  qInfo() << "large update requests" << afterUpdate.size()
          << "max GUI heartbeat gap ms" << maxGap << "stage" << maxGapStage;
  QVERIFY2(maxGap < 1200,
           qPrintable(QString("Update GUI stalled %1 ms").arg(maxGap)));
}
void plainImportValidationRemainsAtomic() {
  const QJsonObject operation{
      {"responses", QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}};
  const auto parsed = openapi::parse(
      QJsonDocument(
          QJsonObject{{"openapi", "3.2.0"},
                      {"info", QJsonObject{{"title", "plain imports"},
                                           {"version", "1"}}},
                      {"paths",
                       QJsonObject{{"/one", QJsonObject{{"get", operation}}},
                                   {"/two", QJsonObject{{"get", operation}}}}}})
          .toJson());
  QVERIFY(parsed.error.isEmpty());
  openapi::ImportOptions options;
  options.projectName = "plain imports";
  options.baseUrl = "http://127.0.0.1:1";
  QString error;
  auto document = openapi::project(parsed, QSet<int>{0, 1}, options, &error);
  QVERIFY2(error.isEmpty(), qPrintable(error));
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("plain.ini"), QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  const auto before = page.projectStore()->revision();
  for (const auto *fault :
       {"method", "headers", "body", "metadata", "address"}) {
    auto invalid = document;
    auto requests = invalid.value("requests").toArray();
    auto second = requests[1].toObject();
    auto params = second.value("params").toObject();
    auto editor = second.value("editor").toObject();
    if (QString(fault) == "method")
      params["method"] = "TRACE";
    if (QString(fault) == "headers")
      editor["headers"] = QJsonObject{};
    if (QString(fault) == "body") {
      editor["bodyKind"] = 2;
      editor["body"] = "{broken";
    }
    if (QString(fault) == "address") {
      const auto oversized = "{{base_url}}/" + QString(4100, 'x');
      editor["baseUrl"] = oversized;
      params["url"] = oversized;
    }
    if (QString(fault) == "metadata")
      second["documentation"] = "invalid metadata";
    second["params"] = params;
    second["editor"] = editor;
    requests[1] = second;
    invalid["requests"] = requests;
    QVERIFY(!page.importBackendApiProject(invalid, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(page.projectStore()->revision(), before);
    QVERIFY(page.projectStore()->requests().isEmpty());
  }
  QVERIFY2(page.importBackendApiProject(document, &error), qPrintable(error));
  QCOMPARE(page.projectStore()->requests().size(), 2);
  QSet<QString> addresses;
  for (const auto &value : page.projectStore()->requests())
    addresses.insert(value.toObject()
                         .value("editor")
                         .toObject()
                         .value("baseUrl")
                         .toString());
  QCOMPARE(addresses, QSet<QString>({"{{base_url}}/one", "{{base_url}}/two"}));
  QVERIFY(page.session()->latestResponse().isEmpty());
}
void asynchronousImportCancellationAndContext() {
  Server server;
  ProtocolDebugSession session(ProtocolDebugSession::Mode::Http);
  QJsonObject current{{"revision", 1}};
  int submissions = 0;
  BackendApiImportDialog dialog(
      &session, [&] { return current; }, [] { return 512; },
      [&](const QJsonObject &, QString *) {
        ++submissions;
        return true;
      },
      true);
  dialog.show();
  get<QLineEdit>(dialog, "backendApiDocumentUrl")
      ->setText(server.base() + "/openapi.json");
  auto *action = get<QPushButton>(dialog, "backendApiFetch");
  action->click();
  QTRY_COMPARE_WITH_TIMEOUT(
      get<QStackedWidget>(dialog, "backendApiSteps")->currentIndex(), 1, 5000);
  get<QPushButton>(dialog, "backendApiSelectVisible")->click();
  action->click();
  get<QCheckBox>(dialog, "backendApiConfirmTarget")->setChecked(true);
  QVERIFY(action->isEnabled());
  action->click();
  dialog.reject(); // Cancels preparation, keeps selection, never submits.
  QTest::qWait(150);
  QCOMPARE(submissions, 0);
  QVERIFY(action->isEnabled());
  action->click();
  current["revision"] = 2;
  QTRY_VERIFY_WITH_TIMEOUT(get<QLabel>(dialog, "backendApiFooterStatus")
                               ->text()
                               .contains(QStringLiteral("未提交")),
                           5000);
  QVERIFY(action->isEnabled());
  QCOMPARE(submissions, 0);
  dialog.done(QDialog::Rejected);
}
void documentationTabsRenderOnDemand() {
  HttpDocumentationView view(false);
  const auto parsed = openapi::parse(QJsonDocument(definition()).toJson());
  QVERIFY(parsed.error.isEmpty());
  auto documentation = parsed.operations.first().documentation;
  documentation["description"] = "readable description";
  view.setDocumentation(documentation);
  auto *tabs = get<QTabWidget>(view, "httpDocumentationTabs");
  QVERIFY(tabs->count() >= 6);
  QCOMPARE(view.findChildren<QTreeView *>().size(),
           0); // description initially visible
  int response = -1, raw = -1;
  for (int i = 0; i < tabs->count(); ++i) {
    if (tabs->widget(i)->property("section") == "responses")
      response = i;
    if (tabs->widget(i)->property("section") == "raw")
      raw = i;
  }
  QVERIFY(response >= 0 && raw >= 0);
  tabs->setCurrentIndex(response);
  QCOMPARE(view.findChildren<QTreeView *>().size(), 1);
  tabs->setCurrentIndex(raw);
  QVERIFY(!tabs->widget(raw)
               ->findChild<QPlainTextEdit *>()
               ->toPlainText()
               .isEmpty());
  QCOMPARE(view.findChildren<QTreeView *>().size(), 1);
}
