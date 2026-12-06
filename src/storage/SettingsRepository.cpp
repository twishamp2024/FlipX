#include "Repositories.h"

#include "StorageUtils.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QLocale>

#include <cmath>
#include <limits>

namespace flipx {

using namespace storage_detail;

namespace {

QString jsonString(const QString& value)
{
    // QJsonDocument only serialises arrays/objects: wrap and strip the brackets.
    const QByteArray json = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

// Serialises a scalar QVariant as JSON text; std::nullopt if unsupported.
std::optional<QString> encode(const QVariant& value)
{
    switch (value.typeId()) {
    case QMetaType::Bool:
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case QMetaType::Int:
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Long:
    case QMetaType::UInt:
    case QMetaType::ULong:
    case QMetaType::LongLong:
        return QString::number(value.toLongLong());
    case QMetaType::ULongLong:
        return QString::number(value.toULongLong());
    case QMetaType::Double:
    case QMetaType::Float: {
        const double d = value.toDouble();
        if (!std::isfinite(d))
            return std::nullopt;
        QString text = QString::number(d, 'g', QLocale::FloatingPointShortest);
        // Keep the value recognisable as floating point when it is integral.
        if (!text.contains(u'.') && !text.contains(u'e') && !text.contains(u'E'))
            text += QStringLiteral(".0");
        return text;
    }
    case QMetaType::QString:
        return jsonString(value.toString());
    case QMetaType::QColor: {
        const QColor color = value.value<QColor>();
        if (!color.isValid())
            return std::nullopt;
        return jsonString(color.name(QColor::HexArgb).toUpper());
    }
    case QMetaType::QStringList:
    case QMetaType::QVariantList:
    case QMetaType::QVariantMap:
    case QMetaType::QVariantHash:
    case QMetaType::QByteArray:
        return std::nullopt;
    default:
        if (value.isValid() && value.canConvert<QString>())
            return jsonString(value.toString());
        return std::nullopt;
    }
}

// Parses JSON scalar text back into a typed QVariant.
QVariant decode(const QString& text)
{
    QJsonParseError error{};
    const QJsonDocument doc =
        QJsonDocument::fromJson(QByteArrayLiteral("[") + text.toUtf8() + QByteArrayLiteral("]"), &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray() || doc.array().size() != 1) {
        qCDebug(lcStorage) << "Settings value is not JSON, returning raw text:" << text;
        return text;
    }
    const QJsonValue v = doc.array().at(0);
    switch (v.type()) {
    case QJsonValue::Bool:
        return v.toBool();
    case QJsonValue::Double: {
        const QString trimmed = text.trimmed();
        if (!trimmed.contains(u'.') && !trimmed.contains(u'e') && !trimmed.contains(u'E')) {
            bool ok = false;
            const qlonglong integer = trimmed.toLongLong(&ok);
            if (ok) {
                if (integer >= std::numeric_limits<int>::min() && integer <= std::numeric_limits<int>::max())
                    return int(integer);
                return integer;
            }
        }
        return v.toDouble();
    }
    case QJsonValue::String:
        return v.toString();
    case QJsonValue::Null:
    case QJsonValue::Undefined:
        return {};
    case QJsonValue::Array:
    case QJsonValue::Object:
        return text;
    }
    return text;
}

} // namespace

QVariantMap SettingsRepository::loadAll()
{
    constexpr const char* context = "SettingsRepository::loadAll";
    QVariantMap values;
    const auto database = openDatabase(m_db, context);
    if (!database)
        return values;
    QSqlQuery q(*database);
    q.setForwardOnly(true);
    if (!prepare(q, QStringLiteral("SELECT key, value FROM settings"), context) || !execute(q, context))
        return values;
    while (q.next()) {
        const QVariant value = decode(q.value(1).toString());
        if (value.isValid())
            values.insert(q.value(0).toString(), value);
    }
    return values;
}

bool SettingsRepository::save(const QString& key, const QVariant& value)
{
    constexpr const char* context = "SettingsRepository::save";
    if (key.isEmpty()) {
        qCWarning(lcStorage) << context << "rejected an empty key";
        return false;
    }
    const auto encoded = encode(value);
    if (!encoded) {
        qCWarning(lcStorage) << context << "cannot store value of type" << value.typeName() << "for key" << key;
        return false;
    }
    const auto database = openDatabase(m_db, context);
    if (!database)
        return false;
    QSqlQuery q(*database);
    if (!prepare(q,
                 QStringLiteral("INSERT INTO settings (key, value) VALUES (?, ?) "
                                "ON CONFLICT(key) DO UPDATE SET value = excluded.value"),
                 context))
        return false;
    q.addBindValue(key);
    q.addBindValue(*encoded);
    return execute(q, context);
}

bool SettingsRepository::remove(const QString& key)
{
    constexpr const char* context = "SettingsRepository::remove";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return false;
    QSqlQuery q(*database);
    if (!prepare(q, QStringLiteral("DELETE FROM settings WHERE key = ?"), context))
        return false;
    q.addBindValue(key);
    return execute(q, context) && q.numRowsAffected() > 0;
}

std::optional<QVariant> SettingsRepository::value(const QString& key) const
{
    constexpr const char* context = "SettingsRepository::value";
    const auto database = openDatabase(m_db, context);
    if (!database)
        return std::nullopt;
    QSqlQuery q(*database);
    if (!prepare(q, QStringLiteral("SELECT value FROM settings WHERE key = ?"), context))
        return std::nullopt;
    q.addBindValue(key);
    if (!execute(q, context) || !q.next())
        return std::nullopt;
    const QVariant decoded = decode(q.value(0).toString());
    if (!decoded.isValid())
        return std::nullopt;
    return decoded;
}

} // namespace flipx
