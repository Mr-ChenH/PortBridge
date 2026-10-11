#include "openapi_document.hpp"
#include "http_template_preview.hpp"
#include "oauth_flow.hpp"
#include "openapi_reference_context.hpp"
#include "openapi_yaml.hpp"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>
#include <cmath>
namespace portbridge::openapi {
namespace {
bool secret(const QString &key) { return workflowUi::sensitive(key); }
QString scalar(const QJsonValue &v) {
  if (v.isString())
    return v.toString();
  if (v.isBool())
    return v.toBool() ? "true" : "false";
  if (v.isDouble())
    return QString::number(v.toDouble(), 'g', 16);
  return {};
}
QString parameterText(const QJsonValue &value) {
  if (value.isArray())
    return QString::fromUtf8(
        QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
  if (value.isObject())
    return QString::fromUtf8(
        QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
  return scalar(value);
}
QJsonObject parameterSerialization(const QJsonObject &p,
                                   const QJsonObject &schema, const QString &in,
                                   bool swagger) {
  QString style = p.value("style").toString(in == "query" ? "form" : "simple");
  bool explode =
      p.contains("explode") ? p.value("explode").toBool() : style == "form";
  const auto safeSchema =
      secret(p.value("name").toString())
          ? safeMetadata(QJsonObject{{"schema", schema},
                                     {"name", p.value("name")},
                                     {"in", in}})
                .toObject()
                .value("schema")
          : safeMetadata(schema);
  QJsonObject result{{"style", style},
                     {"explode", explode},
                     {"type", schema.value("type")},
                     {"schema", safeSchema}};
  if (swagger && schema.value("type") == "array") {
    const auto format = p.value("collectionFormat").toString("csv");
    result["collectionFormat"] = format;
    result["explode"] = format == "multi";
  }
  return result;
}
QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool treeBudget(const QJsonValue &value, int depth, int &nodes) {
  if (depth > 32 || ++nodes > 100000)
    return false;
  if (value.isString())
    return value.toString().size() <= 262144;
  if (value.isArray())
    for (const auto &v : value.toArray()) {
      if (!treeBudget(v, depth + 1, nodes))
        return false;
    }
  if (value.isObject()) {
    const auto obj = value.toObject();
    for (auto it = obj.begin(); it != obj.end(); ++it)
      if (it.key().size() > 8192 || !treeBudget(it.value(), depth + 1, nodes))
        return false;
  }
  return true;
}
bool lexicalBudget(const QByteArray &bytes) {
  bool quote = false, escape = false;
  int depth = 0;
  for (const char c : bytes) {
    if (quote) {
      if (escape)
        escape = false;
      else if (c == '\\')
        escape = true;
      else if (c == '"')
        quote = false;
    } else if (c == '"')
      quote = true;
    else if (c == '{' || c == '[') {
      if (++depth > 32)
        return false;
    } else if (c == '}' || c == ']')
      --depth;
  }
  return true;
}
QJsonObject row(const QString &key, const QString &value, bool enabled = true) {
  return {{"key", key}, {"value", value}, {"enabled", enabled}};
}
class Reader {
public:
  QJsonObject root;
  QHash<QString, QJsonObject> external;
  QString rootSource;
  int remaining = 200000;
  QString fatal;
  QJsonValue resolve(const QJsonValue &value, QStringList &warnings,
                     QSet<QString> chain = {}, int depth = 0,
                     ReferenceContext context = ReferenceContext::Ordinary,
                     const QString &currentDocument = {}) {
    if (--remaining < 0 || depth > 32) {
      fatal = QStringLiteral("引用展开超过节点或深度预算。");
      return {};
    }
    if (value.isObject()) {
      auto object = value.toObject();
      if (context != ReferenceContext::Literal &&
          context != ReferenceContext::SchemaMap &&
          context != ReferenceContext::ReferenceMap &&
          context != ReferenceContext::ExamplesMap && object.contains("$ref")) {
        if (!object.value("$ref").isString()) {
          warnings << QStringLiteral("引用地址必须为字符串。");
          return object;
        }
        const auto ref = object.value("$ref").toString();
        const auto displayRef = httpTemplate::safeUrl(ref, {});
        const auto hash = ref.indexOf('#');
        auto base = hash < 0 ? ref : ref.left(hash);
        if (hash == 0)
          base = currentDocument;
        else if (!external.contains(base) && !base.isEmpty())
          base = QUrl(currentDocument.isEmpty() ? rootSource : currentDocument)
                     .resolved(QUrl(base))
                     .toString(QUrl::FullyEncoded);
        if (!base.isEmpty() && !external.contains(base)) {
          warnings
              << QStringLiteral("外部引用未读取：%1").arg(displayRef.left(256));
          return object;
        }
        const auto fragment =
            hash < 0 ? QString()
                     : QUrl::fromPercentEncoding(ref.mid(hash + 1).toUtf8());
        if (!fragment.isEmpty() && !fragment.startsWith('/')) {
          warnings << QStringLiteral("引用 anchor 尚未支持：%1")
                          .arg(displayRef.left(256));
          return object;
        }
        QJsonValue target =
            base.isEmpty() ? QJsonValue(root) : external.value(base);
        if (hash == 0 || !fragment.isEmpty()) {
          for (auto part : fragment.startsWith('/') ? fragment.mid(1).split('/')
                                                    : QStringList{}) {
            part.replace("~1", "/");
            part.replace("~0", "~");
            if (target.isObject())
              target = target.toObject().value(part);
            else if (target.isArray()) {
              bool ok = false;
              const int i = part.toInt(&ok);
              const auto a = target.toArray();
              target = ok && i >= 0 && i < a.size()
                           ? a[i]
                           : QJsonValue(QJsonValue::Undefined);
            } else
              target = QJsonValue(QJsonValue::Undefined);
          }
        }
        if (target.isUndefined()) {
          warnings
              << QStringLiteral("引用不存在：%1").arg(displayRef.left(256));
          return object;
        }
        const auto chainKey = base + '#' + fragment;
        if (chain.contains(chainKey)) {
          warnings << QStringLiteral("循环引用：%1").arg(displayRef.left(256));
          return object;
        }
        chain.insert(chainKey);
        auto resolved =
            resolve(target, warnings, chain, depth + 1, context, base);
        if ((root.value("openapi").toString().startsWith("3.1") ||
             root.value("openapi").toString().startsWith("3.2")) &&
            resolved.isObject()) {
          auto out = resolved.toObject();
          for (auto it = object.begin(); it != object.end(); ++it)
            if (it.key() != "$ref")
              out[it.key()] =
                  resolve(it.value(), warnings, chain, depth + 1,
                          referenceChildContext(context, it.key(), it.value(),
                                                root.value("swagger") == "2.0"),
                          currentDocument);
          return out;
        }
        return resolved;
      }
      QJsonObject out;
      for (auto it = object.begin(); it != object.end(); ++it)
        out[it.key()] =
            resolve(it.value(), warnings, chain, depth + 1,
                    referenceChildContext(context, it.key(), it.value(),
                                          root.value("swagger") == "2.0"),
                    currentDocument);
      return out;
    }
    if (value.isArray()) {
      QJsonArray out;
      for (const auto &child : value.toArray())
        out.append(resolve(child, warnings, chain, depth + 1, context,
                           currentDocument));
      return out;
    }
    return value;
  }
};
bool unresolved(const QJsonValue &v,
                ReferenceContext context = ReferenceContext::Ordinary,
                bool legacy = false) {
  if (context == ReferenceContext::Literal)
    return false;
  if (v.isObject()) {
    const auto o = v.toObject();
    if (context != ReferenceContext::SchemaMap &&
        context != ReferenceContext::ReferenceMap &&
        context != ReferenceContext::ExamplesMap && o.contains("$ref"))
      return true;
    for (auto it = o.begin(); it != o.end(); ++it)
      if (unresolved(
              it.value(),
              referenceChildContext(context, it.key(), it.value(), legacy),
              legacy))
        return true;
  }
  if (v.isArray())
    for (const auto &child : v.toArray())
      if (unresolved(child, context, legacy))
        return true;
  return false;
}
QJsonValue sample(const QJsonObject &schema, int depth = 0) {
  if (depth > 12 || schema.contains("$ref") || schema.contains("oneOf") ||
      schema.contains("anyOf") || schema.contains("allOf"))
    return QJsonValue(QJsonValue::Undefined);
  if (schema.contains("example"))
    return schema.value("example");
  if (schema.value("examples").isArray() &&
      !schema.value("examples").toArray().isEmpty())
    return schema.value("examples").toArray().first();
  if (schema.contains("default"))
    return schema.value("default");
  if (schema.value("enum").isArray() &&
      !schema.value("enum").toArray().isEmpty())
    return schema.value("enum").toArray().first();
  const auto type = schema.value("type").toString();
  if (type == "object" || schema.contains("properties")) {
    QJsonObject out;
    const auto properties = schema.value("properties").toObject();
    if (properties.size() > 64)
      return QJsonValue(QJsonValue::Undefined);
    for (auto it = properties.begin(); it != properties.end(); ++it) {
      const auto s = it.value().toObject();
      if (s.value("readOnly").toBool())
        continue;
      const auto child = sample(s, depth + 1);
      if (child.isUndefined())
        return child;
      out[it.key()] = secret(it.key()) ? QJsonValue("") : child;
    }
    return out;
  }
  if (type == "array") {
    const auto child = sample(schema.value("items").toObject(), depth + 1);
    if (child.isUndefined())
      return child;
    return QJsonArray{child};
  }
  if (type == "integer" || type == "number")
    return 0;
  if (type == "boolean")
    return false;
  if (type == "string")
    return "";
  return QJsonValue(QJsonValue::Undefined);
}
QJsonValue explicitExample(const QJsonObject &object) {
  if (object.contains("example"))
    return object.value("example");
  const auto examples = object.value("examples").toObject();
  for (auto it = examples.begin(); it != examples.end(); ++it)
    if (it.value().toObject().contains("value"))
      return it.value().toObject().value("value");
  return QJsonValue(QJsonValue::Undefined);
}
void disable(Operation &op, const QString &reason) {
  op.importable = false;
  op.warnings << reason;
}
void parseAuth(Operation &op, const QJsonArray &security,
               const QJsonObject &schemes, bool swagger) {
  op.auth = {{"kind", "none"}};
  if (security.isEmpty())
    return;
  if (security.size() != 1) {
    disable(op, QStringLiteral("多种认证方案需要选择；第一期仅说明。"));
    return;
  }
  const auto requirement = security.first().toObject();
  if (requirement.size() > 1) {
    disable(op, QStringLiteral("组合认证需要多项凭据；第一期仅说明。"));
    return;
  }
  if (requirement.isEmpty())
    return;
  const auto key = requirement.begin().key();
  const auto s = schemes.value(key).toObject();
  const auto type = s.value("type").toString(),
             scheme = s.value("scheme").toString().toLower();
  if ((swagger && type == "basic") || (type == "http" && scheme == "basic"))
    op.auth = {{"kind", "basic"}};
  else if (type == "http" && scheme == "bearer")
    op.auth = {{"kind", "bearer"}};
  else if (type == "apiKey" &&
           (s.value("in") == "header" || s.value("in") == "query")) {
    const auto name = s.value("name").toString();
    if (name.isEmpty() || name.size() > 256) {
      disable(op, QStringLiteral("API key 名称无效。"));
      return;
    }
    auto r = row(name, "{{api_key}}");
    if (s.value("in") == "header")
      op.headers.append(r);
    else
      op.query.append(r);
    op.auth = {{"kind", "apiKey"}};
  } else if (type == "oauth2" || type == "openIdConnect") {
    const auto flow = oauth::fromScheme(s, swagger);
    const auto why = oauth::validate(flow);
    if (!why.isEmpty()) {
      disable(op, why);
      return;
    }
    op.auth = {{"kind", flow.kind},
               {"scheme", s},
               {"flow",
                QJsonObject{{"authorizationUrl", flow.authorizationUrl},
                            {"tokenUrl", flow.tokenUrl},
                            {"refreshUrl", flow.refreshUrl},
                            {"issuer", flow.issuer},
                            {"scopes", QJsonArray::fromStringList(flow.scopes)},
                            {"pkce", flow.pkce}}}};
    op.warnings << QStringLiteral(
        "OAuth/OIDC 需要通过认证页签完成登录后发送。");
  } else {
    disable(op, QStringLiteral("此认证类型尚不支持转换（cookie 等）。"));
  }
}
void parseParameters(Operation &op, const QJsonArray &params, bool swagger) {
  for (const auto &v : params) {
    if (!v.isObject()) {
      disable(op, QStringLiteral("参数格式无效。"));
      continue;
    }
    const auto p = v.toObject();
    const auto name = p.value("name").toString(), in = p.value("in").toString();
    if (name.isEmpty() || name.size() > 256 || p.contains("$ref")) {
      disable(op, QStringLiteral("参数名称或引用无效。"));
      continue;
    }
    if (in == "body" || in == "formData")
      continue;
    auto s = swagger ? p : p.value("schema").toObject();
    const auto type = s.value("type").toString();
    const auto style =
        p.value("style").toString(in == "query" ? "form" : "simple");
    const bool supportedStyle = in == "query"
                                    ? QStringList{"form", "spaceDelimited",
                                                  "pipeDelimited", "deepObject"}
                                          .contains(style)
                                    : (in == "header" && style == "simple") ||
                                          (in == "path" && style == "simple" &&
                                           type != "array" && type != "object");
    if ((in != "path" && in != "query" && in != "header") ||
        p.contains("content") ||
        (type != "string" && type != "integer" && type != "number" &&
         type != "boolean" && type != "array" && type != "object") ||
        !supportedStyle ||
        (swagger && type == "array" &&
         (!QStringList{"csv", "multi", "ssv", "tsv", "pipes"}.contains(
              p.value("collectionFormat").toString("csv")) ||
          (p.value("collectionFormat") == "multi" && in != "query"))) ||
        unresolved(s, ReferenceContext::Schema, swagger) ||
        p.value("allowReserved").toBool() ||
        (in == "query" && style == "deepObject" && type != "object")) {
      disable(
          op,
          QStringLiteral(
              "参数 %1 的位置、类型或序列化方式未支持。十分复杂的参数仅说明。")
              .arg(name));
      continue;
    }
    auto ex = explicitExample(p);
    if (ex.isUndefined())
      ex = sample(s);
    if (!ex.isUndefined() && !ex.isString() && !ex.isBool() && !ex.isDouble() &&
        !ex.isArray() && !ex.isObject()) {
      disable(op, QStringLiteral("参数 %1 的示例不是标量。").arg(name));
      continue;
    }
    const auto value = secret(name) ? QString() : parameterText(ex);
    if (value.size() > 8192) {
      disable(op, QStringLiteral("参数示例超过编辑上限。"));
      continue;
    }
    if (in == "path") {
      if (!p.value("required").toBool() ||
          !op.path.contains('{' + name + '}')) {
        disable(op, QStringLiteral("路径参数 %1 与路径模板不一致。").arg(name));
        continue;
      }
      op.pathParameters.append(QJsonObject{
          {"key", name},
          {"value", ""},
          {"example", value},
          {"required", true},
          {"type", type},
          {"description", p.value("description").toString().left(4096)},
          {"serialization", parameterSerialization(p, s, in, swagger)}});
    } else {
      auto r = row(name, "", p.value("required").toBool());
      r["example"] = value;
      r["serialization"] = parameterSerialization(p, s, in, swagger);
      if (in == "header")
        op.headers.append(r);
      else
        op.query.append(r);
    }
  }
  QRegularExpression placeholder("\\{([^{}]+)\\}");
  auto matches = placeholder.globalMatch(op.path);
  QSet<QString> names;
  for (const auto &p : op.pathParameters)
    names.insert(p.toObject().value("key").toString());
  while (matches.hasNext())
    if (!names.contains(matches.next().captured(1)))
      disable(op, QStringLiteral("路径占位符缺少参数定义。"));
  if (op.pathParameters.size() > 64 || op.query.size() > 64 ||
      op.headers.size() > 64)
    disable(op, QStringLiteral("参数表超过64行。"));
}
void body(Operation &op, const QJsonObject &body, bool swagger,
          const QJsonArray &params, const QJsonArray &consumes) {
  bool requestRequired = body.value("required").toBool();
  QJsonObject content = body.value("content").toObject();
  if (swagger) {
    for (const auto &v : params) {
      const auto p = v.toObject();
      if (p.value("in") == "body") {
        requestRequired = p.value("required").toBool();
        for (const auto &t : consumes)
          content[t.toString()] = QJsonObject{{"schema", p.value("schema")}};
        if (consumes.isEmpty())
          content["application/json"] =
              QJsonObject{{"schema", p.value("schema")}};
      } else if (p.value("in") == "formData") {
        const bool multipart = consumes.contains("multipart/form-data");
        if (!multipart &&
            !consumes.contains("application/x-www-form-urlencoded")) {
          disable(op, QStringLiteral("表单媒体类型未支持。"));
          continue;
        }
        if (multipart)
          content["multipart/form-data"] = QJsonObject{};
        else
          content["application/x-www-form-urlencoded"] = QJsonObject{};
        const auto ex = sample(p);
        auto formRow =
            row(p.value("name").toString(),
                secret(p.value("name").toString()) ? QString() : scalar(ex),
                p.value("required").toBool());
        if (p.value("type") == "file") {
          formRow["kind"] = "file";
          formRow["value"] = QString();
        }
        op.form.append(formRow);
        op.bodyKind = 3;
      }
    }
  }
  if (content.isEmpty())
    return;
  QString media;
  for (auto it = content.begin(); it != content.end(); ++it)
    if (it.key() == "application/json" || it.key().endsWith("+json")) {
      media = it.key();
      break;
    }
  if (media.isEmpty() && content.contains("multipart/form-data"))
    media = "multipart/form-data";
  if (media.isEmpty() && content.contains("application/x-www-form-urlencoded"))
    media = "application/x-www-form-urlencoded";
  if (media.isEmpty() && content.contains("text/plain"))
    media = "text/plain";
  if (media.isEmpty()) {
    disable(op,
            QStringLiteral("请求体媒体类型未支持（文件、二进制等仅说明）。"));
    return;
  }
  const auto spec = content.value(media).toObject(),
             schema = spec.value("schema").toObject();
  if (unresolved(spec, ReferenceContext::Ordinary, swagger) ||
      schema.contains("oneOf") || schema.contains("anyOf") ||
      schema.contains("allOf")) {
    disable(op, QStringLiteral("请求体存在未解决引用或需选择的模型分支。"));
    return;
  }
  op.documentation["requestBody"] =
      QJsonObject{{"required", requestRequired}, {"content", content}};
  auto ex = explicitExample(spec);
  bool generated = ex.isUndefined();
  if (generated)
    ex = sample(schema);
  // Strip readOnly members even when the document provided an example.
  if (ex.isObject()) {
    auto object = ex.toObject();
    const auto properties = schema.value("properties").toObject();
    for (auto it = properties.begin(); it != properties.end(); ++it)
      if (it.value().toObject().value("readOnly").toBool())
        object.remove(it.key());
    ex = object;
  }
  ex = safeMetadata(ex);
  if (media == "multipart/form-data") {
    const auto properties = schema.value("properties").toObject();
    const auto required = schema.value("required").toArray();
    for (auto it = properties.begin(); it != properties.end(); ++it) {
      const auto s = it.value().toObject();
      auto formRow = row(it.key(), "", required.contains(it.key()));
      formRow["example"] = secret(it.key()) ? QString() : scalar(sample(s));
      if (s.value("format").toString() == "binary" ||
          s.value("contentMediaType").isString()) {
        formRow["kind"] = "file";
        formRow["contentType"] =
            spec.value("encoding")
                .toObject()
                .value(it.key())
                .toObject()
                .value("contentType")
                .toString(s.value("contentMediaType").toString());
      }
      if (s.value("type") == "array" || s.value("type") == "object")
        disable(op, QStringLiteral(
                        "multipart "
                        "的嵌套模型或多文件数组需要单独配置，暂不自动转换。"));
      op.form.append(formRow);
    }
    op.bodyKind = 3;
  } else if (media == "application/x-www-form-urlencoded") {
    const auto properties = schema.value("properties").toObject();
    const auto required = schema.value("required").toArray();
    for (auto it = properties.begin(); it != properties.end(); ++it) {
      const auto s = it.value().toObject();
      if (s.value("type") == "array" || s.value("type") == "object" ||
          s.contains("contentEncoding")) {
        disable(op, QStringLiteral("复杂表单序列化未支持。"));
        continue;
      }
      auto formRow = row(it.key(), "", required.contains(it.key()));
      formRow["example"] = secret(it.key()) ? QString() : scalar(sample(s));
      op.form.append(formRow);
    }
    op.bodyKind = 3;
  } else if (media == "text/plain") {
    op.bodyKind = 1;
    op.body = scalar(ex);
  } else {
    op.bodyKind = 2;
    if (ex.isObject())
      op.body = QString::fromUtf8(QJsonDocument(ex.toObject()).toJson());
    else if (ex.isArray())
      op.body = QString::fromUtf8(QJsonDocument(ex.toArray()).toJson());
    else if (!ex.isUndefined())
      disable(op, QStringLiteral("JSON 标量请求体暂不支持。"));
    else
      op.warnings << QStringLiteral("模型不能生成唯一示例，请填写 JSON Body。");
  }
  if (op.body.size() > 1024 * 1024 || op.form.size() > 64)
    disable(op, QStringLiteral("请求体超出编辑预算。"));
  op.documentation["formExamples"] = op.form;
  bool contentType = false;
  for (const auto &h : op.headers)
    contentType |= h.toObject().value("key").toString().compare(
                       "Content-Type", Qt::CaseInsensitive) == 0;
  if (!contentType)
    op.headers.append(row("Content-Type", media));
  op.documentation["bodyExample"] = op.body;
  op.documentation["exampleGenerated"] = generated;
}
QJsonValue sanitize(const QJsonValue &v, const QString &key, int depth,
                    ReferenceContext context = ReferenceContext::Ordinary,
                    bool privateParent = false) {
  if (depth > 32)
    return QStringLiteral("[结构过深]");
  if (v.isObject()) {
    const auto o = v.toObject();
    QJsonObject result;
    const bool privateParameter =
        o.contains("in") && secret(o.value("name").toString());
    const bool schema =
        context == ReferenceContext::Schema ||
        (privateParameter && o.contains("type")) ||
        (context != ReferenceContext::Literal && secret(key) &&
         (o.contains("type") || o.contains("properties") ||
          o.contains("const") || o.contains("enum") || o.contains("allOf") ||
          o.contains("anyOf") || o.contains("oneOf")));
    const bool privateSchema =
        schema && (privateParent || secret(key) || privateParameter);
    QJsonArray removed;
    for (auto it = o.begin(); it != o.end(); ++it) {
      if (privateSchema && (it.key() == "const" || it.key() == "enum")) {
        removed.append(it.key());
        continue;
      }
      if (privateSchema && (it.key() == "example" || it.key() == "examples" ||
                            it.key() == "default"))
        result[it.key()] = QStringLiteral("[已遮蔽]");
      else if (it.key() == "name" && o.contains("in"))
        result[it.key()] = it.value();
      else {
        const auto childContext = referenceChildContext(
            schema ? ReferenceContext::Schema : context, it.key(), it.value());
        const bool inherit =
            (privateSchema || privateParent || privateParameter) &&
            (childContext == ReferenceContext::Schema ||
             childContext == ReferenceContext::SchemaMap);
        result[it.key()] =
            sanitize(it.value(), it.key(), depth + 1, childContext, inherit);
      }
    }
    if (!removed.isEmpty())
      result["x-portbridge-redacted-constraints"] = removed;
    if (privateParameter)
      for (const auto *k : {"example", "examples", "default"})
        if (result.contains(k))
          result[k] = QStringLiteral("[已遮蔽]");
    return result;
  }
  if (v.isArray()) {
    QJsonArray result;
    for (const auto &child : v.toArray())
      result.append(sanitize(child, key, depth + 1, context, privateParent));
    return result;
  }
  if (context == ReferenceContext::Schema && v.isBool())
    return v;
  if (v.isString() &&
      (key == "$ref" || key == "authorizationUrl" || key == "tokenUrl" ||
       key == "refreshUrl" || key == "openIdConnectUrl" || key == "issuer"))
    return httpTemplate::safeUrl(v.toString(), {});
  if (secret(key) && !v.isUndefined() &&
      !(v.isString() && v.toString().isEmpty()))
    return QStringLiteral("[已遮蔽]");
  return v;
}
} // namespace
QJsonValue safeMetadata(const QJsonValue &value) {
  return sanitize(value, {}, 0);
}
QString validBaseUrl(const QString &value) {
  const QUrl u(value, QUrl::StrictMode);
  if (value.size() > 4096 || !u.isValid() ||
      (u.scheme() != "http" && u.scheme() != "https") || u.host().isEmpty() ||
      !u.userInfo().isEmpty() || u.hasQuery() || u.hasFragment() ||
      value.contains('{') || value.contains('}'))
    return QStringLiteral(
        "服务地址须为无认证、query 或 fragment 的完整 HTTP(S) 地址。");
  return {};
}
Document parse(const QByteArray &bytes, const QString &source,
               const ExternalDocuments &external) {
  Document d;
  auto fail = [&](const QString &error) {
    d.error = error;
    d.operations.clear();
    return d;
  };
  if (bytes.size() > DocumentLimit)
    return fail(QStringLiteral("文档超过8MiB，请选择更小的分组。"));
  if ((bytes.trimmed().startsWith('{') || bytes.trimmed().startsWith('[')) &&
      !lexicalBudget(bytes))
    return fail(QStringLiteral("JSON 嵌套超过32层。"));
  QString parseError;
  const auto root = structuredDocument(bytes, &parseError);
  if (!parseError.isEmpty())
    return fail(parseError);
  int nodes = 0;
  if (!treeBudget(root, 0, nodes))
    return fail(QStringLiteral("文档超过节点、字符串或深度预算。"));
  const bool swagger = root.value("swagger") == "2.0";
  d.version = swagger ? "2.0" : root.value("openapi").toString();
  static const QRegularExpression version("^3\\.(0|1|2)\\.[0-9]+$");
  if (!swagger && !version.match(d.version).hasMatch())
    return fail(
        QStringLiteral(
            "未支持文档版本 %1；仅支持 Swagger2.0/OpenAPI3.0、3.1、3.2。")
            .arg(d.version));
  if (!root.value("info").isObject() || !root.value("paths").isObject())
    return fail(QStringLiteral("文档缺少 info 或 paths 对象。"));
  d.title = root.value("info").toObject().value("title").toString().left(128);
  if (d.title.isEmpty())
    d.title = QStringLiteral("后端接口");
  d.source = source.isEmpty() ? QString() : httpTemplate::safeUrl(source, {});
  d.fingerprint = QString::fromLatin1(
      QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
  Reader reader;
  reader.root = root;
  reader.external = external;
  reader.rootSource = source;
  const auto paths = root.value("paths").toObject();
  qsizetype aggregate = 0;
  const auto rawSchemes = swagger ? root.value("securityDefinitions").toObject()
                                  : root.value("components")
                                        .toObject()
                                        .value("securitySchemes")
                                        .toObject();
  QStringList schemeWarnings;
  const auto schemes = reader
                           .resolve(rawSchemes, schemeWarnings, {}, 0,
                                    ReferenceContext::ReferenceMap)
                           .toObject();
  for (auto it = paths.begin(); it != paths.end(); ++it) {
    if (!it.key().startsWith('/') || !it.value().isObject())
      return fail(QStringLiteral("paths 路径或对象无效。"));
    QStringList pathWarnings = schemeWarnings;
    const auto item = reader.resolve(it.value(), pathWarnings).toObject();
    for (auto opIt = item.begin(); opIt != item.end(); ++opIt) {
      const auto key = opIt.key();
      if (QStringList{"parameters", "servers", "summary", "description", "$ref"}
              .contains(key) ||
          key.startsWith("x-"))
        continue;
      if (!QStringList{"get", "post", "put", "patch", "delete", "head",
                       "options", "trace"}
               .contains(key))
        continue;
      if (d.operations.size() >= 2000)
        return fail(QStringLiteral("接口预览超过2000个操作；请选择较小分组。"));
      Operation op;
      op.method = key.toUpper();
      op.path = it.key();
      op.warnings = pathWarnings;
      const auto raw = reader.resolve(opIt.value(), pathWarnings).toObject();
      if (!opIt.value().isObject())
        disable(op, QStringLiteral("操作对象无效。"));
      if (op.method == "TRACE")
        disable(op, QStringLiteral("TRACE 方法当前仅说明。"));
      if (op.path.size() > 2048 || op.path.contains('?') ||
          op.path.contains('#'))
        disable(op, QStringLiteral("接口路径无效或过长。"));
      op.name = raw.value("summary").toString().left(128);
      if (op.name.isEmpty())
        op.name = (op.method + ' ' + op.path).left(128);
      QJsonArray params;
      QHash<QString, int> merged;
      for (const auto &list : {item.value("parameters").toArray(),
                               raw.value("parameters").toArray()})
        for (const auto &v : list) {
          const auto p = v.toObject();
          const auto identity =
              p.value("in").toString() + ':' + p.value("name").toString();
          if (merged.contains(identity))
            params[merged.value(identity)] = v;
          else {
            merged[identity] = params.size();
            params.append(v);
          }
        }
      for (int parameterIndex = 0; parameterIndex < params.size();
           ++parameterIndex)
        params[parameterIndex] =
            reader.resolve(params[parameterIndex], pathWarnings);
      auto servers = raw.value("servers").toArray();
      if (servers.isEmpty())
        servers = item.value("servers").toArray();
      if (servers.isEmpty())
        servers = root.value("servers").toArray();
      if (swagger) {
        const auto host = root.value("host").toString();
        const auto schemesList = raw.value("schemes").toArray().isEmpty()
                                     ? root.value("schemes").toArray()
                                     : raw.value("schemes").toArray();
        const auto scheme = schemesList.isEmpty()
                                ? QUrl(source).scheme()
                                : schemesList.first().toString();
        servers = QJsonArray{QJsonObject{
            {"url", host.isEmpty() ? root.value("basePath").toString("/")
                                   : scheme + "://" + host +
                                         root.value("basePath").toString()}}};
      }
      if (servers.isEmpty())
        servers.append(QJsonObject{{"url", "/"}});
      const auto security = raw.contains("security")
                                ? raw.value("security").toArray()
                                : root.value("security").toArray();
      op.documentation = {{"schemaVersion", 1},
                          {"version", d.version},
                          {"source", d.source},
                          {"fingerprint", d.fingerprint},
                          {"title", d.title},
                          {"method", op.method},
                          {"path", op.path},
                          {"summary", op.name},
                          {"description", raw.value("description").toString()},
                          {"operationId", raw.value("operationId")},
                          {"tags", raw.value("tags").toArray()},
                          {"deprecated", raw.value("deprecated").toBool()},
                          {"parameters", params},
                          {"responses", raw.value("responses").toObject()},
                          {"servers", servers},
                          {"security", security},
                          {"securitySchemes", schemes}};
      op.documentation["requestBody"] = raw.value("requestBody");
      if (unresolved(raw.value("requestBody"), ReferenceContext::Ordinary,
                     swagger))
        disable(op, QStringLiteral("请求体有未解决引用，第一期仅说明。"));
      parseAuth(op, security, schemes, swagger);
      parseParameters(op, params, swagger);
      body(op, raw.value("requestBody").toObject(), swagger, params,
           raw.contains("consumes") ? raw.value("consumes").toArray()
                                    : root.value("consumes").toArray());
      op.warnings.removeDuplicates();
      for (const auto &parameter : params) {
        const auto p = parameter.toObject();
        op.warnings << unsupportedSchemaKeywords(swagger ? QJsonValue(p)
                                                         : p.value("schema"));
      }
      const auto requestContent =
          raw.value("requestBody").toObject().value("content").toObject();
      for (auto content = requestContent.begin();
           content != requestContent.end(); ++content)
        op.warnings << unsupportedSchemaKeywords(
            content.value().toObject().value("schema"));
      op.warnings.removeDuplicates();
      op.documentation["warnings"] = QJsonArray::fromStringList(op.warnings);
      op.documentation["importable"] = op.importable;
      op.documentation = safeMetadata(op.documentation).toObject();
      const auto safeContent = op.documentation.value("requestBody")
                                   .toObject()
                                   .value("content")
                                   .toObject();
      for (auto content = safeContent.begin(); content != safeContent.end();
           ++content)
        op.warnings << unsupportedSchemaKeywords(
            content.value().toObject().value("schema"));
      for (const auto &entry : op.documentation.value("parameters").toArray()) {
        const auto parameter = entry.toObject();
        op.warnings << unsupportedSchemaKeywords(
            swagger ? QJsonValue(parameter) : parameter.value("schema"));
      }
      op.warnings.removeDuplicates();
      op.documentation["warnings"] = QJsonArray::fromStringList(op.warnings);
      const auto cost =
          QJsonDocument(op.documentation).toJson(QJsonDocument::Compact).size();
      aggregate += cost;
      d.metadataBytes = aggregate;
      if (cost > 512 * 1024 || aggregate > 16 * 1024 * 1024)
        return fail(
            QStringLiteral("接口说明展开超过单项512KiB或合计16MiB预算。"));
      if (!reader.fatal.isEmpty())
        return fail(reader.fatal);
      d.operations.append(op);
    }
  }
  if (!reader.fatal.isEmpty())
    return fail(reader.fatal);
  return d;
}
QString serverUrl(const Operation &operation, const QString &source, int index,
                  const QJsonObject &variables, QString *error) {
  if (error)
    error->clear();
  const auto servers = operation.documentation.value("servers").toArray();
  if (index < 0 || (servers.isEmpty() ? index != 0 : index >= servers.size())) {
    if (error)
      *error =
          QStringLiteral("所选 server 在部分接口中不存在，请选择共同可用的 "
                         "server 或统一基址。");
    return {};
  }
  const auto server =
      (servers.isEmpty() ? QJsonValue() : servers.at(index)).toObject();
  QString url = server.value("url").toString();
  const auto definitions = server.value("variables").toObject();
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return QString();
  };
  const QRegularExpression re("\\{([^{}]+)\\}");
  auto matches = re.globalMatch(url);
  QString result;
  int offset = 0;
  while (matches.hasNext()) {
    const auto m = matches.next();
    const auto def = definitions.value(m.captured(1)).toObject();
    const auto value = variables.contains(m.captured(1))
                           ? variables.value(m.captured(1)).toString()
                           : def.value("default").toString();
    if (value.isEmpty() || (!def.value("enum").toArray().isEmpty() &&
                            !def.value("enum").toArray().contains(value)))
      return fail(QStringLiteral("请填写服务变量 %1，并满足枚举约束。")
                      .arg(m.captured(1)));
    if (value.contains(QRegularExpression("[{}?#@\\s\\x00-\\x1f]")))
      return fail(QStringLiteral("服务变量含无效字符。"));
    result += url.mid(offset, m.capturedStart() - offset) + value;
    offset = m.capturedEnd();
  }
  result += url.mid(offset);
  QUrl target(result, QUrl::StrictMode);
  if (target.isRelative()) {
    const auto recorded = operation.documentation.value("source").toString();
    const auto effectiveSource = recorded.isEmpty() ? source : recorded;
    if (effectiveSource.isEmpty() || !QUrl(effectiveSource).isValid())
      return fail(QStringLiteral("本地定义的相对服务地址需要手动指定基址。"));
    target = QUrl(effectiveSource).resolved(target);
  }
  const auto resolved = target.toString(QUrl::FullyEncoded);
  const auto why = validBaseUrl(resolved);
  if (!why.isEmpty())
    return fail(why);
  return resolved.endsWith('/') ? resolved.left(resolved.size() - 1) : resolved;
}
QJsonObject project(const Document &document, const QSet<int> &selected,
                    const ImportOptions &options, QString *error) {
  if (error)
    error->clear();
  auto fail = [&](const QString &why) {
    if (error)
      *error = why;
    return QJsonObject{};
  };
  if (!document.error.isEmpty())
    return fail(document.error);
  if (selected.isEmpty() || selected.size() > 512)
    return fail(QStringLiteral("请选择1–512个可导入接口。"));
  if (options.projectName.trimmed().isEmpty() ||
      options.projectName.size() > 128 ||
      options.environmentName.trimmed().isEmpty() ||
      options.environmentName.size() > 128)
    return fail(QStringLiteral("项目/环境名称须为1–128字符。"));
  if (!options.keepServers &&
      !(options.allowUnconfiguredBaseForMerge && options.baseUrl.isEmpty())) {
    const auto why = validBaseUrl(options.baseUrl);
    if (!why.isEmpty())
      return fail(why);
  }
  QJsonArray requests, folders;
  QSet<QString> folderNames;
  auto indices = selected.values();
  std::sort(indices.begin(), indices.end());
  for (const int i : indices) {
    if (i < 0 || i >= document.operations.size() ||
        !document.operations[i].importable)
      return fail(QStringLiteral("选择含不可转换的接口。"));
    const auto &op = document.operations[i];
    QString why;
    const auto base = options.keepServers
                          ? serverUrl(op, document.source, options.serverIndex,
                                      options.serverVariables, &why)
                          : QString("{{base_url}}");
    if (!why.isEmpty())
      return fail(why);
    const auto tags = op.documentation.value("tags").toArray();
    const auto folder =
        options.folder.isEmpty()
            ? (options.noFolders ? QString()
               : tags.isEmpty()  ? QString()
                                 : tags.first().toString().trimmed().left(128))
            : options.folder;
    if (!folder.isEmpty() && !folderNames.contains(folder)) {
      folderNames.insert(folder);
      folders.append(folder);
    }
    if (folders.size() > 128)
      return fail(QStringLiteral("分类超过128个，请改用统一文件夹。"));
    const auto kind = op.auth.value("kind").toString();
    auto metadata = op.documentation;
    metadata["importedUrl"] = base + op.path;
    QJsonObject edit{
        {"baseUrl", base + op.path},
        {"pathParameters", op.pathParameters},
        {"query", op.query},
        {"headers", op.headers},
        {"formBody", op.form},
        {"authKind", (kind == "bearer" || kind == "oauth2" || kind == "oidc")
                         ? 1
                     : kind == "basic" ? 2
                                       : 0},
        {"bodyKind", op.bodyKind},
        {"body", op.body},
        {"token", kind == "bearer" ? "{{access_token}}" : ""},
        {"username", kind == "basic" ? "{{username}}" : ""},
        {"password", kind == "basic" ? "{{password}}" : ""},
        {"oauth", op.auth.value("flow")}};
    metadata["executionBaseline"] = safeMetadata(QJsonObject{
        {"name", op.name},
        {"folder", folder},
        {"params", QJsonObject{{"url", base + op.path}, {"method", op.method}}},
        {"editor", edit}});
    QJsonObject draft{{"schemaVersion", 1},
                      {"kind", "http"},
                      {"id", uid()},
                      {"name", op.name},
                      {"folder", folder},
                      {"params", QJsonObject{{"url", base + op.path},
                                             {"method", op.method},
                                             {"timeoutMs", 10000},
                                             {"maxResponseBytes", 1048576}}},
                      {"editor", edit},
                      {"documentation", metadata},
                      {"assertions", QJsonArray{}},
                      {"extractionRows", QJsonArray{}},
                      {"credentialsMasked", true}};
    requests.append(draft);
  }
  QJsonArray variables;
  if (!options.keepServers)
    variables.append(QJsonObject{
        {"name", "base_url"},
        {"value", options.baseUrl.endsWith('/')
                      ? options.baseUrl.left(options.baseUrl.size() - 1)
                      : options.baseUrl},
        {"secret", false}});
  const QJsonObject environment{{"id", uid()},
                                {"name", options.environmentName.trimmed()},
                                {"variables", variables}};
  const QJsonObject p{{"id", uid()},
                      {"name", options.projectName.trimmed()},
                      {"folders", folders},
                      {"variables", QJsonArray{}},
                      {"auth", QJsonObject{{"kind", "none"}}},
                      {"environments", QJsonArray{environment}}};
  QJsonObject result{{"schemaVersion", 2},
                     {"type", "portbridge-http-project"},
                     {"project", p},
                     {"requests", requests}};
  if (QJsonDocument(result).toJson(QJsonDocument::Compact).size() >
      DocumentLimit)
    return fail(QStringLiteral("转换项目超过8MiB，请减少选择。"));
  return result;
}
QString validateDocumentation(const QJsonValue &value) {
  if (value.isUndefined() || (value.isObject() && value.toObject().isEmpty()))
    return {};
  if (!value.isObject())
    return QStringLiteral("接口说明须为对象。");
  const auto d = value.toObject();
  int nodes = 0;
  if (d.value("schemaVersion").toInt() != 1 || !d.value("method").isString() ||
      !d.value("path").isString() || !treeBudget(value, 0, nodes) ||
      QJsonDocument(d).toJson(QJsonDocument::Compact).size() > 512 * 1024)
    return QStringLiteral("接口说明格式或容量无效。");
  return {};
}
QString validatePathParameters(const QJsonValue &value) {
  if (value.isUndefined())
    return {};
  if (!value.isArray() || value.toArray().size() > 64)
    return QStringLiteral("路径参数须为最多64行的数组。");
  QSet<QString> names;
  for (const auto &v : value.toArray()) {
    const auto r = v.toObject();
    const auto key = r.value("key").toString();
    if (!v.isObject() || key.isEmpty() || key.size() > 256 ||
        key.contains(QRegularExpression("[{}/?#\\s]")) || names.contains(key) ||
        !r.value("value").isString() ||
        r.value("value").toString().size() > 8192 ||
        r.value("description").toString().size() > 4096)
      return QStringLiteral("路径参数名称、值或说明无效。");
    names.insert(key);
  }
  return {};
}
QString plainDetails(const QJsonObject &d, const QString &section) {
  if (d.isEmpty())
    return QStringLiteral("此请求未关联接口定义。");
  const auto value = d.value(section);
  QString text;
  if (value.isObject())
    text = QString::fromUtf8(QJsonDocument(value.toObject()).toJson());
  else if (value.isArray())
    text = QString::fromUtf8(QJsonDocument(value.toArray()).toJson());
  else
    text = value.toString();
  return text.isEmpty() ? QStringLiteral("文档未提供此项定义。") : text;
}
} // namespace portbridge::openapi
