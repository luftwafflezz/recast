#pragma once

#include "core/convertsettings.h"

#include <QList>
#include <QObject>
#include <optional>

struct Preset {
    QString name;
    ConvertSettings settings;
    bool builtIn = false;
};

// Built-in conversion presets plus the user's own, which are kept in a JSON file.
class PresetStore : public QObject {
    Q_OBJECT
public:
    // An empty path selects the standard per-user config location.
    explicit PresetStore(const QString& filePath = QString(), QObject* parent = nullptr);

    QList<Preset> presets() const;   // built-in first, then user presets by name
    std::optional<Preset> find(const QString& name) const;
    bool isBuiltIn(const QString& name) const;

    // Returns false when the name is empty or belongs to a built-in preset.
    bool save(const QString& name, const ConvertSettings& settings);
    void remove(const QString& name);

    static QString defaultPresetName();

signals:
    void changed();

private:
    void load();
    void store() const;

    QString m_filePath;
    QList<Preset> m_builtIn;
    QList<Preset> m_user;
};
