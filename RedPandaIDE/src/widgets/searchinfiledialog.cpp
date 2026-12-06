/*
 * Copyright (C) 2020-2022 Roy Qu (royqh1979@gmail.com)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#include "searchinfiledialog.h"
#include "ui_searchinfiledialog.h"
#include <QTabBar>
#include <QMessageBox>
#include <QDebug>
#include <QProgressDialog>
#include <QCompleter>
#include <QFileDialog>
#include <QButtonGroup>
#include <QDirIterator>
#include <QFutureWatcher>
#include <QEventLoop>
#include <QtConcurrent>
#include <atomic>
#include <qsynedit/document.h>
#include <qsynedit/searcher/basicsearcher.h>
#include <qsynedit/searcher/regexsearcher.h>
#include "../editor.h"
#include "../mainwindow.h"
#include "../editormanager.h"
#include "../project.h"
#include "../settings.h"
#include "../systemconsts.h"

namespace {
QStringList searchFiles(const QString &root, const QStringList &filters, bool recursive,
                        bool cargo, const std::shared_ptr<std::atomic_bool> &cancelled)
{
    QStringList directories{root}, files;
    while (!directories.isEmpty() && !cancelled->load()) {
        QDirIterator entries(directories.takeLast(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        while (!cancelled->load() && entries.hasNext()) {
            entries.next();
            const QFileInfo entry = entries.fileInfo();
            if (entry.isSymLink())
                continue;
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
            if (entry.isJunction())
                continue;
#endif
            if (entry.isDir()) {
                if (recursive && !(cargo && entry.fileName() == "target"))
                    directories.append(entry.absoluteFilePath());
            } else if (entry.isFile() && QDir::match(filters, entry.fileName())) {
                files.append(entry.absoluteFilePath());
            }
        }
    }
    return files;
}
}

SearchInFileDialog::SearchInFileDialog(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::SearchInFileDialog)
{
    setWindowFlag(Qt::WindowContextHelpButtonHint,false);
    ui->setupUi(this);
    mBasicSearchEngine= std::make_shared<QSynedit::BasicSearcher>();
    mRegexSearchEngine= std::make_shared<QSynedit::RegexSearcher>();
    ui->cbFind->completer()->setCaseSensitivity(Qt::CaseSensitive);
    connect(ui->rbCurrentFile, &QRadioButton::toggled,
            this, &SearchInFileDialog::onSearchTypeChanged);
    connect(ui->rbProject, &QRadioButton::toggled,
            this, &SearchInFileDialog::onSearchTypeChanged);
    connect(ui->rbOpenFiles, &QRadioButton::toggled,
            this, &SearchInFileDialog::onSearchTypeChanged);
    connect(ui->rbFolder, &QRadioButton::toggled,
            this, &SearchInFileDialog::onSearchTypeChanged);
    onSearchTypeChanged(true);
}

SearchInFileDialog::~SearchInFileDialog()
{
    delete ui;
}


void SearchInFileDialog::findInFiles(const QString &text)
{
    //Call show() first, to ensure cbFind has the default width.
    show();

    setComboTextAndHistory(ui->cbFind,text,mSearchKeys);
    ui->cbFind->setFocus();
    activateWindow();
}

void SearchInFileDialog::findInFiles(const QString &keyword,
                                     SearchFileScope scope,
                                     QSynedit::SearchOptions options,
                                     bool useRegex,
                                     const QString& folder, const QString& filters,
                                     bool searchSubfolders)
{
    setComboTextAndHistory(ui->cbFind,keyword,mSearchKeys);
    ui->cbFind->setFocus();

    switch(scope) {
    case SearchFileScope::currentFile:
        ui->rbCurrentFile->setChecked(true);
        break;
    case SearchFileScope::openedFiles:
        ui->rbOpenFiles->setChecked(true);
        break;
    case SearchFileScope::wholeProject:
        ui->rbProject->setChecked(true);
        ui->txtFilters->setText(filters);
        break;
    case SearchFileScope::Folder:
        ui->txtFolder->setText(folder);
        ui->txtFilters->setText(filters);
        ui->chkSearchSubFolders->setChecked(searchSubfolders);
        ui->rbFolder->setChecked(true);
        break;
    }
    // Apply options
    ui->chkRegExp->setChecked(useRegex);
    ui->chkCaseSensetive->setChecked(options.testFlag(QSynedit::ssoMatchCase));
    ui->chkWholeWord->setChecked(options.testFlag(QSynedit::ssoWholeWord));
    show();
    activateWindow();
}

void SearchInFileDialog::on_cbFind_currentTextChanged(const QString &value)
{
    ui->btnExecute->setEnabled(!value.isEmpty());
    ui->btnReplace->setEnabled(!value.isEmpty());
}

void SearchInFileDialog::on_btnCancel_clicked()
{
    this->close();
}

void SearchInFileDialog::on_btnExecute_clicked()
{
    doSearch(false);
}

void SearchInFileDialog::doSearch(bool replace)
{
    updateComboHistory(mSearchKeys, ui->cbFind->currentText());

    QSynedit::SearchOptions searchOptions = QSynedit::ssoNone;

    // Apply options
    bool useRegex = (ui->chkRegExp->isChecked());
    if (ui->chkCaseSensetive->isChecked()) {
        searchOptions.setFlag(QSynedit::ssoMatchCase);
    }
    if (ui->chkWholeWord->isChecked()) {
        searchOptions.setFlag(QSynedit::ssoWholeWord);
    }
    close();

    if (ui->txtFilters->text().trimmed().isEmpty())
        ui->txtFilters->setText("*.*");

    // int findCount=0;
    int fileSearched = 0;
    int fileHitted = 0;
    QString keyword = ui->cbFind->currentText();
    if (ui->rbOpenFiles->isChecked()) {
        PSearchResults results = pMainWindow->searchResultModel()->addSearchResults(
                    keyword,
                    searchOptions,
                    useRegex,
                    SearchFileScope::openedFiles
                    );
        // loop through editors, add results to message control
        for (int i=0;i<pMainWindow->editorManager()->pageCount();i++) {
            Editor * e=pMainWindow->editorManager()->operator[](i);
            if (e!=nullptr) {
                fileSearched++;
                PSearchResultTreeItem parentItem = batchFindInEditor(
                            e,
                            e->filename(),
                            keyword,searchOptions,useRegex);
                int t = parentItem->results.size();
                //findCount+=t;
                if (t>0) {
                    fileHitted++;
                    pMainWindow->searchResultModel()->addResultToSearchResults(results,parentItem);
                }
            }
        }
    } else if (ui->rbFolder->isChecked()
               || (ui->rbProject->isChecked() && !pMainWindow->rustProjectFolder().isEmpty())) {
        const bool cargo = ui->rbProject->isChecked();
        const QString root = cargo ? pMainWindow->rustProjectFolder() : ui->txtFolder->text();
        const bool recursive = cargo || ui->chkSearchSubFolders->isChecked();
        PSearchResults results = pMainWindow->searchResultModel()->addSearchResults(
                    keyword,
                    searchOptions,
                    useRegex,
                    cargo ? SearchFileScope::wholeProject : SearchFileScope::Folder,
                    root,
                    ui->txtFilters->text(),
                    recursive
                    );
        QProgressDialog progressDlg(
                    tr("Calculating files for searching..."),
                    tr("Abort"),
                    0,
                    0,
                    pMainWindow);

        progressDlg.setWindowModality(Qt::WindowModal);
        progressDlg.show();
        auto cancelled = std::make_shared<std::atomic_bool>(false);
        QFutureWatcher<QStringList> enumeration;
        QEventLoop wait;
        connect(&enumeration, &QFutureWatcher<QStringList>::finished, &wait, &QEventLoop::quit);
        connect(&progressDlg, &QProgressDialog::canceled, &wait, [cancelled, &wait] {
            cancelled->store(true);
            wait.quit();
        });
        enumeration.setFuture(QtConcurrent::run(searchFiles, root, ui->txtFilters->text().split(';'),
                                                recursive, cargo, cancelled));
        if (!enumeration.isFinished())
            wait.exec();
        if (cancelled->load() || !enumeration.isFinished()) {
            cancelled->store(true);
            return;
        }
        const QStringList files = enumeration.result();
        progressDlg.setAutoReset(false);
        progressDlg.setMaximum(files.count());
        int i=0;
        for (const QString &curFilename : files) {
            i++;
            progressDlg.setValue(i);
            progressDlg.setLabelText(tr("Searching %1/%2...").arg(i).arg(files.count())+"<br/>"+curFilename);
            QCoreApplication::processEvents();
            if (progressDlg.wasCanceled())
                break;
            Editor * e = pMainWindow->editorManager()->getOpenedEditor(curFilename);
            if (e) {
                fileSearched++;
                PSearchResultTreeItem parentItem = batchFindInEditor(
                            e,
                            e->filename(),
                            keyword,searchOptions,useRegex);
                int t = parentItem->results.size();
                //findCount+=t;
                if (t>0) {
                    fileHitted++;
                    pMainWindow->searchResultModel()->addResultToSearchResults(results,parentItem);
                }
            } else if (fileExists(curFilename)) {
                QSynedit::QSynEdit editor;
                QByteArray realEncoding;
                if (searchOptions.testFlag(QSynedit::ssoWholeWord))
                    editor.setSyntaxer(SyntaxerManager::getSyntaxer(getFileType(curFilename)));
                try{
                    editor.loadFromFile(curFilename,ENCODING_AUTO_DETECT, realEncoding);
                } catch (QSynedit::BinaryFileError e) {
                    continue;
                } catch (FileError e) {
                    continue;
                }
                fileSearched++;
                PSearchResultTreeItem parentItem = batchFindInEditor(
                            &editor,
                            curFilename,
                            keyword,searchOptions,useRegex);
                int t = parentItem->results.size();
                //findCount+=t;
                if (t>0) {
                    fileHitted++;
                    pMainWindow->searchResultModel()->addResultToSearchResults(results,parentItem);
                }
            }
        }
    } else if (ui->rbCurrentFile->isChecked()) {
        PSearchResults results = pMainWindow->searchResultModel()->addSearchResults(
                    keyword,
                    searchOptions,
                    useRegex,
                    SearchFileScope::currentFile
                    );
        Editor * e= pMainWindow->editorManager()->getEditor();
        if (e!=nullptr) {
            fileSearched++;
            PSearchResultTreeItem parentItem = batchFindInEditor(
                        e,
                        e->filename(),
                        keyword,searchOptions,useRegex);
            int t = parentItem->results.size();
            //findCount+=t;
            if (t>0) {
                fileHitted++;
                pMainWindow->searchResultModel()->addResultToSearchResults(results,parentItem);
            }
        }
    } else if (ui->rbProject->isChecked()) {
        if (!pMainWindow->project())
            return;
        PSearchResults results = pMainWindow->searchResultModel()->addSearchResults(
                    keyword,
                    searchOptions,
                    useRegex,
                    SearchFileScope::wholeProject
                    );
        results->setFilters(ui->txtFilters->text());
        QByteArray projectEncoding = pMainWindow->project()->options().encoding;
        QProgressDialog progressDlg(
                    tr("Searching..."),
                    tr("Abort"),
                    0,
                    pMainWindow->project()->unitList().count(),
                    pMainWindow);

        progressDlg.setWindowModality(Qt::WindowModal);
        progressDlg.show();
        int i=0;
        foreach (PProjectUnit unit, pMainWindow->project()->unitList()) {
            i++;
            progressDlg.setValue(i);
            progressDlg.setLabelText(tr("Searching...")+"<br/>"+unit->fileName());
            QCoreApplication::processEvents();
            if (progressDlg.wasCanceled())
                break;
            QFileInfo info{unit->fileName()};
            if (!QDir::match(ui->txtFilters->text(), info.fileName())) {
                qDebug()<<info.fileName();
                continue;
            }
            Editor * e = pMainWindow->project()->unitEditor(unit);
            QString curFilename =  unit->fileName();
            if (e) {
                fileSearched++;
                PSearchResultTreeItem parentItem = batchFindInEditor(
                            e,
                            e->filename(),
                            keyword,searchOptions,useRegex);
                int t = parentItem->results.size();
                //findCount+=t;
                if (t>0) {
                    fileHitted++;
                    pMainWindow->searchResultModel()->addResultToSearchResults(results,parentItem);
                }
            } else if (fileExists(curFilename)) {
                QSynedit::QSynEdit editor;
                QByteArray encoding=unit->encoding();
                if (encoding==ENCODING_PROJECT)
                    encoding = projectEncoding;
                QByteArray realEncoding;
                if (searchOptions.testFlag(QSynedit::ssoWholeWord))
                    editor.setSyntaxer(SyntaxerManager::getSyntaxer(getFileType(curFilename)));
                try {
                    editor.loadFromFile(curFilename,encoding, realEncoding);
                } catch (QSynedit::BinaryFileError e) {
                    continue;
                } catch (FileError e) {
                    continue;
                }
                fileSearched++;
                PSearchResultTreeItem parentItem = batchFindInEditor(
                            &editor,
                            curFilename,
                            keyword,searchOptions,useRegex);
                int t = parentItem->results.size();
                //findCount+=t;
                if (t>0) {
                    fileHitted++;
                    pMainWindow->searchResultModel()->addResultToSearchResults(results,parentItem);
                }
            }
        }
    }
    pMainWindow->showSearchPanel(replace);

}

int SearchInFileDialog::execute(QSynedit::QSynEdit *editor, const QString &sSearch,
                                const QString &sReplace,
                                QSynedit::SearchOptions searchOptions,
                                bool useRegex,
                          QSynedit::SearchMatchedProc matchCallback,
                          QSynedit::SearchConfirmAroundProc confirmAroundCallback)
{
    if (editor==nullptr)
        return 0;

    QSynedit::PSearcher searchEngine;
    if (useRegex) {
        searchEngine = mRegexSearchEngine;
    } else {
        searchEngine = mBasicSearchEngine;
    }

    QSynedit::CharPos newScopeEnd;
    return editor->searchReplace(sSearch, sReplace,
                                 editor->fileBegin(),
                                 editor->fileEnd(),
                                 newScopeEnd,
                                 searchOptions,
                          searchEngine.get(), matchCallback, confirmAroundCallback);
}

std::shared_ptr<SearchResultTreeItem> SearchInFileDialog::batchFindInEditor(
        QSynedit::QSynEdit *e, const QString& filename, const QString &keyword,
        QSynedit::SearchOptions searchOptions, bool useRegex)
{
    //backup
    QSynedit::CharPos caretBackup = e->caretXY();
    QSynedit::CharPos blockBeginBackup = e->selBegin();
    QSynedit::CharPos blockEndBackup = e->selEnd();
    int topPosBackup = e->topPos();
    int leftPosBackup = e->leftPos();

    PSearchResultTreeItem parentItem = std::make_shared<SearchResultTreeItem>();
    parentItem->filename = filename;
    parentItem->parent = nullptr;
    execute(e,keyword,"",
            searchOptions,useRegex,
                    [e,&parentItem, filename](const QString&,
                    const QString&, const QSynedit::CharPos& foundPos, int wordLen){
        PSearchResultTreeItem item = std::make_shared<SearchResultTreeItem>();
        item->filename = filename;
        item->line = foundPos.line;
        item->start = foundPos.ch;
        item->len = wordLen;
        item->parent = parentItem.get();
        item->text = e->lineText(foundPos.line);
        item->text.replace('\t',' ');
        parentItem->results.append(item);
        return QSynedit::SearchAction::Skip;
    });

    // restore
    e->setCaretXY(caretBackup);
    e->setTopPos(topPosBackup);
    e->setLeftPos(leftPosBackup);
    e->setCaretAndSelection(
                caretBackup,
                blockBeginBackup,
                blockEndBackup
                );
    return parentItem;
}

void SearchInFileDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    ui->rbProject->setEnabled(!pMainWindow->rustProjectFolder().isEmpty() || pMainWindow->project()!=nullptr);
    if (ui->rbProject->isChecked() && !ui->rbProject->isEnabled())
        ui->rbCurrentFile->setChecked(true);
    if (pSettings->environment().language()=="zh_CN") {
        ui->txtRegExpHelp->setText(
                    QString("<html><head/><body><p><a href=\"%1\"><span style=\" text-decoration: underline; color:#0000ff;\">(?)</span></a></p></body></html>")
                    .arg("https://www.runoob.com/regexp/regexp-tutorial.html"));
    } else {
        ui->txtRegExpHelp->setText(
                    QString("<html><head/><body><p><a href=\"%1\"><span style=\" text-decoration: underline; color:#0000ff;\">(?)</span></a></p></body></html>")
                    .arg("https://docs.microsoft.com/en-us/dotnet/standard/base-types/regular-expression-language-quick-reference"));
    }
}

void SearchInFileDialog::on_btnReplace_clicked()
{
    doSearch(true);
}


void SearchInFileDialog::onSearchTypeChanged(bool checked)
{
    if (!checked)
        return;
//    ui->lblFilters->setVisible(checked);
    ui->txtFilters->setEnabled(ui->rbFolder->isChecked()
                               || ui->rbProject->isChecked());
//    ui->lblFolder->setVisible(checked);
    ui->txtFolder->setEnabled(ui->rbFolder->isChecked());
    ui->btnChangeFolder->setEnabled(ui->rbFolder->isChecked());
    ui->chkSearchSubFolders->setEnabled(ui->rbFolder->isChecked());
    if (ui->rbFolder->isChecked()) {
        if (!directoryExists(ui->txtFolder->text()))
            ui->txtFolder->setText(pSettings->environment().currentFolder());
    }
}


void SearchInFileDialog::on_btnChangeFolder_clicked()
{
    QString folder = QFileDialog::getExistingDirectory(this,tr("Choose Folder"),
                                                       ui->txtFolder->text());
    if (directoryExists(folder))
        ui->txtFolder->setText(folder);
}
