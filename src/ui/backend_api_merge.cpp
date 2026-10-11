#include "backend_api_merge.hpp"
#include "http_template_preview.hpp"
#include "openapi_document.hpp"
#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>
namespace portbridge::openapi {
namespace {
QString identity(const QJsonObject &request) {
  const auto d = request.value("documentation").toObject();
  if (d.value("source").toString().isEmpty() ||
      d.value("method").toString().isEmpty() ||
      d.value("path").toString().isEmpty())
    return {};
  return QString::fromUtf8(
      QJsonDocument(
          QJsonArray{d.value("source"), d.value("method"), d.value("path")})
          .toJson(QJsonDocument::Compact));
}
QJsonObject comparable(QJsonObject d) {
  d.remove("fingerprint");
  d.remove("importedUrl");
  d.remove("executionBaseline");
  return d;
}
} // namespace
MergePlan mergePlan(const QJsonArray &existing, const QString &projectId,
                    const QJsonObject &incoming) {
  MergePlan p;
  p.requests = existing;
  auto fail = [&](const QString &why) {
    p.error = why;
    return p;
  };
  if (incoming.value("schemaVersion") != 2 ||
      incoming.value("type") != "portbridge-http-project" ||
      !incoming.value("requests").isArray() ||
      incoming.value("requests").toArray().size() > 512 ||
      incoming.value("prototypeOnly").toBool())
    return fail(QStringLiteral("待合并定义格式无效。"));
  QHash<QString, bool> catalogue;
  QString snapshotSource;
  if (incoming.contains("backendApiSourceSnapshot")) {
    const auto value = incoming.value("backendApiSourceSnapshot");
    const auto snapshot = value.toObject();
    snapshotSource = snapshot.value("source").toString();
    if (!value.isObject() || snapshotSource.isEmpty() ||
        snapshotSource.size() > 4096 ||
        !snapshot.value("operations").isArray() ||
        snapshot.value("operations").toArray().size() > 2000)
      return fail(QStringLiteral("更新来源快照无效。"));
    for (const auto &entry : snapshot.value("operations").toArray()) {
      const auto op = entry.toObject();
      if (!entry.isObject() || !op.value("method").isString() ||
          !QStringList{"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD",
                       "OPTIONS", "TRACE"}
               .contains(op.value("method").toString()) ||
          !op.value("path").isString() ||
          !op.value("path").toString().startsWith('/') ||
          op.value("path").toString().size() > 4096 ||
          !op.value("importable").isBool())
        return fail(QStringLiteral("更新来源接口列表无效。"));
      const auto key = identity(QJsonObject{
          {"documentation", QJsonObject{{"source", snapshotSource},
                                        {"method", op.value("method")},
                                        {"path", op.value("path")}}}});
      if (catalogue.contains(key))
        return fail(QStringLiteral("更新来源接口身份重复。"));
      catalogue[key] = op.value("importable").toBool();
    }
    for (const auto &entry : incoming.value("requests").toArray()) {
      const auto key = identity(entry.toObject());
      if (!catalogue.contains(key) || !catalogue.value(key))
        return fail(QStringLiteral("待更新接口与来源快照不一致。"));
    }
  }
  QHash<QString, QList<int>> indices;
  for (int i = 0; i < existing.size(); ++i) {
    const auto r = existing[i].toObject();
    if (r.value("projectId").toString() != projectId)
      continue;
    const auto key = identity(r);
    if (!key.isEmpty())
      indices[key].append(i);
  }
  QHash<QString, QList<int>> operationIndices;
  if (incoming.contains("backendApiMergeOptions") &&
      !incoming.value("backendApiMergeOptions").isObject())
    return fail(QStringLiteral("合并策略须为对象。"));
  const auto options = incoming.value("backendApiMergeOptions").toObject();
  const QStringList groups{"name",       "folder", "address",
                           "parameters", "body",   "auth"};
  for (auto it = options.begin(); it != options.end(); ++it) {
    if (it.key() == "matchOperationId") {
      if (!it.value().isBool())
        return fail(QStringLiteral("operationId 匹配策略须为布尔值。"));
    } else if (!groups.contains(it.key()) || !it.value().isString() ||
               !QStringList{"keep", "safe", "remote"}.contains(
                   it.value().toString())) {
      return fail(QStringLiteral("合并策略无效：%1。").arg(it.key()));
    }
  }
  auto operationIdentity = [](const QJsonObject &r) {
    const auto d = r.value("documentation").toObject();
    if (d.value("operationId").toString().isEmpty())
      return QString();
    return d.value("source").toString() + '\n' +
           d.value("operationId").toString();
  };
  for (int i = 0; i < existing.size(); ++i) {
    const auto r = existing[i].toObject();
    const auto key = operationIdentity(r);
    if (r.value("projectId") == projectId && !key.isEmpty())
      operationIndices[key] << i;
  }
  QSet<QString> seen, sources;
  if (!snapshotSource.isEmpty())
    sources.insert(snapshotSource);
  QSet<int> touched;
  for (const auto &v : incoming.value("requests").toArray()) {
    const auto r = v.toObject();
    const auto d = r.value("documentation").toObject();
    const auto key = identity(r);
    if (!validateDocumentation(d).isEmpty() || d.isEmpty() || key.isEmpty() ||
        !validatePathParameters(
             r.value("editor").toObject().value("pathParameters"))
             .isEmpty())
      return fail(QStringLiteral(
          "接口缺少可靠来源身份或说明格式无效；请新建项目导入。"));
    if (seen.contains(key))
      return fail(QStringLiteral("所选定义含重复来源/方法/路径，无法合并。"));
    seen.insert(key);
    sources.insert(d.value("source").toString());
    auto found = indices.value(key);
    if (found.isEmpty() && options.value("matchOperationId").toBool()) {
      const auto candidate = operationIndices.value(operationIdentity(r));
      if (candidate.size() > 1)
        return fail(
            QStringLiteral("operationId 对应多个本地请求，不能推断移动。"));
      found = candidate;
    }
    if (!found.isEmpty() && touched.contains(found.first()))
      return fail(QStringLiteral("多个远端操作匹配同一本地请求，未合并。"));
    if (found.size() > 1)
      return fail(
          QStringLiteral(
              "当前项目中同一来源接口存在多个副本：%1 %2。请整理副本后重试。")
              .arg(d.value("method").toString(), d.value("path").toString()));
    QString action;
    QString localId;
    if (found.isEmpty()) {
      auto added = r;
      added["id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
      added["projectId"] = projectId;
      p.requests.append(added);
      ++p.added;
      action = QStringLiteral("新增请求");
    } else {
      const auto i = found.first();
      touched.insert(i);
      auto local = existing[i].toObject();
      localId = local.value("id").toString();
      const auto before = local.value("documentation").toObject();
      action = comparable(before) == comparable(d) ? QStringLiteral("无变更")
                                                   : QStringLiteral("更新说明");
      if (action == QStringLiteral("无变更"))
        ++p.unchanged;
      else
        ++p.updated;
      auto metadata = d;
      const auto baseline = before.value("executionBaseline").toObject();
      QJsonArray conflicts;
      auto choose = [&](const QString &group, const QStringList &fields,
                        bool editor) {
        const auto mode = options.value(group).toString("keep");
        if (mode != "safe" && mode != "remote")
          return;
        auto destination = editor ? local.value("editor").toObject() : local;
        const auto remote = editor ? r.value("editor").toObject() : r;
        const auto original =
            editor ? baseline.value("editor").toObject() : baseline;
        for (const auto &field : fields) {
          if (safeMetadata(destination.value(field)) ==
              safeMetadata(remote.value(field)))
            continue;
          if (mode == "safe" && (!original.contains(field) ||
                                 safeMetadata(destination.value(field)) !=
                                     original.value(field))) {
            conflicts.append(group + '/' + field);
            continue;
          }
          if (remote.contains(field))
            destination[field] = remote.value(field);
          else
            destination.remove(field);
        }
        if (editor)
          local["editor"] = destination;
        else
          local = destination;
      };
      choose("name", {"name"}, false);
      choose("folder", {"folder"}, false);
      choose("parameters", {"query", "headers", "pathParameters"}, true);
      choose("body", {"bodyKind", "body", "formBody"}, true);
      choose("auth", {"authKind", "token", "username", "password", "oauth"},
             true);
      choose("address", {"baseUrl"}, true);
      if (options.value("address").toString() != "keep" &&
          options.contains("address")) {
        auto params = local.value("params").toObject();
        const auto remote = r.value("params").toObject();
        const auto original = baseline.value("params").toObject();
        for (const auto &field :
             {QStringLiteral("url"), QStringLiteral("method")}) {
          if (params.value(field) == remote.value(field))
            continue;
          if (options.value("address") == "safe" &&
              (!original.contains(field) ||
               params.value(field) != original.value(field)))
            conflicts.append("address/" + field);
          else
            params[field] = remote.value(field);
        }
        local["params"] = params;
      }
      for (const auto &conflict : conflicts)
        p.conflicts.append(QJsonObject{{"requestId", localId},
                                       {"field", conflict},
                                       {"resolution", "local"}});
      // Keep the original executable template for address-drift warnings unless
      // explicitly applying address updates.
      if (before.contains("importedUrl") &&
          options.value("address").toString("keep") == "keep")
        metadata["importedUrl"] = before.value("importedUrl");
      if (local.value("name") != existing[i].toObject().value("name") ||
          local.value("folder") != existing[i].toObject().value("folder") ||
          local.value("editor") != existing[i].toObject().value("editor") ||
          local.value("params") != existing[i].toObject().value("params")) {
        if (action == QStringLiteral("无变更")) {
          --p.unchanged;
          ++p.updated;
        }
        action = QStringLiteral("更新选定执行字段");
      }
      local["documentation"] = metadata;
      p.requests[i] = local;
    }
    auto executable = [](QJsonObject r) {
      // Documentation is previewed separately. Still collect its credential
      // samples, but avoid masking the full model for an execution-only view.
      r = httpTemplate::safeRequest(r, false);
      return QJsonObject{{"name", r.value("name")},
                         {"folder", r.value("folder")},
                         {"params", r.value("params")},
                         {"editor", r.value("editor")}};
    };
    const auto beforeExecution =
        found.isEmpty() ? QJsonObject{}
                        : executable(existing[found.first()].toObject());
    const auto afterExecution =
        executable(found.isEmpty() ? p.requests.last().toObject()
                                   : p.requests[found.first()].toObject());
    p.changes.append(QJsonObject{
        {"executionBefore", beforeExecution},
        {"executionAfter", afterExecution},
        {"action", action},
        {"method", d.value("method")},
        {"path", d.value("path")},
        {"source", d.value("source")},
        {"requestId", localId},
        {"before", found.isEmpty() ? QJsonObject{}
                                   : existing[found.first()].toObject().value(
                                         "documentation")},
        {"after", d}});
  }
  for (int i = 0; i < existing.size(); ++i) {
    const auto r = existing[i].toObject();
    const auto d = r.value("documentation").toObject();
    if (r.value("projectId").toString() == projectId &&
        sources.contains(d.value("source").toString()) &&
        !touched.contains(i)) {
      ++p.retained;
      QString action = QStringLiteral("本地保留");
      if (d.value("source").toString() == snapshotSource) {
        const auto key = identity(r);
        if (!catalogue.contains(key)) {
          action = QStringLiteral("当前定义未返回，本地保留");
          ++p.removed;
        } else if (!catalogue.value(key)) {
          action = QStringLiteral("仅说明，本地保留");
          ++p.unavailable;
        } else {
          action = QStringLiteral("未选中，本地保留");
          ++p.unselected;
        }
      }
      p.changes.append(QJsonObject{{"action", action},
                                   {"method", d.value("method")},
                                   {"path", d.value("path")},
                                   {"source", d.value("source")},
                                   {"requestId", r.value("id")},
                                   {"before", d}});
    }
  }
  if (p.requests.size() > 512)
    return fail(QStringLiteral("合并后请求库超过512条；请减少新增选择。"));
  return p;
}
} // namespace portbridge::openapi
