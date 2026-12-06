#pragma once

#include <QString>
#include <QVariant>
#include <QVariantMap>

namespace flipx {

// Key/value persistence used by AppSettings. Implemented by
// storage::SettingsRepository (SQLite); tests may use an in-memory store.
class ISettingsStore {
public:
    virtual ~ISettingsStore() = default;

    virtual QVariantMap loadAll() = 0;
    virtual bool save(const QString& key, const QVariant& value) = 0;
    virtual bool remove(const QString& key) = 0;
};

// Simple in-memory implementation (tests, and fallback when the database
// cannot be opened so the app still runs with defaults).
class InMemorySettingsStore final : public ISettingsStore {
public:
    QVariantMap loadAll() override { return m_values; }
    bool save(const QString& key, const QVariant& value) override
    {
        m_values.insert(key, value);
        return true;
    }
    bool remove(const QString& key) override { return m_values.remove(key) > 0; }

private:
    QVariantMap m_values;
};

} // namespace flipx
