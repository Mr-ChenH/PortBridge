// Include inside BackendApiTest's private slots, outside its existing Q_MOC_RUN
// branch. Uses the helpers and Qt includes already present in
// test_backend_api.cpp.
#ifdef Q_MOC_RUN
void workbenchDocumentationHierarchyIsReadOnlyAndLazy();
void workbenchDocumentationFormExamplesRequireUsableText();
void workbenchMergePoliciesCollapseAndRefreshCurrentRow();
void workbenchFileSourceWaitsForExplicitRead();
#else
void workbenchDocumentationHierarchyIsReadOnlyAndLazy() {
  HttpDocumentationView view(true);
  QJsonObject documentation{
      {"summary", "Query account"},
      {"method", "GET"},
      {"path", "/accounts/{id}"},
      {"description", "Read an account."},
      {"source", "http://localhost:8080/openapi.json"},
      {"version", "3.1.0"},
      {"parameters",
       QJsonArray{QJsonObject{{"name", "id"},
                              {"in", "path"},
                              {"required", true},
                              {"description", "Account identifier"},
                              {"schema", QJsonObject{{"type", "integer"}}}}}},
      {"responses", QJsonObject{{"200", QJsonObject{{"description", "ok"}}}}}};
  view.setDocumentation(documentation);
  view.resize(900, 600);
  view.show();
  QCOMPARE(get<QLabel>(view, "httpDocumentationHeading")->text(),
           QString("Query account"));
  QCOMPARE(get<QLabel>(view, "httpDocumentationEndpoint")->text(),
           QString("GET  /accounts/{id}"));
  QVERIFY(!get<QLabel>(view, "httpDocumentationMetadata")
               ->text()
               .contains("Read an account."));
  QVERIFY(get<QLabel>(view, "httpDocumentationMetadata")
              ->text()
              .contains(QStringLiteral("不是实际响应")));
  auto *tabs = get<QTabWidget>(view, "httpDocumentationTabs");
  QCOMPARE(view.findChildren<QTreeView *>().size(), 0);
  QCOMPARE(view.findChildren<QTableView *>().size(), 0);
  auto selectSection = [&](const char *section) {
    for (int i = 0; i < tabs->count(); ++i)
      if (tabs->widget(i)->property("section").toString() == section) {
        tabs->setCurrentIndex(i);
        return;
      }
  };
  selectSection("parameters");
  auto *parameters = get<QTableView>(view, "httpDocumentationParameters");
  QCOMPARE(parameters->model()->rowCount(), 1);
  QCOMPARE(parameters->model()->index(0, 0).data().toString(), QString("id"));
  QVERIFY(!(parameters->model()->flags(parameters->model()->index(0, 0)) &
            Qt::ItemIsEditable));
  QCOMPARE(parameters->model()->index(0, 4).data().toString(),
           QStringLiteral("未提供"));
  selectSection("responses");
  QCOMPARE(view.findChildren<QTreeView *>().size(), 1);
  QVERIFY(get<QLabel>(view, "httpDocumentationExampleStatus")
              ->text()
              .contains(QStringLiteral("文档未提供示例")));
  selectSection("parameters");
  QCOMPARE(get<QTableView>(*tabs->currentWidget(), "httpDocumentationParameters"), parameters);
  view.setDocumentation(documentation);
  QCOMPARE(get<QTableView>(*tabs->currentWidget(), "httpDocumentationParameters"), parameters);
  selectSection("responses");
  auto *schemaView = get<QTreeView>(*tabs->currentWidget(), "httpDocumentationSchema");
  QCOMPARE(schemaView->model()->index(0, 1).data().toString(),
           QString("object"));
  auto typed = documentation;
  typed["requestBody"] = QJsonObject{
      {"content",
       QJsonObject{
           {"application/json",
            QJsonObject{
                {"schema",
                 QJsonObject{
                     {"type", "object"},
                     {"required", QJsonArray{"name"}},
                     {"properties",
                      QJsonObject{
                          {"name", QJsonObject{{"type", "string"}}}}}}}}}}}};
  view.setDocumentation(typed);
  selectSection("requestBody");
  schemaView = get<QTreeView>(*tabs->currentWidget(), "httpDocumentationSchema");
  QStringList values;
  std::function<void(const QModelIndex &)> collectTypes =
      [&](const QModelIndex &parent) {
        for (int i = 0; i < schemaView->model()->rowCount(parent); ++i) {
          values << schemaView->model()->index(i, 1, parent).data().toString();
          collectTypes(schemaView->model()->index(i, 0, parent));
        }
      };
  collectTypes({});
  QVERIFY(values.contains("object"));
  QVERIFY(values.contains("array"));
  QVERIFY(values.contains("string"));
  QVERIFY(!values.contains(QStringLiteral("对象")));
  QVERIFY(!values.contains(QStringLiteral("数组")));
  QCOMPARE(view.documentation(), typed);
  view.setDocumentation(documentation);
  selectSection("parameters");
  parameters = get<QTableView>(*tabs->currentWidget(), "httpDocumentationParameters");
  QCOMPARE(parameters->model()->rowCount(), 1);
  view.setDocumentation(documentation);
  QCOMPARE(get<QTableView>(*tabs->currentWidget(), "httpDocumentationParameters"), parameters);
  QVERIFY(!get<QPushButton>(view, "httpApplyDocumentExample")->isEnabled());
  QCOMPARE(view.documentation().value("description"),
           documentation.value("description"));
}
void workbenchDocumentationFormExamplesRequireUsableText() {
  HttpDocumentationView view(true);
  QSignalSpy applied(&view, &HttpDocumentationView::applyExamples);
  auto *action = get<QPushButton>(view, "httpApplyDocumentExample");
  const QString sentinel = "C:/private/upload-sentinel.txt";
  auto formRow = [](const QString &key, const QString &example,
                    const QString &kind = QString()) {
    QJsonObject row{{"key", key}, {"value", ""}, {"example", example}};
    if (!kind.isEmpty())
      row["kind"] = kind;
    return row;
  };
  const auto text = formRow("caption", "Safe caption", "text");
  auto file = formRow("attachment", sentinel, "file");
  file["value"] = "C:/private/explicit-user-selection.txt";
  const auto privateRow = formRow("api_key", "private-example");
  const auto mixed = QJsonArray{file, privateRow, text};
  struct Case {
    const char *name;
    QJsonArray rows;
    bool enabled;
  };
  const QList<Case> cases{
      {"text only", QJsonArray{text}, true},
      {"implicit text kind", QJsonArray{formRow("caption", "Text")}, true},
      {"file only", QJsonArray{file}, false},
      {"private only", QJsonArray{privateRow}, false},
      {"private reference", QJsonArray{formRow("PASSWORD", "{{password}}")},
       false},
      {"empty example", QJsonArray{formRow("caption", "")}, false},
      {"whitespace example", QJsonArray{formRow("caption", " \n ")}, false},
      {"empty key", QJsonArray{formRow("", "Text")}, false},
      {"masked example",
       QJsonArray{formRow("caption", QStringLiteral("[已遮蔽]"))}, false},
      {"masked credential notice",
       QJsonArray{formRow("caption", QStringLiteral("Bearer [已遮蔽]"))},
       false},
      {"depth notice",
       QJsonArray{formRow("caption", QStringLiteral("[结构过深]"))}, false},
      {"missing example",
       QJsonArray{QJsonObject{{"key", "caption"}, {"value", "saved text"}}},
       false},
      {"nontext form example",
       QJsonArray{QJsonObject{{"key", "caption"}, {"example", 12}}}, false},
      {"literal reference", QJsonArray{formRow("caption", "{{message}}")},
       true},
      {"mixed safe text with file/private", mixed, true},
      {"no examples", QJsonArray{}, false}};
  auto showRows = [&](const QJsonArray &rows) {
    view.setDocumentation(
        QJsonObject{{"method", "POST"},
                    {"path", "/form"},
                    {"description", "Read-only form definition"},
                    {"formExamples", rows}});
  };
  for (const auto &test : cases) {
    showRows(test.rows);
    QVERIFY2(action->isEnabled() == test.enabled, test.name);
    QCOMPARE(applied.count(), 0);
    QCOMPARE(view.documentation().value("formExamples").toArray(), test.rows);
    QCOMPARE(view.findChildren<QTreeView *>().size(), 0);
    QCOMPARE(view.findChildren<QTableView *>().size(), 0);
    const auto editors = view.findChildren<QPlainTextEdit *>();
    QCOMPARE(editors.size(), 1);
    QVERIFY(editors.first()->isReadOnly());
  }
  // Existing parameter/default sources must not make file/private/masked-only
  // definitions appear applicable, but scalar zero and false remain usable.
  for (const auto &parameter : QJsonArray{
           QJsonObject{
               {"name", "api_key"}, {"in", "query"}, {"example", "secret"}},
           QJsonObject{{"name", "upload"},
                       {"in", "formData"},
                       {"type", "file"},
                       {"example", sentinel}},
           QJsonObject{{"name", "caption"},
                       {"in", "query"},
                       {"example", QStringLiteral("[已遮蔽]")}},
           QJsonObject{{"name", "caption"},
                       {"in", "query"},
                       {"schema", QJsonObject{{"default", ""}}}}}) {
    view.setDocumentation(QJsonObject{{"method", "POST"},
                                      {"path", "/form"},
                                      {"parameters", QJsonArray{parameter}}});
    QVERIFY(!action->isEnabled());
  }
  for (const auto &example : QJsonArray{0, false, "{{message}}"}) {
    view.setDocumentation(QJsonObject{
        {"method", "POST"},
        {"path", "/form"},
        {"parameters", QJsonArray{QJsonObject{
                           {"name", "caption"},
                           {"in", "query"},
                           {"schema", QJsonObject{{"default", example}}}}}}});
    QVERIFY(action->isEnabled());
  }
  view.setDocumentation(
      QJsonObject{{"method", "POST"},
                  {"path", "/form"},
                  {"bodyExample", QStringLiteral("[已遮蔽]")}});
  QVERIFY(!action->isEnabled());
  showRows(mixed);
  const auto snapshot = view.documentation();
  view.show();
  // Confirmation only emits intent; the view never applies or resolves rows.
  for (const auto role : {QMessageBox::RejectRole, QMessageBox::AcceptRole,
                          QMessageBox::DestructiveRole}) {
    QTimer::singleShot(0, &view, [&view, role] {
      auto *confirmation =
          get<QMessageBox>(view, "httpDocumentExampleConfirmation");
      for (auto *button : confirmation->buttons())
        if (confirmation->buttonRole(button) == role) {
          button->click();
          return;
        }
      qFatal("Missing example confirmation role");
    });
    action->click();
    QCOMPARE(view.documentation(), snapshot);
    QCOMPARE(view.documentation()
                 .value("formExamples")
                 .toArray()
                 .first()
                 .toObject()
                 .value("example")
                 .toString(),
             sentinel);
    QCOMPARE(applied.count(), role == QMessageBox::RejectRole   ? 0
                              : role == QMessageBox::AcceptRole ? 1
                                                                : 2);
  }
  QCOMPARE(applied.at(0).at(0).toBool(), false);
  QCOMPARE(applied.at(1).at(0).toBool(), true);
  view.setDocumentation({});
  QVERIFY(!action->isEnabled());
}
void workbenchMergePoliciesCollapseAndRefreshCurrentRow() {
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("workbench-merge.ini"), QSettings::IniFormat);
  HttpProjectStore store(&settings);
  const auto parsed = openapi::parse(QJsonDocument(definition()).toJson(),
                                     "http://localhost:8080/openapi.json");
  QVERIFY(parsed.error.isEmpty());
  const int at = operation(parsed, "GET");
  QVERIFY(at >= 0);
  auto local = projectDoc(parsed, at, "http://localhost:8080")
                   .value("requests")
                   .toArray()
                   .first()
                   .toObject();
  local["id"] = "workbench-existing";
  local["projectId"] = store.projectId();
  local["name"] = "Local account name";
  const int secondAt = operation(parsed, "POST");
  QVERIFY(secondAt >= 0);
  auto secondLocal = projectDoc(parsed, secondAt, "http://localhost:8080")
                         .value("requests")
                         .toArray()
                         .first()
                         .toObject();
  secondLocal["id"] = "workbench-second";
  secondLocal["projectId"] = store.projectId();
  secondLocal["name"] = "Local second operation";
  QString error;
  QVERIFY2(store.setRequests(QJsonArray{local, secondLocal}, &error),
           qPrintable(error));
  auto remote = local;
  remote["name"] = "Remote account name";
  auto secondRemote = secondLocal;
  secondRemote["name"] = "Remote second operation";
  QJsonObject incoming{
      {"schemaVersion", 2},
      {"type", "portbridge-http-project"},
      {"requests", QJsonArray{remote, secondRemote}},
      // Incoming presets must not silently override the displayed defaults.
      {"backendApiMergeOptions",
       QJsonObject{{"name", "remote"}, {"matchOperationId", true}}}};
  const auto before = store.requests();
  const auto revision = store.revision();
  QWidget parent;
  parent.setProperty("darkTheme", true);
  for (const auto size : {QSize(740, 480), QSize(984, 650)}) {
    bool collapsed = false, expanded = false, currentRowRefresh = false,
         actionFits = false, rowsFit = false, identityFits = false,
         policiesReachable = false, callbackCompleted = false;
    QTimer::singleShot(40, &parent, [&] {
      auto *dialog = parent.findChild<QDialog *>("backendApiMergeDialog");
      if (!dialog)
        return;
      // A diagnostic assertion returns from this callback, so always close
      // the modal dialog even when the geometry/interaction checks fail.
      const auto closeOnReturn = qScopeGuard([dialog] { dialog->reject(); });
      dialog->resize(size);
      QTest::qWait(20);
      QCOMPARE(dialog->size(), size);
      auto *advanced =
          get<QGroupBox>(*dialog, "backendApiMergeAdvancedPolicies");
      auto *content = get<QScrollArea>(*dialog, "backendApiMergePolicyContent");
      auto *context =
          get<QScrollArea>(*dialog, "backendApiMergeContextContent");
      auto *table = get<QTableWidget>(*dialog, "backendApiMergeChanges");
      auto *name = get<QComboBox>(*dialog, "backendApiMergePolicy-name");
      auto *delta = get<QPlainTextEdit>(*dialog, "backendApiMergeDifference");
      auto *identity = get<QLabel>(*dialog, "backendApiMergeSelectedOperation");
      collapsed = !advanced->isChecked() && !content->isVisible() &&
                  !get<QCheckBox>(*dialog, "backendApiMergeMatchOperationId")
                       ->isChecked();
      for (const auto *group :
           {"name", "folder", "address", "parameters", "body", "auth"}) {
        const auto id = QString("backendApiMergePolicy-%1").arg(group);
        collapsed &=
            get<QComboBox>(*dialog, qPrintable(id))->currentData() == "keep";
      }
      advanced->setChecked(true);
      QTest::qWait(20);
      expanded = content->isVisible();
      context->ensureWidgetVisible(content, 0, 0);
      content->verticalScrollBar()->setValue(
          content->verticalScrollBar()->maximum());
      QTest::qWait(20);
      auto *auth = get<QComboBox>(*dialog, "backendApiMergePolicy-auth");
      context->ensureWidgetVisible(auth, 0, 0);
      QTest::qWait(20);
      const auto authRect =
          QRect(auth->mapTo(content->viewport(), QPoint()), auth->size());
      const auto visibleAuthRect =
          QRect(auth->mapTo(context->viewport(), QPoint()), auth->size());
      policiesReachable = content->verticalScrollBar()->maximum() > 0 &&
                          content->viewport()->rect().contains(authRect) &&
                          context->viewport()->rect().contains(visibleAuthRect);
      content->verticalScrollBar()->setValue(0);
      QTest::qWait(20);
      QCOMPARE(table->rowCount(), 2);
      const auto secondRect = table->visualItemRect(table->item(1, 2));
      rowsFit = !secondRect.isEmpty() &&
                table->viewport()->rect().contains(secondRect) &&
                table->viewport()->height() >=
                    table->rowHeight(0) + table->rowHeight(1);
      QVERIFY(rowsFit);
      QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                        secondRect.center());
      QCOMPARE(table->currentRow(), 1);
      const auto expectedIdentity =
          QStringLiteral("当前核对：%1  %2")
              .arg(table->item(1, 1)->text(), table->item(1, 2)->text());
      QCOMPARE(identity->text(), expectedIdentity);
      identityFits = identity->isVisible() &&
                     dialog->rect().contains(QRect(
                         identity->mapTo(dialog, QPoint()), identity->size()));
      name->setCurrentIndex(name->findData("remote"));
      const bool remoteVisible =
          delta->toPlainText().contains("执行配置 / name") &&
          delta->toPlainText().contains("Remote second operation") &&
          !delta->toPlainText().contains("Remote account name") &&
          get<QLabel>(*dialog, "backendApiMergeLocalImpact")
              ->text()
              .contains(QStringLiteral("远端覆盖"));
      QCOMPARE(identity->text(), expectedIdentity);
      name->setCurrentIndex(name->findData("keep"));
      currentRowRefresh = table->currentRow() == 1 && remoteVisible &&
                          identity->text() == expectedIdentity &&
                          !delta->toPlainText().contains("执行配置 / name");
      actionFits = true;
      for (const auto *id : {"backendApiMergeApply", "backendApiMergeCancel"}) {
        auto *action = get<QPushButton>(*dialog, id);
        actionFits &= action->isVisible() && action->isEnabled() &&
                      action->width() >= action->minimumSizeHint().width() &&
                      dialog->rect().contains(QRect(
                          action->mapTo(dialog, QPoint()), action->size()));
      }
      get<QPushButton>(*dialog, "backendApiMergeCancel")->click();
      callbackCompleted = true;
    });
    QVERIFY(!confirmBackendApiMerge(&parent, &store, incoming, &error));
    QVERIFY(callbackCompleted);
    QVERIFY(collapsed);
    QVERIFY(expanded);
    QVERIFY(rowsFit);
    QVERIFY(identityFits);
    QVERIFY(policiesReachable);
    QVERIFY(currentRowRefresh);
    QVERIFY(actionFits);
    QCOMPARE(store.requests(), before);
    QCOMPARE(store.revision(), revision);
  }
}
void workbenchFileSourceWaitsForExplicitRead() {
  QTemporaryDir tmp;
  QSettings settings(tmp.filePath("workbench-source.ini"),
                     QSettings::IniFormat);
  ProtocolDebugPage page(ProtocolDebugSession::Mode::Http, &settings);
  int submissions = 0;
  const auto filePath = tmp.filePath("remembered-openapi.json");
  QFile fixture(filePath);
  QVERIFY(fixture.open(QIODevice::WriteOnly));
  const auto bytes = QJsonDocument(definition()).toJson();
  QCOMPARE(fixture.write(bytes), qint64(bytes.size()));
  fixture.close();
  const auto fileSource = QUrl::fromLocalFile(filePath).toString();
  BackendApiImportDialog dialog(
      page.backendApiSession(), [&] { return context(page.projectStore()); },
      [] { return 512; },
      [&](const QJsonObject &, QString *) {
        ++submissions;
        return true;
      },
      false, &page, page.projectStore(), fileSource, true);
  dialog.resize(1024, 700);
  dialog.show();
  QCOMPARE(get<QComboBox>(dialog, "backendApiSourceKind")->currentIndex(), 1);
  QTest::qWait(30);
  QCOMPARE(get<QLineEdit>(dialog, "backendApiFile")->text(), filePath);
  auto *action = get<QPushButton>(dialog, "backendApiFetch");
  QVERIFY(action->isEnabled());
  auto *steps = get<QStackedWidget>(dialog, "backendApiSteps");
  auto *operations = get<QTableView>(dialog, "backendApiOperations");
  QCOMPARE(steps->currentIndex(), 0);
  QCOMPARE(operations->model()->rowCount(), 0);
  QVERIFY(!get<QWidget>(dialog, "backendApiAdvancedContent")->isVisible());
  QVERIFY(
      get<QLabel>(dialog, "backendApiWorkflowContext")
          ->text()
          .contains(page.projectStore()->project().value("name").toString()));
  QCOMPARE(submissions, 0);
  action->click();
  QTRY_COMPARE_WITH_TIMEOUT(steps->currentIndex(), 1, 5000);
  QVERIFY(operations->model()->rowCount() > 0);
  QCOMPARE(submissions, 0);
  QVERIFY(page.projectStore()->requests().isEmpty());
  dialog.done(QDialog::Rejected);
}
#endif
