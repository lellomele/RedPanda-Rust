#include "sessionstore.h"
#include <QDir>
#include <QFile>
#include <QSet>
#include <QUuid>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>
#include <QCoreApplication>
#include <limits>
namespace SessionStore {
static QString message(const char *s) { return QCoreApplication::translate("SessionStore", s); }
static bool validCoordinate(const QJsonObject &object, const char *name) {
    if (!object.contains(name)) return true; // Legacy snapshots may omit caret metadata.
    const auto value = object.value(name);
    if (!value.isDouble()) return false;
    const double number = value.toDouble();
    return number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max() && number == value.toInt();
}
constexpr qsizetype MaxJournalBytes = 4 * 1024 * 1024;
QString OpenJournal::fileKey(const QString &name) {
    auto key = QDir::cleanPath(QDir::fromNativeSeparators(name));
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    return key;
}

QJsonObject OpenJournal::acquire(const QString &primary, bool mergeInactive, QStringList &notices) {
    const QFileInfo base(primary);
    const auto directory = base.absoluteDir();
    const QString prefix = base.completeBaseName() + "-window-";
    auto claim = [&](const QString &path) -> std::unique_ptr<Slot> {
        auto lock = std::make_unique<QLockFile>(path + ".lock");
        lock->setStaleLockTime(0); // Active windows may be open for days.
        if (lock->tryLock()) return std::make_unique<Slot>(Slot{path, std::move(lock)});
        if (lock->error() != QLockFile::LockFailedError) {
            mFailure = message("Cannot lock the session journal: ") + path;
        }
        return {};
    };
    mSlot = claim(primary);
    const bool primaryOwner = bool(mSlot);
    if (!mSlot && mFailure.isEmpty()) {
        // A fresh identity prevents a second window from overwriting the first
        // or adopting a session that the primary window is already restoring.
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        mSlot = claim(directory.filePath(prefix + id + ".json"));
    }
    if (!mSlot) {
        if (mFailure.isEmpty()) mFailure = message("Session journal unavailable.");
        notices.append(mFailure);
        return {};
    }

    QJsonObject merged;
    QJsonArray rows;
    QSet<QString> seen;
    auto readSlot = [&](const Slot &slot, bool primaryState) {
        QFile file(slot.path);
        if (!file.exists()) return false;
        if (!file.open(QIODevice::ReadOnly)) {
            const QString reason = file.errorString() + ": " + slot.path;
            notices.append(reason);
            if (primaryState) mFailure = reason;
            return false;
        }
        const auto bytes = file.read(MaxJournalBytes + 1);
        const bool readOk = file.error() == QFile::NoError;
        file.close();
        if (!readOk) {
            if (primaryState) mFailure = message("Cannot read the session journal: ") + slot.path;
            notices.append(message("Session journal retained: ") + slot.path);
            return false;
        }
        const auto doc = bytes.size() <= MaxJournalBytes ? QJsonDocument::fromJson(bytes) : QJsonDocument();
        const auto object = doc.object();
        const auto entries = object.value("files");
        bool valid = doc.isObject() && entries.isArray();
        for (const auto &entry : entries.toArray()) {
            if (entry.toObject().value("filename").toString().isEmpty()) { valid = false; break; }
        }
        if (!valid) {
            const QString retained = slot.path + ".retained-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (QFile::rename(slot.path, retained)) {
                notices.append(message("Unreadable session journal retained: ") + retained);
            } else {
                const auto reason = message("Cannot archive unreadable session journal: ") + slot.path;
                notices.append(reason);
                if (primaryState) mFailure = reason;
            }
            return false;
        }
        if (merged.isEmpty()) merged = object;
        for (const auto &entry : entries.toArray()) {
            auto row = entry.toObject();
            const auto key = fileKey(row.value("filename").toString());
            if (seen.contains(key)) continue;
            if (!primaryState && !rows.isEmpty()) row["focused"] = false;
            seen.insert(key);
            rows.append(row);
        }
        return true;
    };
    readSlot(*mSlot, true);
    if (primaryOwner && mergeInactive && mFailure.isEmpty()) {
        for (const auto &name : directory.entryList({prefix + "*.json"}, QDir::Files, QDir::Name)) {
            const auto path = directory.filePath(name);
            auto lock = std::make_unique<QLockFile>(path + ".lock");
            lock->setStaleLockTime(0);
            if (!lock->tryLock()) continue;
            Slot slot{path, std::move(lock)};
            if (readSlot(slot, false)) mImports.push_back(std::move(slot));
        }
    }
    merged["files"] = rows;
    return merged;
}
bool OpenJournal::write(const QJsonObject &state, QString &error) {
    if (!mSlot || !mFailure.isEmpty()) {
        error = mFailure.isEmpty() ? message("Session journal unavailable.") : mFailure;
        return false;
    }
    const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
    if (bytes.size() > MaxJournalBytes) { error = message("Open-session journal exceeds 4 MiB."); return false; }
    if (bytes != mLastBytes) {
        QSaveFile file(mSlot->path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            error = file.errorString();
            return false;
        }
        mLastBytes = bytes;
    }
    for (auto it = mImports.begin(); it != mImports.end();) {
        if (!QFile::exists(it->path) || QFile::remove(it->path)) it = mImports.erase(it);
        else ++it;
    }
    error.clear();
    return true;
}

static qint64 quotedSize(const QString &value) {
    qint64 size = 2;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const auto unit = value.at(i).unicode();
        if (unit == '"' || unit == '\\' || unit == 8 || unit == 9 || unit == 10 || unit == 12 || unit == 13) size += 2;
        else if (unit < 32) size += 6;
        else if (unit < 128) ++size;
        else if (unit < 2048) size += 2;
        else if (QChar::isHighSurrogate(unit) && i + 1 < value.size() && value.at(i+1).isLowSurrogate()) { size += 4; ++i; }
        else if (QChar::isSurrogate(unit)) size += 6;
        else size += 3;
    }
    return size;
}
bool write(const QString &path, const QList<RecoveryDocument> &documents, QString &error) {
    if (documents.size() > 256) { error = message("Too many documents for one recovery snapshot (maximum 256)."); return false; }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) { error = file.errorString(); return false; }
    const auto stamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toLatin1();
    const QByteArray header = "{\"version\":1,\"savedAt\":\"" + stamp + "\",\"documents\":[";
    if (file.write(header) != header.size()) { error = file.errorString(); return false; }
    bool first = true;
    for (const auto &d : documents) {
        if (d.text.size() > MaxDocumentUnits || d.filename.size() > 4096) { error = message("A document exceeds the recovery size limit."); return false; }
        if (file.pos() + quotedSize(d.text) + quotedSize(d.filename) + 2 > MaxBytes) { error = message("Recovery snapshot exceeds 128 MB."); return false; }
        const auto entry = QJsonDocument(QJsonObject{{"filename", d.filename}, {"text", d.text}, {"line", d.line}, {"column", d.column}}).toJson(QJsonDocument::Compact);
        if (file.pos() + entry.size() + !first + 2 > MaxBytes) { error = message("Recovery snapshot exceeds 128 MB."); return false; }
        if ((!first && file.write(",",1) != 1) || file.write(entry) != entry.size()) { error = file.errorString(); return false; }
        first = false;
    }
    if (file.write("]}",2) != 2 || !file.commit()) { error = file.errorString(); return false; }
    error.clear();
    return true;
}
bool read(const QString &path, QList<RecoveryDocument> &documents, QString &error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { error = file.errorString(); return false; }
    if (file.size() > MaxBytes) { error = message("Recovery snapshot exceeds 128 MB."); return false; }
    const auto bytes = file.read(MaxBytes + 1);
    if (bytes.size() > MaxBytes || file.error() != QFile::NoError) { error = message("Could not read recovery snapshot."); return false; }
    QJsonParseError parse; const auto doc = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !doc.isObject() || doc.object().value("version").toInt() != 1 || !doc.object().value("documents").isArray()) {
        error = message("Invalid recovery snapshot."); return false;
    }
    const auto entries = doc.object().value("documents").toArray();
    if (entries.size() > 256) { error = message("Too many documents in recovery snapshot."); return false; }
    QList<RecoveryDocument> candidate;
    for (const auto &value : entries) {
        if (!value.isObject()) { error = message("Invalid recovery document."); return false; }
        auto o = value.toObject();
        if (!validCoordinate(o, "line") || !validCoordinate(o, "column") || !o.value("filename").isString() || !o.value("text").isString() || o.value("text").toString().size() > 32 * 1024 * 1024 || o.value("filename").toString().size() > 4096) {
            error = message("Invalid recovery document."); return false;
        }
        candidate.append({o.value("filename").toString(), o.value("text").toString(), qMax(0, o.value("line").toInt()), qMax(0, o.value("column").toInt())});
    }
    documents = candidate; error.clear(); return true;
}
}
