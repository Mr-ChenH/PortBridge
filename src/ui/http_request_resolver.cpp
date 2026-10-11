#include "http_request_resolver.hpp"
#include "http_browser_fingerprint.hpp"
#include "openapi_document.hpp"
#include "protocol_preview.hpp"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QUuid>
namespace {
QString scalarParameter(const QJsonValue &value) {
  if (value.isBool())
    return value.toBool() ? "true" : "false";
  if (value.isDouble())
    return QString::number(value.toDouble(), 'g', 16);
  return value.toString();
}
QJsonDocument complexParameter(const QJsonObject &row, const QString &value,
                               QString *error) {
  const auto type =
      row.value("serialization").toObject().value("type").toString();
  if (type != "array" && type != "object")
    return {};
  QJsonParseError parse;
  auto doc = QJsonDocument::fromJson(value.toUtf8(), &parse);
  if (parse.error != QJsonParseError::NoError ||
      (type == "array" && !doc.isArray()) ||
      (type == "object" && !doc.isObject())) {
    *error = QStringLiteral("复杂参数 %1 需要 JSON %2。")
                 .arg(row.value("key").toString(), type);
    return {};
  }
  QJsonArray children;
  if (doc.isArray())
    children = doc.array();
  else {
    const auto obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
      children << it.value();
  }
  for (const auto &child : children)
    if (!child.isString() && !child.isBool() && !child.isDouble()) {
      *error = QStringLiteral("复杂参数仅支持一层标量数组/对象。");
      return {};
    }
  return doc;
}
QString collectionDelimiter(const QString &format) {
  return format == "ssv"     ? " "
         : format == "tsv"   ? "\t"
         : format == "pipes" ? "|"
                             : ",";
}
QList<QPair<QString, QString>> serializedParameter(const QJsonObject &row,
                                                   const QString &name,
                                                   const QString &value,
                                                   QString *error) {
  const auto doc = complexParameter(row, value, error);
  if (doc.isNull())
    return {{name, value}};
  const auto spec = row.value("serialization").toObject();
  const auto style = spec.value("style").toString("form");
  const bool explode = spec.value("explode").toBool(style == "form");
  QList<QPair<QString, QString>> pairs;
  const QString delimiter =
      spec.contains("collectionFormat")
          ? collectionDelimiter(spec.value("collectionFormat").toString())
      : style == "spaceDelimited" ? " "
      : style == "pipeDelimited"  ? "|"
                                  : ",";
  if (doc.isArray()) {
    QStringList values;
    for (const auto &v : doc.array())
      values << scalarParameter(v);
    if (spec.contains("collectionFormat")
            ? spec.value("collectionFormat") == "multi"
            : style == "form" && explode)
      for (const auto &v : values)
        pairs.append({name, v});
    else
      pairs.append({name, values.join(delimiter)});
  } else {
    const auto obj = doc.object();
    QStringList values;
    for (auto it = obj.begin(); it != obj.end(); ++it) {
      if (style == "deepObject")
        pairs.append(
            {name + '[' + it.key() + ']', scalarParameter(it.value())});
      else if (explode && style == "form")
        pairs.append({it.key(), scalarParameter(it.value())});
      else
        values << it.key() << scalarParameter(it.value());
    }
    if (pairs.isEmpty())
      pairs.append({name, values.join(delimiter)});
  }
  return pairs;
}
QString serializedHeader(const QJsonObject &row, const QString &value,
                         QString *error) {
  const auto doc = complexParameter(row, value, error);
  if (doc.isNull())
    return value;
  QStringList parts;
  if (doc.isArray()) {
    for (const auto &v : doc.array())
      parts << scalarParameter(v);
  } else {
    const auto obj = doc.object();
    const bool explode =
        row.value("serialization").toObject().value("explode").toBool();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
      if (explode)
        parts << it.key() + '=' + scalarParameter(it.value());
      else
        parts << it.key() << scalarParameter(it.value());
    }
  }
  const auto spec = row.value("serialization").toObject();
  return parts.join(
      doc.isArray() && spec.contains("collectionFormat")
          ? collectionDelimiter(spec.value("collectionFormat").toString())
          : QString(","));
}
} // namespace
namespace portbridge {
QJsonObject resolveHttpRequest(const QJsonObject &request,
                               const HttpProjectStore &store, QString *error) {
  QString local;
  if (!error)
    error = &local;
  error->clear();
  auto fail = [&](const QString &why) {
    *error = why;
    return QJsonObject{};
  };
  const auto base = request.value("params").toObject(),
             edit = request.value("editor").toObject();
  if (request.value("schemaVersion").toInt() != 1 ||
      request.value("kind").toString() != "http" ||
      !request.value("params").isObject() ||
      request.value("prototypeOnly").toBool())
    return fail(QStringLiteral("HTTP请求模板格式无效。"));
  auto expand = [&](const QString &text, bool json = false) {
    return error->isEmpty() ? store.expand(text, error, json) : QString();
  };
  auto sourceUrl = edit.value("baseUrl").toString(base.value("url").toString());
  const auto pathError =
      openapi::validatePathParameters(edit.value("pathParameters"));
  if (!pathError.isEmpty())
    return fail(pathError);
  for (const auto &value : edit.value("pathParameters").toArray()) {
    const auto parameter = value.toObject();
    const auto key = parameter.value("key").toString();
    const auto raw = expand(parameter.value("value").toString());
    if (!error->isEmpty())
      return {};
    if (raw.isEmpty())
      return fail(QStringLiteral("请填写必填路径参数：") + key);
    const QRegularExpression placeholder(
        "(?<!\\{)\\{" + QRegularExpression::escape(key) + "\\}(?!\\})");
    if (!sourceUrl.contains(placeholder))
      return fail(QStringLiteral("路径参数与当前URL不一致：") + key);
    sourceUrl.replace(placeholder,
                      QString::fromLatin1(QUrl::toPercentEncoding(raw)));
  }
  if (sourceUrl.contains(QRegularExpression("(?<!\\{)\\{[^{}]+\\}(?!\\})")))
    return fail(QStringLiteral("URL仍含未填写的路径参数。"));
  for (const auto &value : request.value("documentation")
                               .toObject()
                               .value("parameters")
                               .toArray()) {
    const auto p = value.toObject();
    const auto location = p.value("in").toString();
    if (!p.value("required").toBool() ||
        (location != "query" && location != "header"))
      continue;
    const auto rows =
        edit.value(location == "query" ? "query" : "headers").toArray();
    bool found = false;
    for (const auto &v : rows) {
      const auto row = v.toObject();
      if (row.value("key") == p.value("name") &&
          row.value("enabled").toBool() &&
          !expand(row.value("value").toString()).isEmpty())
        found = true;
    }
    if (!found)
      return fail(QStringLiteral("请填写必填%1参数：%2")
                      .arg(location, p.value("name").toString()));
  }
  QUrl target(store.expandUrl(sourceUrl.trimmed(), error), QUrl::StrictMode);
  if (!error->isEmpty())
    return {};
  QByteArray query = target.query(QUrl::FullyEncoded).toUtf8();
  QJsonObject headers;
  for (const auto &value : edit.value("query").toArray()) {
    const auto row = value.toObject();
    if (!row.value("enabled").toBool() || row.value("key").toString().isEmpty())
      continue;
    const auto parameterValue = expand(row.value("value").toString());
    for (const auto &pair : serializedParameter(
             row, expand(row.value("key").toString()), parameterValue, error)) {
      if (!query.isEmpty())
        query += '&';
      query += QUrl::toPercentEncoding(pair.first) + '=' +
               QUrl::toPercentEncoding(pair.second);
    }
  }
  if (!query.isEmpty() || target.hasQuery())
    target.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
  QJsonArray headerRows = edit.value("headers").toArray();
  if (!edit.contains("headers")) {
    const auto raw = base.value("headers").toObject();
    for (auto it = raw.begin(); it != raw.end(); ++it)
      headerRows.append(QJsonObject{
          {"enabled", true}, {"key", it.key()}, {"value", it.value()}});
  }
  auto contains = [&](const QString &key) {
    for (auto it = headers.begin(); it != headers.end(); ++it)
      if (it.key().compare(key, Qt::CaseInsensitive) == 0)
        return true;
    return false;
  };
  for (const auto &value : headerRows) {
    const auto row = value.toObject();
    if (!row.value("enabled").toBool() || row.value("key").toString().isEmpty())
      continue;
    const auto key = expand(row.value("key").toString()).trimmed();
    if (contains(key))
      return fail(QStringLiteral("重复请求头：") + key);
    const auto expandedValue = expand(row.value("value").toString());
    headers[key] = serializedHeader(row, expandedValue, error);
  }
  const auto fingerprintHeaders = httpFingerprint::headerTemplates(
      store.environment().value("browserFingerprint").toObject(),
      target.scheme() == "https");
  for (auto it = fingerprintHeaders.begin(); it != fingerprintHeaders.end();
       ++it)
    if (!contains(it.key()))
      headers[it.key()] = expand(it.value().toString());
  int auth = edit.value("authKind").toInt();
  QString token = edit.value("token").toString(),
          username = edit.value("username").toString(),
          password = edit.value("password").toString();
  if (auth == 3) {
    const auto inherited = store.project().value("auth").toObject();
    const auto kind = inherited.value("kind").toString("none");
    auth = kind == "bearer" ? 1 : kind == "basic" ? 2 : 0;
    token = inherited.value("token").toString();
    username = inherited.value("username").toString();
    password = inherited.value("password").toString();
  }
  QJsonObject samples;
  if (auth) {
    if (contains("Authorization"))
      return fail(
          QStringLiteral("认证页签与Authorization请求头重复，请保留一种。"));
    if (auth == 1) {
      token = expand(token);
      if (token.isEmpty() && error->isEmpty())
        return fail(QStringLiteral("请填写Bearer Token或配置项目Token变量。"));
      headers["Authorization"] = "Bearer " + token;
      samples["token"] = token;
    } else {
      username = expand(username);
      password = expand(password);
      if (username.contains(':'))
        return fail(QStringLiteral("Basic用户名不能含冒号。"));
      const auto credential =
          QString::fromLatin1((username + ':' + password).toUtf8().toBase64());
      headers["Authorization"] = "Basic " + credential;
      samples["password"] = password;
      samples["credential"] = credential;
    }
  }
  const int timeout = base.value("timeoutMs").toInt(10000);
  QJsonObject result{
      {"url", target.toString(QUrl::FullyEncoded)},
      {"method", base.value("method").toString("GET")},
      {"timeoutMs", timeout},
      {"connectTimeoutMs", std::min(5000, timeout)},
      {"maxResponseBytes", base.value("maxResponseBytes").toInt(1024 * 1024)},
      {"caFile", base.value("caFile").toString()}};
  const int kind =
      edit.value("bodyKind")
          .toInt(base.value("body").isObject() || base.value("body").isArray()
                     ? 2
                 : base.contains("body") ? 1
                                         : 0);
  const auto sourceBody = edit.contains("body")
                              ? edit.value("body").toString()
                              : workflowUi::jsonText(base.value("body"));
  const auto bodyDefinition =
      request.value("documentation").toObject().value("requestBody").toObject();
  if (bodyDefinition.value("required").toBool() &&
      (kind == 0 ||
       ((kind == 1 || kind == 2) && sourceBody.trimmed().isEmpty())))
    return fail(QStringLiteral("接口定义要求填写请求体。"));
  if (kind == 1)
    result["body"] = expand(sourceBody);
  else if (kind == 2) {
    const auto body = expand(sourceBody, true);
    if (!error->isEmpty())
      return {};
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(body.toUtf8(), &parse);
    if (parse.error != QJsonParseError::NoError ||
        (!document.isObject() && !document.isArray()))
      return fail(QStringLiteral("JSON Body须为有效对象或数组。"));
    const auto content = bodyDefinition.value("content").toObject();
    QString selectedMedia = "application/json";
    for (auto header = headers.begin(); header != headers.end(); ++header)
      if (header.key().compare("Content-Type", Qt::CaseInsensitive) == 0)
        selectedMedia =
            header.value().toString().section(';', 0, 0).trimmed().toLower();
    QJsonValue selectedDefinition(QJsonValue::Undefined);
    for (auto it = content.begin(); it != content.end(); ++it)
      if (it.key().compare(selectedMedia, Qt::CaseInsensitive) == 0)
        selectedDefinition = it.value();
    // Free-form requests have no definition. Imported definitions must not
    // silently lose their validation when a header selects an undeclared type.
    if (!content.isEmpty() && (selectedDefinition.isUndefined() ||
                               (selectedMedia != "application/json" &&
                                !selectedMedia.endsWith("+json"))))
      return fail(QStringLiteral("JSON "
                                 "媒体类型未在接口定义中声明；请选择声明的类型"
                                 "，或使用独立的自由调试请求。"));
    if (!selectedDefinition.isUndefined()) {
      const auto schemaWhy = openapi::validateSchemaInstance(
          document.isObject() ? QJsonValue(document.object())
                              : QJsonValue(document.array()),
          selectedDefinition.toObject().value("schema"));
      if (!schemaWhy.isEmpty())
        return fail(schemaWhy);
    }
    result["body"] = body;
    if (!contains("Content-Type"))
      headers["Content-Type"] = "application/json; charset=utf-8";
  } else if (kind == 3) {
    QString contentTypeKey = QStringLiteral("Content-Type");
    for (auto it = headers.begin(); it != headers.end(); ++it)
      if (it.key().compare("Content-Type", Qt::CaseInsensitive) == 0) {
        contentTypeKey = it.key();
        break;
      }
    const auto contentType = headers.value(contentTypeKey).toString();
    if (contentType.startsWith("multipart/form-data", Qt::CaseInsensitive)) {
      const auto boundary =
          QByteArray("----PortBridge-") +
          QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
      QByteArray multipart;
      for (const auto &value : edit.value("formBody").toArray()) {
        const auto row = value.toObject();
        if (row.value("required").toBool() &&
            (!row.value("enabled").toBool() ||
             row.value("value").toString().trimmed().isEmpty()))
          return fail(QStringLiteral("缺少必填 multipart 字段：%1。")
                          .arg(row.value("key").toString()));
        if (!row.value("enabled").toBool() ||
            row.value("key").toString().isEmpty())
          continue;
        const auto key = expand(row.value("key").toString());
        const auto input = expand(row.value("value").toString());
        if (!error->isEmpty())
          return {};
        if (key.contains(QRegularExpression("[\\r\\n\\x00\"]")))
          return fail(QStringLiteral("multipart 字段名禁止引号或控制字符。"));
        if (input.isEmpty() && row.value("required").toBool())
          return fail(QStringLiteral("缺少必填 multipart 字段：%1。").arg(key));
        const bool file = row.value("kind").toString() == "file";
        if (input.contains(QRegularExpression(
                QStringLiteral("\\[[^\\]\\r\\n]{0,96}已遮蔽\\]"))))
          return fail(
              QStringLiteral("表单中的凭据已被遮蔽，请补填有效值后再发送。"));
        if (!file && workflowUi::sensitive(key))
          samples[key] = input;
        if (file) {
          QFile f(input);
          if (!f.open(QIODevice::ReadOnly))
            return fail(QStringLiteral("无法读取上传文件：%1").arg(input));
          if (f.size() > 8 * 1024 * 1024)
            return fail(QStringLiteral("上传文件超过8MiB：%1").arg(input));
          const auto filename = QFileInfo(input).fileName();
          if (!QFileInfo(input).isFile() ||
              filename.contains(QRegularExpression("[\\r\\n\\x00\"]")))
            return fail(QStringLiteral("上传文件名称无效。"));
          if (multipart.size() >= 8 * 1024 * 1024)
            return fail(QStringLiteral("multipart 请求超过8MiB。"));
          const auto bytes = f.read(8 * 1024 * 1024 - multipart.size() + 1);
          if (!f.atEnd())
            return fail(QStringLiteral("multipart 请求超过8MiB。"));
          const auto mime =
              row.value("contentType").toString().isEmpty()
                  ? QMimeDatabase()
                        .mimeTypeForFile(input, QMimeDatabase::MatchExtension)
                        .name()
                  : row.value("contentType").toString();
          if (mime.size() > 256 ||
              !QRegularExpression(
                   "^[A-Za-z0-9!#$&^_.+-]+/[A-Za-z0-9!#$&^_.+-]+$")
                   .match(mime)
                   .hasMatch())
            return fail(QStringLiteral("上传媒体类型无效。"));
          multipart += "--" + boundary +
                       "\r\nContent-Disposition: form-data; name=\"" +
                       key.toUtf8() + "\"; filename=\"" + filename.toUtf8() +
                       "\"\r\nContent-Type: " + mime.toLatin1() + "\r\n\r\n";
          multipart += bytes;
        } else {
          multipart += "--" + boundary +
                       "\r\nContent-Disposition: form-data; name=\"" +
                       key.toUtf8() + "\"\r\n\r\n" + input.toUtf8();
        }
        multipart += "\r\n";
      }
      multipart += "--" + boundary + "--\r\n";
      if (multipart.size() > 8 * 1024 * 1024)
        return fail(QStringLiteral("multipart 请求体超过8MiB。"));
      result["bodyBase64"] = QString::fromLatin1(multipart.toBase64());
      headers[contentTypeKey] =
          QStringLiteral("multipart/form-data; boundary=") +
          QString::fromLatin1(boundary);
    } else {
      QByteArray form;
      auto escape = [](const QString &text) {
        auto b = QUrl::toPercentEncoding(text);
        b.replace("%20", "+");
        return b;
      };
      for (const auto &value : edit.value("formBody").toArray()) {
        const auto row = value.toObject();
        if (row.value("required").toBool() &&
            (!row.value("enabled").toBool() ||
             row.value("value").toString().trimmed().isEmpty()))
          return fail(QStringLiteral("缺少必填表单参数：%1。")
                          .arg(row.value("key").toString()));
        if (!row.value("enabled").toBool() ||
            row.value("key").toString().isEmpty())
          continue;
        const auto key = expand(row.value("key").toString()),
                   v = expand(row.value("value").toString());
        if (!form.isEmpty())
          form += '&';
        form += escape(key) + '=' + escape(v);
        if (workflowUi::sensitive(key))
          samples[key] = v;
      }
      result["body"] = QString::fromLatin1(form);
      if (!contains("Content-Type"))
        headers["Content-Type"] =
            "application/x-www-form-urlencoded; charset=utf-8";
    }
  }
  result["headers"] = headers;
  for (const auto &item : QUrlQuery(target).queryItems(QUrl::FullyDecoded))
    if (workflowUi::sensitive(item.first))
      samples[item.first] = item.second;
  const auto runtime = store.runtimeVariables();
  for (auto it = runtime.begin(); it != runtime.end(); ++it)
    if (it.value().toObject().value("secret").toBool())
      samples[it.key()] = it.value().toObject().value("value");
  result["credentialSamples"] = samples;
  result["httpProjectContext"] =
      QJsonObject{{"projectId", store.projectId()},
                  {"environmentId", store.environmentId()},
                  {"revision", double(store.revision())}};
  if (!error->isEmpty())
    return {};
  const auto why =
      ProtocolDebugSession::validate(result, ProtocolDebugSession::Mode::Http);
  if (!why.isEmpty())
    return fail(why);
  const QRegularExpression masked(
      QStringLiteral("\\[[^\\]\\r\\n]{0,96}已遮蔽\\]"));
  if (QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact))
          .contains(masked) ||
      QUrl::fromPercentEncoding(result.value("url").toString().toUtf8())
          .contains(masked))
    return fail(QStringLiteral("方案中的凭据已被遮蔽，请补填有效值后再发送。"));
  return result;
}
} // namespace portbridge
