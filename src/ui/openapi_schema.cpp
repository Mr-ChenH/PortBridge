#include "openapi_document.hpp"
#include "openapi_reference_context.hpp"
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTime>
#include <QUrl>
#include <cmath>
namespace portbridge::openapi {
namespace {
struct SchemaCheck {
  int work = 200000;
  QString fatal;
  QHash<QString, QRegularExpression> patterns;
  QString fail(const QString &path, const QString &reason) const {
    return path.left(256) + " " + reason;
  }
  bool spend(int cost = 1) {
    if ((work -= cost) < 0) {
      fatal = QStringLiteral("JSON Schema 校验超过200000步工作预算。");
      return false;
    }
    return true;
  }
  bool match(const QString &pattern, const QString &text) {
    if (pattern.size() > 4096 || text.size() > 65536 ||
        !spend(1 + text.size() / 64)) {
      fatal = QStringLiteral(
          "JSON Schema 正则检查超过模式4096字符、文本64KiB或工作预算。");
      return false;
    }
    if (!patterns.contains(pattern)) {
      if (patterns.size() >= 128) {
        fatal = QStringLiteral("JSON Schema 正则模式超过128项预算。");
        return false;
      }
      QRegularExpression expression(
          "(*LIMIT_MATCH=10000)(*LIMIT_DEPTH=128)(?:" + pattern + ")");
      if (!expression.isValid()) {
        fatal =
            QStringLiteral("JSON Schema pattern 无效或超出支持的正则语法。");
        return false;
      }
      patterns.insert(pattern, expression);
    }
    return patterns.value(pattern).match(text).hasMatch();
  }
  bool format(const QString &name, const QString &text) {
    if (name == "date")
      return match("^[0-9]{4}-[0-9]{2}-[0-9]{2}$", text) &&
             QDate::fromString(text, Qt::ISODate).isValid();
    if (name == "date-time") {
      if (!match("^[0-9]{4}-[0-9]{2}-[0-9]{2}[Tt][0-9]{2}:[0-9]{2}:[0-9]{2}(?:"
                 "\\.[0-9]+)?(?:[Zz]|[+-][0-9]{2}:[0-9]{2})$",
                 text))
        return false;
      auto normalized = text;
      normalized.replace('t', 'T');
      normalized.replace('z', 'Z');
      normalized.replace(QRegularExpression("(\\.[0-9]{3})[0-9]+(?=Z|[+-])"),
                         "\\1");
      return QDateTime::fromString(normalized, Qt::ISODateWithMs).isValid();
    }
    if (name == "uuid")
      return match("^[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{"
                   "4}-[0-9A-Fa-f]{12}$",
                   text);
    if (name == "email")
      return text.size() <= 320 && match("^[^\\s@]+@[^\\s@]+$", text);
    if (name == "uri" || name == "uri-reference") {
      if (text.size() > 4096 ||
          text.contains(QRegularExpression("[\\x00-\\x20]")))
        return false;
      const QUrl url(text, QUrl::StrictMode);
      return url.isValid() &&
             (name == "uri-reference" || !url.scheme().isEmpty());
    }
    if (name == "ipv4") {
      if (!match("^(?:0|[1-9][0-9]{0,2})(?:\\.(?:0|[1-9][0-9]{0,2})){3}$",
                 text))
        return false;
      for (const auto &part : text.split('.'))
        if (part.toInt() > 255)
          return false;
      return true;
    }
    if (name == "ipv6") {
      QHostAddress address;
      return !text.contains('%') && address.setAddress(text) &&
             address.protocol() == QAbstractSocket::IPv6Protocol;
    }
    return true;
  }
  bool multiple(const QJsonValue &value, const QJsonValue &factor) {
    // Use the preserved JSON number's round-trip decimal representation.
    // Align coefficients and perform bounded integer remainder arithmetic;
    // quotient-sized floating tolerances can admit large fractional values.
    auto decimal = [](const QJsonValue &v) {
      auto text = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
      text = text.mid(1, text.size() - 2);
      if (text.startsWith('-'))
        text.remove(0, 1);
      int exponent = 0;
      const auto e = text.toLower().indexOf('e');
      if (e >= 0) {
        exponent = text.mid(e + 1).toInt();
        text.truncate(e);
      }
      const auto dot = text.indexOf('.');
      if (dot >= 0) {
        exponent -= text.size() - dot - 1;
        text.remove(dot, 1);
      }
      while (text.size() > 1 && text.front() == '0')
        text.remove(0, 1);
      return qMakePair(text, exponent);
    };
    auto numerator = decimal(value), denominator = decimal(factor);
    const int exponent = std::min(numerator.second, denominator.second);
    numerator.first.append(QByteArray(numerator.second - exponent, '0'));
    denominator.first.append(QByteArray(denominator.second - exponent, '0'));
    if (numerator.first.size() > 1024 || denominator.first.size() > 1024) {
      fatal = QStringLiteral("multipleOf 超过1024位十进制预算。");
      return false;
    }
    const auto &divisor = denominator.first;
    QByteArray remainder("0");
    for (const auto digit : numerator.first) {
      if (!spend(1 + divisor.size()))
        return false;
      remainder.append(digit);
      while (remainder.size() > 1 && remainder.front() == '0')
        remainder.remove(0, 1);
      while (remainder.size() > divisor.size() ||
             (remainder.size() == divisor.size() && remainder >= divisor)) {
        if (!spend(1 + divisor.size()))
          return false;
        int borrow = 0;
        for (qsizetype i = remainder.size() - 1, j = divisor.size() - 1; i >= 0;
             --i, --j) {
          int d = remainder[i] - '0' - borrow - (j >= 0 ? divisor[j] - '0' : 0);
          borrow = d < 0;
          remainder[i] = char('0' + d + (borrow ? 10 : 0));
        }
        while (remainder.size() > 1 && remainder.front() == '0')
          remainder.remove(0, 1);
      }
    }
    return remainder == "0";
  }
  QString check(const QJsonValue &value, const QJsonValue &definition,
                const QString &path, int depth = 0) {
    if (!fatal.isEmpty())
      return fatal;
    if (depth > 32 || !spend()) {
      fatal = QStringLiteral("JSON Schema 校验超过32层或200000步工作预算。");
      return fatal;
    }
    if (definition.isBool())
      return definition.toBool()
                 ? QString()
                 : fail(path, QStringLiteral("被 false schema 拒绝。"));
    if (definition.isUndefined())
      return {};
    if (!definition.isObject())
      return fail(path, QStringLiteral("schema 须为对象或布尔值。"));
    const auto schema = definition.toObject();
    if (schema.contains("$ref"))
      return fail(path, QStringLiteral("含未解决引用。"));
    if (schema.contains("const") && value != schema.value("const"))
      return fail(path, QStringLiteral("不符合 const。"));
    if (schema.contains("enum")) {
      bool found = false;
      for (const auto &candidate : schema.value("enum").toArray()) {
        if (!spend())
          return fatal;
        if (candidate == value) {
          found = true;
          break;
        }
      }
      if (!found)
        return fail(path, QStringLiteral("不在 enum 中。"));
    }
    const auto type = schema.value("type");
    auto matches = [&](const QString &name) {
      return (name == "null" && value.isNull()) ||
             (name == "object" && value.isObject()) ||
             (name == "array" && value.isArray()) ||
             (name == "string" && value.isString()) ||
             (name == "boolean" && value.isBool()) ||
             (name == "number" && value.isDouble()) ||
             (name == "integer" && value.isDouble() &&
              std::isfinite(value.toDouble()) &&
              std::floor(value.toDouble()) == value.toDouble());
    };
    bool typeOk = type.isUndefined() ||
                  (value.isNull() && schema.value("nullable").toBool());
    if (type.isString())
      typeOk |= matches(type.toString());
    else if (type.isArray())
      for (const auto &item : type.toArray())
        typeOk |= item.isString() && matches(item.toString());
    else if (!type.isUndefined())
      return fail(path, QStringLiteral("type 须为字符串或类型数组。"));
    if (!typeOk)
      return fail(path, QStringLiteral("类型不符合 schema.type。"));
    if (value.isString()) {
      const auto text = value.toString();
      if (schema.contains("minLength") || schema.contains("maxLength")) {
        if (!spend(1 + text.size() / 64))
          return fatal;
        int length = 0;
        for (qsizetype i = 0; i < text.size(); ++i) {
          ++length;
          if (text[i].isHighSurrogate() && i + 1 < text.size() &&
              text[i + 1].isLowSurrogate())
            ++i;
        }
        if (schema.contains("minLength") &&
            length < schema.value("minLength").toDouble())
          return fail(path, QStringLiteral("长度小于 minLength。"));
        if (schema.contains("maxLength") &&
            length > schema.value("maxLength").toDouble())
          return fail(path, QStringLiteral("长度超过 maxLength。"));
      }
      if (schema.contains("pattern") &&
          !match(schema.value("pattern").toString(), text))
        return fatal.isEmpty() ? fail(path, QStringLiteral("不符合 pattern。"))
                               : fatal;
      if (schema.contains("format") &&
          !format(schema.value("format").toString(), text))
        return fatal.isEmpty()
                   ? fail(path, QStringLiteral("不符合 format。") +
                                    schema.value("format").toString().left(64))
                   : fatal;
    } else if (value.isDouble()) {
      const auto number = value.toDouble();
      if (!std::isfinite(number))
        return fail(path, QStringLiteral("数值须为有限数。"));
      if (schema.contains("minimum") &&
          number < schema.value("minimum").toDouble())
        return fail(path, QStringLiteral("小于 minimum。"));
      if (schema.contains("maximum") &&
          number > schema.value("maximum").toDouble())
        return fail(path, QStringLiteral("大于 maximum。"));
      for (const auto &key : {QStringLiteral("exclusiveMinimum"),
                              QStringLiteral("exclusiveMaximum")}) {
        const auto bound = schema.value(key);
        const bool lower = key == "exclusiveMinimum";
        if (bound.isDouble() &&
            (lower ? number <= bound.toDouble() : number >= bound.toDouble()))
          return fail(path, QStringLiteral("不符合 ") + key + "。");
        if (bound.isBool() && bound.toBool() &&
            schema.contains(lower ? "minimum" : "maximum")) {
          const auto limit =
              schema.value(lower ? "minimum" : "maximum").toDouble();
          if (lower ? number <= limit : number >= limit)
            return fail(path, QStringLiteral("不符合 ") + key + "。");
        }
      }
      if (schema.contains("multipleOf")) {
        const auto divisor = schema.value("multipleOf").toDouble();
        if (!std::isfinite(divisor) || divisor <= 0)
          return fail(path, QStringLiteral("multipleOf 须为正数。"));
        if (!schema.value("multipleOf").isDouble() ||
            !multiple(value, schema.value("multipleOf")))
          return fatal.isEmpty()
                     ? fail(path, QStringLiteral("不符合 multipleOf。"))
                     : fatal;
      }
    } else if (value.isArray()) {
      const auto array = value.toArray();
      if (schema.contains("minItems") &&
          array.size() < schema.value("minItems").toDouble())
        return fail(path, QStringLiteral("项数小于 minItems。"));
      if (schema.contains("maxItems") &&
          array.size() > schema.value("maxItems").toDouble())
        return fail(path, QStringLiteral("项数超过 maxItems。"));
      QSet<QByteArray> unique;
      const auto prefix = schema.value("prefixItems").toArray();
      for (qsizetype i = 0; i < array.size(); ++i) {
        if (!spend())
          return fatal;
        if (schema.value("uniqueItems").toBool()) {
          const auto bytes = QJsonDocument(QJsonArray{array[i]})
                                 .toJson(QJsonDocument::Compact);
          if (!spend(1 + bytes.size() / 64))
            return fatal;
          const auto hash =
              QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
          if (unique.contains(hash))
            return fail(path, QStringLiteral("uniqueItems 含重复项。"));
          unique.insert(hash);
        }
        const auto itemSchema =
            i < prefix.size() ? prefix[i] : schema.value("items");
        const auto why = check(array[i], itemSchema,
                               path + QStringLiteral("[%1]").arg(i), depth + 1);
        if (!why.isEmpty())
          return why;
      }
      if (schema.contains("contains")) {
        int count = 0;
        for (const auto &item : array) {
          if (check(item, schema.value("contains"), path, depth + 1).isEmpty())
            ++count;
          if (!fatal.isEmpty())
            return fatal;
        }
        if (count < schema.value("minContains").toInt(1) ||
            (schema.contains("maxContains") &&
             count > schema.value("maxContains").toDouble()))
          return fail(path, QStringLiteral("不符合 contains 的匹配项数。"));
      }
    } else if (value.isObject()) {
      const auto object = value.toObject(),
                 properties = schema.value("properties").toObject(),
                 patternsMap = schema.value("patternProperties").toObject();
      if (schema.contains("minProperties") &&
          object.size() < schema.value("minProperties").toDouble())
        return fail(path, QStringLiteral("字段数小于 minProperties。"));
      if (schema.contains("maxProperties") &&
          object.size() > schema.value("maxProperties").toDouble())
        return fail(path, QStringLiteral("字段数超过 maxProperties。"));
      for (const auto &required : schema.value("required").toArray()) {
        if (!spend())
          return fatal;
        if (properties.value(required.toString())
                .toObject()
                .value("readOnly")
                .toBool())
          continue;
        if (!object.contains(required.toString()))
          return fail(path, QStringLiteral("缺少必填字段 ") +
                                required.toString().left(128) + "。");
      }
      const auto dependencies = schema.value("dependentRequired").toObject();
      for (auto it = dependencies.begin(); it != dependencies.end(); ++it)
        if (object.contains(it.key()))
          for (const auto &required : it.value().toArray()) {
            if (!spend())
              return fatal;
            if (!object.contains(required.toString()))
              return fail(path, QStringLiteral("不符合 dependentRequired：") +
                                    required.toString().left(128));
          }
      for (auto it = object.begin(); it != object.end(); ++it) {
        if (!spend())
          return fatal;
        const auto childPath = path.left(128) + "." + it.key().left(128);
        bool declared = properties.contains(it.key());
        if (schema.contains("propertyNames")) {
          const auto why =
              check(it.key(), schema.value("propertyNames"),
                    childPath + QStringLiteral("(名称)"), depth + 1);
          if (!why.isEmpty())
            return why;
        }
        if (declared) {
          const auto why = check(it.value(), properties.value(it.key()),
                                 childPath, depth + 1);
          if (!why.isEmpty())
            return why;
        }
        for (auto p = patternsMap.begin(); p != patternsMap.end(); ++p) {
          if (match(p.key(), it.key())) {
            declared = true;
            const auto why = check(it.value(), p.value(), childPath, depth + 1);
            if (!why.isEmpty())
              return why;
          }
          if (!fatal.isEmpty())
            return fatal;
        }
        if (!declared && schema.contains("additionalProperties")) {
          const auto why =
              check(it.value(), schema.value("additionalProperties"), childPath,
                    depth + 1);
          if (!why.isEmpty())
            return why;
        }
      }
    }
    for (const auto &sub : schema.value("allOf").toArray()) {
      const auto why = check(value, sub, path, depth + 1);
      if (!why.isEmpty())
        return why;
    }
    for (const auto &key : {QStringLiteral("anyOf"), QStringLiteral("oneOf")})
      if (schema.contains(key)) {
        int count = 0;
        for (const auto &sub : schema.value(key).toArray()) {
          if (check(value, sub, path, depth + 1).isEmpty()) {
            ++count;
            if (key == "anyOf" || count > 1)
              break;
          }
          if (!fatal.isEmpty())
            return fatal;
        }
        if ((key == "anyOf" && count == 0) || (key == "oneOf" && count != 1))
          return fail(path, QStringLiteral("不符合 ") + key + "。");
      }
    if (schema.contains("not")) {
      if (check(value, schema.value("not"), path, depth + 1).isEmpty())
        return fail(path, QStringLiteral("不符合 not。"));
      if (!fatal.isEmpty())
        return fatal;
    }
    if (schema.contains("if")) {
      const bool condition =
          check(value, schema.value("if"), path, depth + 1).isEmpty();
      if (!fatal.isEmpty())
        return fatal;
      const auto branch = schema.value(condition ? "then" : "else");
      if (!branch.isUndefined()) {
        const auto why = check(value, branch, path, depth + 1);
        if (!why.isEmpty())
          return why;
      }
    }
    return fatal;
  }
};
void unsupported(const QJsonValue &value, ReferenceContext context,
                 QSet<QString> &messages, int &work, int depth = 0) {
  if (context == ReferenceContext::Literal || depth > 32 || --work < 0)
    return;
  if (value.isObject()) {
    const auto object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
      if (context == ReferenceContext::Schema) {
        static const QSet<QString> unknown{"$dynamicRef",
                                           "$dynamicAnchor",
                                           "$recursiveRef",
                                           "$recursiveAnchor",
                                           "$id",
                                           "$anchor",
                                           "unevaluatedProperties",
                                           "unevaluatedItems",
                                           "dependentSchemas",
                                           "contentSchema",
                                           "contentEncoding",
                                           "dependencies",
                                           "additionalItems"};
        if (unknown.contains(it.key()))
          messages.insert(
              QStringLiteral("Schema 关键字 %1 未执行校验，请人工核对。")
                  .arg(it.key()));
        if (it.key() == "x-portbridge-redacted-constraints")
          messages.insert(QStringLiteral(
              "敏感字段的 const/enum "
              "字面值已从公开模型移除；这些约束不在本地执行，由服务端验证。"));
        if (it.key() == "format") {
          static const QSet<QString> formats{
              "date", "date-time",     "uuid", "email",
              "uri",  "uri-reference", "ipv4", "ipv6"};
          if (!formats.contains(it.value().toString()))
            messages.insert(
                QStringLiteral("Schema format=%1 仅作为注释，请人工核对。")
                    .arg(it.value().toString().left(64)));
        }
      }
      unsupported(it.value(),
                  referenceChildContext(context, it.key(), it.value()),
                  messages, work, depth + 1);
    }
  } else if (value.isArray())
    for (const auto &item : value.toArray())
      unsupported(item, context, messages, work, depth + 1);
}
} // namespace
QString validateSchemaInstance(const QJsonValue &value,
                               const QJsonValue &schema, const QString &path) {
  SchemaCheck check;
  return check.check(value, schema, path);
}
QStringList unsupportedSchemaKeywords(const QJsonValue &schema) {
  QSet<QString> messages;
  int work = 100000;
  unsupported(schema, ReferenceContext::Schema, messages, work);
  auto result = messages.values();
  result.sort();
  if (result.size() > 16)
    result = result.mid(0, 16);
  return result;
}
} // namespace portbridge::openapi
