#ifndef SESSIONSTORE_H
#define SESSIONSTORE_H
#include <QList>
#include <QJsonObject>
#include <QLockFile>
#include <memory>
#include <vector>
#include <QString>
#include <QStringList>
struct RecoveryDocument { QString filename; QString text; int line = 0; int column = 0; };
namespace SessionStore {
// A live window owns one journal. Only unlocked journals can be merged, and
// their old copies remain locked until the merged journal is on disk.
class OpenJournal {
public:
    QJsonObject acquire(const QString &primary, bool mergeInactive, QStringList &notices);
    bool write(const QJsonObject &state, QString &error);
    static QString fileKey(const QString &name);
private:
    struct Slot { QString path; std::unique_ptr<QLockFile> lock; };
    std::unique_ptr<Slot> mSlot;
    std::vector<Slot> mImports;
    QByteArray mLastBytes;
    QString mFailure;
};
constexpr qsizetype MaxDocumentUnits = 32 * 1024 * 1024;
constexpr qint64 MaxBytes = 128 * 1024 * 1024;
bool write(const QString &path, const QList<RecoveryDocument> &documents, QString &error);
bool read(const QString &path, QList<RecoveryDocument> &documents, QString &error);
}
#endif
