#ifdef ENABLE_VCS
#include "gitmanager.h"
#endif
#include "../utils.h"
#include "../settings.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QApplication>
#include <QEventLoop>
#include <QProgressDialog>
#include <QScopeGuard>
#include <QTimer>
#include <QThread>
#include <memory>
#include "../processjob.h"

GitManager::GitManager(QObject *parent) : QObject(parent)
{
}

GitManager::GitManager(const QString &gitPath, const QString &appDir, const QString &helperDir)
    : mQueryGitPath(gitPath), mQueryAppDir(appDir), mQueryHelperDir(helperDir)
{
}

bool GitManager::createRepository(const QString &folder, QString &output)
{
    output.clear();
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        output = QStringLiteral("fatal: ") + tr("The repository folder does not exist.");
        return false;
    }
    QDir directory(folder);
    const QString absoluteFolder = directory.absolutePath();
    QString currentBranch;
    if (hasRepository(absoluteFolder, currentBranch)) {
        output = QStringLiteral("fatal: ") + tr("Folder \"%1\" already has a repository!").arg(folder);
        return false;
    }
    output = runGit(absoluteFolder, QStringList{"init"});
    if (!isSuccess(output))
        return false;

    // Git initialization must succeed before touching default rules. Existing
    // files (including links) are user data: preserve them and do not stage them.
    const QString ignorePath = directory.filePath(".gitignore");
    const QFileInfo existing(ignorePath);
    if (existing.exists() || existing.isSymLink())
        return true;
    QStringList contents{".git", "*.o", "*.exe", "*.layout"};
    if(QCoreApplication::applicationName()=="RedPandaRust")contents.append("/target/");
#ifdef Q_OS_UNIX
    contents.append("*.");
#endif
    const QByteArray bytes = (contents.join('\n') + '\n').toUtf8();
    QSaveFile ignore(ignorePath);
    ignore.setDirectWriteFallback(false);
    if (!ignore.open(QIODevice::WriteOnly) || ignore.write(bytes) != bytes.size()) {
        ignore.cancelWriting();
        output = QStringLiteral("fatal: ") + tr("Cannot create \"%1\": %2").arg(ignorePath, ignore.errorString());
        return false;
    }
    // Preserve a rule file created by another operation during initialization.
    const QFileInfo beforeCommit(ignorePath);
    if (beforeCommit.exists() || beforeCommit.isSymLink()) {
        ignore.cancelWriting();
        return true;
    }
    if (!ignore.commit()) {
        output = QStringLiteral("fatal: ") + tr("Cannot save \"%1\": %2").arg(ignorePath, ignore.errorString());
        return false;
    }
    QString stageOutput;
    if (!add(absoluteFolder, ".gitignore", stageOutput)) {
        output = stageOutput.isEmpty() ? QStringLiteral("fatal: ") + tr("Cannot stage the generated ignore file.") : stageOutput;
        return false;
    }
    return true;
}

bool GitManager::hasRepository(const QString &folder, QString& currentBranch)
{
    if (folder.isEmpty())
        return false;
    QStringList args;
    args.append("status");
    args.append("-b");
    args.append("-u");
    args.append("no");
    args.append("--ignored=no");
    QString output = runGit(folder,args);
    if (output.startsWith("HEAD detached at ") || output.startsWith("HEAD detached from ")) {
        currentBranch = QStringLiteral("HEAD");
        return true;
    }
    bool result = output.startsWith("On branch");
    if (result) {
        int pos = QString("On branch").length();
        while (pos<output.length() && output[pos].isSpace())
            pos++;
        int endPos = pos;
        while (endPos<output.length() && !output[endPos].isSpace())
            endPos++;
        currentBranch = output.mid(pos,endPos-pos);
    }
    return result;
}

QString GitManager::rootFolder(const QString &folder)
{
    QStringList args;
    args.append("rev-parse");
    args.append("--show-toplevel");
    const QString output = runGit(folder,args).trimmed();
    if (!isSuccess(output) || !QDir::isAbsolutePath(output) || !QFileInfo(output).isDir())
        return {};
    return QDir::cleanPath(output);
}

bool GitManager::isFileInRepository(const QFileInfo& fileInfo)
{
    QStringList args;
    args.append("ls-files");
    args.append("--");
    args.append(fileInfo.fileName());
    QString output = runGit(fileInfo.absolutePath(),args);
    return pathLines(output).contains(fileInfo.fileName());
}

bool GitManager::isFileStaged(const QFileInfo &fileInfo)
{
    QStringList args;
    args.append("diff");
    args.append("--staged");
    args.append("--name-only");
    args.append("--");
    args.append(fileInfo.fileName());
    QString output = runGit(fileInfo.absolutePath(),args);
    return pathLines(output).contains(fileInfo.fileName());
}

bool GitManager::isFileChanged(const QFileInfo &fileInfo)
{
    QStringList args;
    args.append("diff");
    args.append("--name-only");
    args.append("--");
    args.append(fileInfo.fileName());
    QString output = runGit(fileInfo.absolutePath(),args);
    return pathLines(output).contains(fileInfo.fileName());
}

bool GitManager::add(const QString &folder, const QString &path, QString& output)
{
    QStringList args;
    args.append("add");
    args.append("--");
    args.append(path);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::remove(const QString &folder, const QString &path, QString& output)
{
    QStringList args;
    args.append("rm");
    args.append("--");
    args.append(path);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::rename(const QString &folder, const QString &oldName,
                        const QString &newName, QString& output)
{
    QStringList args;
    args.append("mv");
    args.append("--");
    args.append(oldName);
    args.append(newName);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::restore(const QString &folder, const QString &path, QString& output)
{
    QStringList args;
    args.append("restore");
    args.append("--");
    if (path.isEmpty())
        args.append(".");
    else
        args.append(path);
    output = runGit(folder,args);
    return isSuccess(output);
}

int GitManager::logCounts(const QString &folder, const QString &branch)
{
    QStringList args;
    args.append("rev-list");
    args.append("--count");
    if (branch.isEmpty())
        args.append("HEAD");
    else
        args.append(branch);
    QString s = runGit(folder,args).trimmed();
    bool ok;
    int result = s.toInt(&ok);
    if (!ok)
        result = 0;
    return result;
}

QList<PGitCommitInfo> GitManager::log(const QString &folder, int start, int count, const QString &branch)
{
    QStringList args;
    args.append("log");
    args.append("--skip");
    args.append(QString("%1").arg(start));
    args.append("-n");
    args.append(QString("%1").arg(count));
    args.append("--format=medium");
    args.append("--date=iso-strict");
    if (branch.isEmpty())
        args.append("HEAD");
    else
        args.append(branch);
    QString output = runGit(folder,args);
    QStringList lines = textToLines(output);
    QList<PGitCommitInfo> result;
    int pos = 0;
    PGitCommitInfo commitInfo;
    while (pos<lines.length()) {
        if (lines[pos].startsWith("commit ")) {
            commitInfo = std::make_shared<GitCommitInfo>();
            commitInfo->commitHash=lines[pos].mid(QString("commit ").length()).trimmed();
            result.append(commitInfo);
        } else if(!commitInfo) {
            break;
        } else if (lines[pos].startsWith("Author:")) {
            commitInfo->author=lines[pos].mid(QString("Author:").length()).trimmed();
        } else if (lines[pos].startsWith("Date:")) {
            commitInfo->authorDate=QDateTime::fromString(lines[pos].mid(QString("Date:").length()).trimmed(),Qt::ISODate);
        } else if (!lines[pos].trimmed().isEmpty()) {
            if (commitInfo->title.isEmpty()) {
                commitInfo->title = lines[pos].trimmed();
            } else {
                commitInfo->fullCommitMessage.append(lines[pos].trimmed()+"\n");
            }
        }
        pos++;
    }
    return result;
}

QStringList GitManager::listFiles(const QString &folder)
{
    QStringList args;
    args.append("ls-files");
    return pathLines(runGit(folder,args));
}

QStringList GitManager::listStagedFiles(const QString &folder)
{
    QStringList args;
    args.append("diff");
    args.append("--staged");
    args.append("--name-only");
    return pathLines(runGit(folder,args));
}

QStringList GitManager::listChangedFiles(const QString &folder)
{
    QStringList args;
    args.append("diff");
    args.append("--name-only");
    return pathLines(runGit(folder,args));
}

QStringList GitManager::listConflicts(const QString &folder)
{
    QStringList args;
    args.append("diff");
    args.append("--name-only");
    args.append("--diff-filter=U");
    return pathLines(runGit(folder,args));
}

QStringList GitManager::listRemotes(const QString &folder)
{
    QStringList args;
    args.append("remote");
    return textToLines(runGit(folder,args));
}

bool GitManager::removeRemote(const QString &folder, const QString &remoteName, QString& output)
{
    QStringList args;
    args.append("remote");
    args.append("remove");
    args.append(remoteName);

    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::renameRemote(const QString &folder, const QString &oldName, const QString &newName, QString &output)
{
    QStringList args;
    args.append("remote");
    args.append("rename");
    args.append(oldName);
    args.append(newName);

    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::addRemote(const QString &folder, const QString &name, const QString &url, QString &output)
{
    QStringList args;
    args.append("remote");
    args.append("add");
    args.append(name);
    args.append(url);

    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::setRemoteURL(const QString &folder, const QString &name, const QString &newURL, QString &output)
{
    QStringList args;
    args.append("remote");
    args.append("set-url");
    args.append(name);
    args.append(newURL);

    output = runGit(folder,args);
    return isSuccess(output);
}

QString GitManager::getRemoteURL(const QString &folder, const QString &name)
{
    QStringList args;
    args.append("remote");
    args.append("get-url");
    args.append(name);
    return runGit(folder,args).trimmed();
}

QString GitManager::getBranchRemote(const QString &folder, const QString &branch)
{
    QStringList args;
    args.append("config");
    args.append("--get");
    args.append(QString("branch.%1.remote").arg(branch));
    return runGit(folder,args).trimmed();
}

QString GitManager::getBranchMerge(const QString &folder, const QString &branch)
{
    QStringList args;
    args.append("config");
    args.append("--get");
    args.append(QString("branch.%1.merge").arg(branch));
    return runGit(folder,args).trimmed();
}

bool GitManager::setBranchUpstream(
        const QString &folder,
        const QString &branch,
        const QString &remoteName,
        QString& output)
{
    QStringList args;
    args.append("branch");
    args.append(QString("--set-upstream-to=%1/%2").arg(remoteName,branch));
    args.append(branch);
    output = runGit(folder,args).trimmed();
    return isSuccess(output);
}

bool GitManager::fetch(const QString &folder, QString &output)
{
    QStringList args;
    args.append("fetch");
    output = runGit(folder,args).trimmed();
    return isSuccess(output);
}

bool GitManager::pull(const QString &folder, QString &output)
{
    QStringList args;
    args.append("pull");
    output = runGit(folder,args).trimmed();
    return isSuccess(output);
}

bool GitManager::push(const QString &folder, QString &output)
{
    QStringList args;
    args.append("push");
    output = runGit(folder,args).trimmed();
    return isSuccess(output);
}

bool GitManager::push(const QString &folder, const QString &remoteName, const QString &branch, QString &output)
{
    QStringList args;
    args.append("push");
    args.append("--set-upstream");
    args.append(remoteName);
    args.append(branch);
    output = runGit(folder,args).trimmed();
    return isSuccess(output);
}

bool GitManager::removeConfig(const QString &folder, const QString &name, QString &output)
{
    QStringList args;
    args.append("config");
    args.append("--unset-all");
    args.append(name);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::setConfig(const QString &folder, const QString &name, const QString &value, QString &output)
{
    removeConfig(folder,name,output);
    QStringList args;
    args.append("config");
    args.append("--add");
    args.append(name);
    args.append(value);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::setUserName(const QString &folder, const QString &userName, QString &output)
{
    return setConfig(folder,"user.name",userName,output);
}

bool GitManager::setUserEmail(const QString &folder, const QString &userEmail, QString &output)
{
    return setConfig(folder,"user.email",userEmail,output);
}

QString GitManager::getConfig(const QString& folder, const QString &name)
{
    QStringList args;
    args.append("config");
    args.append("--get");
    args.append(name);
    return runGit(folder,args).trimmed();
}

QString GitManager::getUserName(const QString& folder)
{
    return getConfig(folder, "user.name");
}

QString GitManager::getUserEmail(const QString& folder)
{
    return getConfig(folder, "user.email");
}

QStringList GitManager::listBranches(const QString &folder, int &current)
{
    QStringList args;
    args.append("branch");
    args.append("-a");
    args.append("-l");
    QStringList temp = textToLines(runGit(folder,args));
    current = -1;
    for (int i=0;i<temp.length();i++) {
        QString s = temp[i];
        if (s.startsWith('*')) {
            current = i;
            temp[i] = s.mid(1).trimmed();
        } else if (s.startsWith('+')) {
            temp[i] = s.mid(1).trimmed();
        } else {
            temp[i] = s.trimmed();
        }
    }
    return temp;
}

bool GitManager::switchToBranch(const QString &folder, const QString &branch,
                                bool create, bool force, bool merge, bool track,
                                bool noTrack, bool forceCreation, QString& output)
{
    QStringList args;
    args.append("switch");
    if (forceCreation)
        args.append("-C");
    else if (create)
        args.append("-c");
    if (merge)
        args.append("-m");
    if (force)
        args.append("-f");
    if (track)
        args.append("--track");
    else if (noTrack)
        args.append("--no-track");
    args.append(branch);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::merge(const QString &folder, const QString &commit, bool squash,
                       bool fastForwardOnly, bool noFastForward, bool noCommit,
                       QString& output,
                       const QString& commitMessage)
{
    QStringList args;
    args.append("merge");
    if (squash)
        args.append("--squash");
    if (fastForwardOnly)
        args.append("--ff-only");
    else if (noFastForward)
        args.append("--no-ff");
    if (noCommit)
        args.append("--no-commit");
    if (!commitMessage.isEmpty()
            && commitMessage != QObject::tr("<Auto Generated by Git>")){
        args.append("-m");
        args.append(commitMessage);
    }
    args.append(commit);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::continueMerge(const QString &folder)
{
    QStringList args;
    args.append("merge");
    args.append("--continue");
    QString output = runGit(folder,args);
    return isSuccess(output);

}

void GitManager::abortMerge(const QString &folder)
{
    QStringList args;
    args.append("merge");
    args.append("--abort");
    runGit(folder,args);
}

bool GitManager::isSuccess(const QString &output)
{
    QStringList lst = textToLines(output);
    if (!lst.isEmpty()) {
        foreach (const QString& s, lst) {
            QString last= s.trimmed();
            if (last.startsWith("error:") || last.startsWith("fatal:"))
                return false;
        }
        return true;
    }
    return true;
}

bool GitManager::clone(const QString &folder, const QString &url, QString& output)
{
    QStringList args;
    args.append("clone");
    args.append(url);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::commit(const QString &folder, const QString &message, bool autoStage, QString& output)
{
    QStringList args;
    args.append("commit");
    if (autoStage)
        args.append("-a");
    args.append("-m");
    args.append(message);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::revert(const QString &folder, QString& output)
{
    QStringList args;
    args.append("revert");
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::reset(const QString &folder, const QString &commit,
                       GitResetStrategy strategy,
                       QString& output)
{
    //todo reset type
    QStringList args;
    args.append("reset");
    switch(strategy) {
    case GitResetStrategy::Soft:
        args.append("--soft");
        break;
    case GitResetStrategy::Hard:
        args.append("--hard");
        break;
    case GitResetStrategy::Mixed:
        args.append("--mixed");
        break;
    case GitResetStrategy::Merge:
        args.append("--merge");
        break;
    case GitResetStrategy::Keep:
        args.append("--keep");
        break;
    }
    args.append(commit);
    output = runGit(folder,args);
    return isSuccess(output);
}

bool GitManager::isValid()
{
    return !mQueryGitPath.isEmpty() || (pSettings && pSettings->vcs().gitOk());
}

QString GitManager::runGit(const QString& workingFolder, const QStringList &args)
{
    if (!mOperationMutex.tryLock()) return QStringLiteral("fatal: another Git operation is running");
    const auto unlocked = qScopeGuard([this]{mOperationMutex.unlock();});
    if (!isValid())
        return "fatal: git doesn't exist";
    const bool backgroundQuery = !mQueryGitPath.isEmpty();
    QFileInfo fileInfo(backgroundQuery ? mQueryGitPath : pSettings->vcs().gitPath());
    const QString appDir = backgroundQuery ? mQueryAppDir : pSettings->dirs().appDir();
    const QString helperDir = backgroundQuery ? mQueryHelperDir : pSettings->dirs().appLibexecDir();
    if (!fileInfo.exists())
        return "fatal: git doesn't exist";
    emit gitCmdRunning(QString("Running in \"%1\": \n \"%2\" \"%3\"")
                       .arg(workingFolder,
                            fileInfo.absoluteFilePath(),
                            args.join("\" \"")));
//    qDebug()<<"---------";
//    qDebug()<<args;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    env.insert("PATH",appDir+QDir::listSeparator()+fileInfo.absolutePath()+QDir::listSeparator()+env.value("PATH"));
    const auto askPass = QDir(appDir).filePath("redpanda-win-git-askpass.exe");
#else // Unix
    const auto askPass = QDir(helperDir).filePath("redpanda-git-askpass");
#endif
    env.insert("LC_ALL", "C"); env.insert("LANGUAGE", "");
    env.insert("GIT_TERMINAL_PROMPT", "0");
    if (QFileInfo(askPass).isExecutable()) env.insert("GIT_ASKPASS", askPass);
    ProcessJob job;
    QProcess process;
    if (!job.protect(process)) return QStringLiteral("fatal: cannot protect the Git process tree");
    process.setProcessEnvironment(env); process.setWorkingDirectory(workingFolder);
    process.setProcessChannelMode(QProcess::MergedChannels);
    QEventLoop loop; QTimer deadline; deadline.setSingleShot(true);
    QByteArray bytes; QString processFailure;
    const auto abort = [&](const QString &reason) {
        if (processFailure.isEmpty()) processFailure = reason;
        job.terminate(); process.kill();
    };
    connect(&process, &QProcess::readyRead, &loop, [&] {
        const auto chunk = process.readAll();
        if (chunk.size() > 16*1024*1024-bytes.size()) abort(tr("Git output exceeds 16 MiB"));
        else bytes.append(chunk);
    });
    connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
    connect(&process, &QProcess::errorOccurred, &loop, [&](QProcess::ProcessError error) {
        if (processFailure.isEmpty()) processFailure = process.errorString();
        if (error == QProcess::FailedToStart) loop.quit();
    });
    connect(&deadline, &QTimer::timeout, &loop, [&] { abort(tr("Git timed out")); });
    // A modal progress window keeps events and repainting alive while the
    // existing synchronous Git API is in use, and prevents concurrent edits.
    const bool query=QSet<QString>{"status","ls-files","diff","log","rev-list","rev-parse","config","branch"}.contains(args.value(0));
    const bool interactive=!query&&qobject_cast<QApplication *>(QCoreApplication::instance())&&QThread::currentThread()==QCoreApplication::instance()->thread();
    std::unique_ptr<QProgressDialog> progress;
    if (interactive) {
        progress = std::make_unique<QProgressDialog>(tr("Git: %1").arg(args.value(0)), tr("Cancel"), 0, 0);
        progress->setWindowModality(Qt::ApplicationModal); progress->setMinimumDuration(500);
        progress->setValue(0);
        connect(progress.get(), &QProgressDialog::canceled, &loop, [&] { abort(tr("Git cancelled")); });
    }
    process.start(fileInfo.absoluteFilePath(), args); process.closeWriteChannel();
    if(interactive){if(process.state()!=QProcess::NotRunning){deadline.start(120000);loop.exec();deadline.stop();}}
    else{
        // QFileSystemModel calls its icon provider while holding model locks.
        // Processing the application event queue here can deadlock the model
        // during startup. Local queries are bounded and use QProcess's wait.
        if(!process.waitForFinished(query?5000:120000)){
            abort(processFailure.isEmpty()?tr("Git timed out"):processFailure);
            process.waitForFinished(1000);
        }
    }
    const auto tail = process.readAll();
    if (tail.size() <= 16*1024*1024-bytes.size()) bytes.append(tail);
    else if (processFailure.isEmpty()) processFailure = tr("Git output exceeds 16 MiB");
    if (processFailure.isEmpty() && process.exitStatus() != QProcess::NormalExit)
        processFailure = QStringLiteral("git did not exit normally");
    else if (processFailure.isEmpty() && process.exitCode() != 0)
        processFailure = QStringLiteral("git exited with code %1").arg(process.exitCode());
    // Git quotes individual path records, not log messages or diagnostics.
    // Preserve literal quotes/backslashes in all general command output.
    QString output = QString::fromUtf8(bytes);
    if (!processFailure.isEmpty()) {
        if (!output.isEmpty() && !output.endsWith('\n'))
            output.append('\n');
        // Keep Git's error prefix recognizable by isSuccess() and its callers.
        output.append(QStringLiteral("fatal: ") + processFailure);
    }
//    qDebug()<<output;
    emit gitCmdFinished(output);
//    if (output.startsWith("fatal:"))
//        throw GitError(output);
    return output;
}

QString GitManager::escapeUTF8String(const QByteArray &rawString)
{
    QByteArray stringValue;
    int p = 0;
    while (p<rawString.length()) {
        char ch = rawString[p];
        if (ch =='\\' && p+1 < rawString.length()) {
            p++;
            ch = rawString[p];
            switch (ch) {
            case '\'':
                stringValue+=0x27;
                p++;
                break;
            case '"':
                stringValue+=0x22;
                p++;
                break;
            case '?':
                stringValue+=0x3f;
                p++;
                break;
            case '\\':
                stringValue+=0x5c;
                p++;
                break;
            case 'a':
                stringValue+=0x07;
                p++;
                break;
            case 'b':
                stringValue+=0x08;
                p++;
                break;
            case 'f':
                stringValue+=0x0c;
                p++;
                break;
            case 'n':
                stringValue+=0x0a;
                p++;
                break;
            case 'r':
                stringValue+=0x0d;
                p++;
                break;
            case 't':
                stringValue+=0x09;
                p++;
                break;
            case 'v':
                stringValue+=0x0b;
                p++;
                break;
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            {
                int i=0;
                for (i=0;i<3;i++) {
                    if (p+i>=rawString.length() ||
                             rawString[p+i]<'0' || rawString[p+i]>'7')
                        break;
                }
                bool ok;
                unsigned char ch = rawString.mid(p,i).toInt(&ok,8);
                stringValue+=ch;
                p+=i;
                break;
            }
            }
        } else {
            if (ch!='\"')
                stringValue+=ch;
            p++;
        }
    }
    return QString::fromUtf8(stringValue);
}

QStringList GitManager::pathLines(const QString &output)
{
    if (!isSuccess(output)) return {};
    auto lines=textToLines(output);
    for(auto &line:lines)if(line.size()>=2&&line.startsWith('"')&&line.endsWith('"'))
        line=escapeUTF8String(line.toUtf8());
    return lines;
}

GitError::GitError(const QString &reason):BaseError(reason)
{

}
