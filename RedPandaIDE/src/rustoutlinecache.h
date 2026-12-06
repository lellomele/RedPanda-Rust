// Copyright © 2026 Ing. prof. Raffaele Mele
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef RUSTOUTLINECACHE_H
#define RUSTOUTLINECACHE_H

#include <QFutureWatcher>
#include <QJsonArray>
#include <memory>
#include <optional>

class RustOutlineCache final : public QObject {
    Q_OBJECT
public:
    struct Document {
        QString file;
        QString text; // The editor snapshot, normalized as for documentSymbol.
        QString configuration;
    };

    explicit RustOutlineCache(QString directory, QObject *parent = nullptr);
    void restore(quint64 ticket, Document document);
    void save(Document document, QJsonArray symbols);

signals:
    void restored(quint64 ticket, const QString &file, const QString &text,
                  const QString &configuration, const QJsonArray &symbols);

private:
    struct Read { quint64 ticket; Document document; };
    struct Writer;
    void startRead(Read request);

    const QString mDirectory;
    QFutureWatcher<std::optional<QJsonArray>> mReader;
    std::optional<Read> mReading, mNextRead;
    std::shared_ptr<Writer> mWriter;
};
#endif
