// Copyright © 2026 Ing. prof. Raffaele Mele
// SPDX-License-Identifier: GPL-3.0-or-later
#include "rustoutlinecache.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMutex>
#include <QSaveFile>
#include <QThreadPool>
#include <QtConcurrentRun>
#include <utility>

namespace {
constexpr qsizetype MaxPayload = 1024 * 1024;
constexpr qsizetype DigestBytes = 32;
const QByteArray Magic("RPO1");

QByteArray digest(QByteArrayView bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

bool eligible(const RustOutlineCache::Document &doc) {
    return !doc.file.isEmpty() && doc.file.size() <= 4096 &&
           doc.configuration.size() <= 16384 && doc.text.size() <= 4 * 1024 * 1024;
}

QString slot(const QString &directory, const QString &file) {
    // Fixed slots bound both disk use and housekeeping. A collision is a cache miss.
    const auto hash = digest(file.toUtf8());
    const auto index = static_cast<unsigned char>(hash.front()) % 32;
    return QDir(directory).filePath(QString::number(index) + ".outline");
}

QByteArray identity(const RustOutlineCache::Document &doc) {
    if (!doc.text.isValidUtf16())
        return {};
    const auto textHash = digest(doc.text.toUtf8()).toHex();
    return digest(QJsonDocument(QJsonArray{doc.file, doc.configuration,
                                          QString::fromLatin1(textHash)}).toJson(QJsonDocument::Compact));
}

std::optional<QJsonArray> load(const QString &directory, const RustOutlineCache::Document &doc) {
    QFile input(slot(directory, doc.file));
    const auto header = Magic.size() + 2 * DigestBytes;
    if (!input.open(QIODevice::ReadOnly) || input.size() <= header || input.size() > header + MaxPayload)
        return {};
    const QByteArray bytes = input.read(header + MaxPayload + 1);
    if (input.error() != QFile::NoError || !input.atEnd() || bytes.size() > header + MaxPayload ||
        bytes.size() <= header || !bytes.startsWith(Magic))
        return {};
    const QByteArrayView data(bytes);
    const auto key = identity(doc);
    if (key.isEmpty() || data.sliced(Magic.size(), DigestBytes) != key)
        return {};
    const auto payload = data.sliced(header);
    if (data.sliced(Magic.size() + DigestBytes, DigestBytes) != digest(payload))
        return {};
    const auto json = QJsonDocument::fromJson(payload.toByteArray());
    if (!json.isArray())
        return {};
    return json.array();
}

void store(const QString &directory, const RustOutlineCache::Document &doc, const QJsonArray &symbols) {
    const auto payload = QJsonDocument(symbols).toJson(QJsonDocument::Compact);
    if (payload.size() > MaxPayload)
        return;
    const auto key = identity(doc);
    if (key.isEmpty() || !QDir().mkpath(directory))
        return;
    const QByteArray record = Magic + key + digest(payload) + payload;
    QSaveFile out(slot(directory, doc.file));
    out.setDirectWriteFallback(false);
    if (out.open(QIODevice::WriteOnly) && out.write(record) == record.size())
        out.commit();
}
}

struct RustOutlineCache::Writer {
    struct Entry { Document document; QJsonArray symbols; };
    QMutex mutex;
    std::optional<Entry> next;
    bool running = false;
};

RustOutlineCache::RustOutlineCache(QString directory, QObject *parent)
    : QObject(parent), mDirectory(std::move(directory)), mWriter(std::make_shared<Writer>()) {
    connect(&mReader, &QFutureWatcherBase::finished, this, [this] {
        auto current = std::exchange(mReading, std::nullopt);
        const auto result = mReader.result();
        if (mNextRead) {
            auto next=std::exchange(mNextRead,std::nullopt);
            startRead(std::move(*next));
        } else if (current && result) {
            const auto &doc = current->document;
            emit restored(current->ticket, doc.file, doc.text, doc.configuration, *result);
        }
    });
}

void RustOutlineCache::startRead(Read request) {
    mReading = std::move(request);
    mReader.setFuture(QtConcurrent::run([dir = mDirectory, doc = mReading->document] {
        return load(dir, doc);
    }));
}

void RustOutlineCache::restore(quint64 ticket, Document document) {
    if (mDirectory.isEmpty() || !eligible(document))
        return;
    Read request{ticket, std::move(document)};
    if (mReading)
        mNextRead = std::move(request);
    else
        startRead(std::move(request));
}

void RustOutlineCache::save(Document document, QJsonArray symbols) {
    if (mDirectory.isEmpty() || !eligible(document))
        return;
    const auto writer = mWriter;
    QMutexLocker lock(&writer->mutex);
    writer->next = Writer::Entry{std::move(document), std::move(symbols)};
    if (writer->running)
        return;
    writer->running = true;
    // One writer plus the most recent pending save. It owns only value snapshots
    // and may finish after the editor or cache QObject has been destroyed.
    QThreadPool::globalInstance()->start([writer, dir = mDirectory] {
        for (;;) {
            std::optional<Writer::Entry> entry;
            {
                QMutexLocker guard(&writer->mutex);
                entry.swap(writer->next);
                if (!entry) {
                    writer->running = false;
                    return;
                }
            }
            store(dir, entry->document, entry->symbols);
        }
    });
}
