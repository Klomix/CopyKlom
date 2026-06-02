#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "infowindow/infowindow.h"
#include <QCloseEvent>
#include <QTextStream>
#include <QDebug>
#include <QTimer>
#include <QThread>
#include <QStorageInfo>
#include <QUuid>
#include <QStandardPaths>
#include <QFileDialog>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryFile>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , activeProcess(nullptr)
    , totalCalculatedSpace(0)
    , abortRequested(false)
    , isSystemBackupRunning(false)
{
    ui->setupUi(this);
    setFixedSize(this->size());

    if (ui->dateTimeEdit_cron) {
        ui->dateTimeEdit_cron->setDateTime(QDateTime::currentDateTime().addSecs(60));
    }
    ui->chb_dailyMode->setEnabled(false);
    ui->lbl_timeHint->setEnabled(false);
    ui->dateTimeEdit_cron->setEnabled(false);
    ui->btn_stopBackup->setEnabled(false);

    sizeWatcher = new QFutureWatcher<qint64>(this);
    connect(sizeWatcher, &QFutureWatcher<qint64>::finished, this, &MainWindow::onSizeCalculationFinished);


    backupModeGroup = new QButtonGroup(this);
    backupModeGroup->addButton(ui->radio_fullMode, 0);
    backupModeGroup->addButton(ui->radio_incrementalMode, 1);
    backupModeGroup->addButton(ui->radio_differentialMode, 2);
    connect(backupModeGroup, QOverload<int>::of(&QButtonGroup::idClicked),
            this, &MainWindow::on_backupModeChanged);

    connect(ui->btn_addSource, &QPushButton::clicked, this, &MainWindow::btn_addSource_clicked);
    connect(ui->btn_removeSource, &QPushButton::clicked, this, &MainWindow::btn_removeSource_clicked);
    connect(ui->btn_addDest, &QPushButton::clicked, this, &MainWindow::btn_addDest_clicked);
    connect(ui->btn_removeDest, &QPushButton::clicked, this, &MainWindow::btn_removeDest_clicked);
    connect(ui->btn_clear, &QPushButton::clicked, this, &MainWindow::btn_clear_clicked);
    connect(ui->btn_startBackup, &QPushButton::clicked, this, &MainWindow::btn_startBackup_clicked);
    connect(ui->btn_restoreBackup, &QPushButton::clicked, this, &MainWindow::btn_restoreBackup_clicked);
    connect(ui->btn_stopBackup, &QPushButton::clicked, this, &MainWindow::btn_stopBackup_clicked);
    connect(ui->btn_info, &QPushButton::clicked, this, &MainWindow::btn_info_clicked);
    connect(ui->btn_clearCron, &QPushButton::clicked, this, &MainWindow::btn_clearCron_clicked);
    connect(ui->btn_deleteSelectedCron, &QPushButton::clicked, this, &MainWindow::btn_deleteSelectedCron_clicked);
    connect(ui->btn_openCron, &QPushButton::clicked, this, &MainWindow::btn_openCron_clicked);
    connect(ui->chb_cron, &QCheckBox::toggled, this, &MainWindow::chb_cron_toggled);
    connect(ui->chb_dailyMode, &QCheckBox::toggled, this, &MainWindow::chb_dailyMode_toggled);
    connect(ui->chb_isFileMode, &QCheckBox::toggled, this, &MainWindow::chb_isFileMode_toggled);

    loadSettings();
    updateCronList();
    logMessage("Программа готова к работе.");
}

MainWindow::~MainWindow()
{
    if (activeProcess && activeProcess->state() == QProcess::Running) {
        activeProcess->kill();
        activeProcess->waitForFinished(1000);
    }
    delete ui;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    saveSettings();
    event->accept();
}

// ==================== ЛОГИРОВАНИЕ И СТАТУС ====================

void MainWindow::logMessage(const QString &text, bool isError)
{
    QString timeStr = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString color = isError ? "#e74c3c" : "#F1C40F";
    QString typeStr = isError ? "[Ошибка]" : "[Инфо]";
    QString htmlLog = QString("<font color='%1'>[%2] %3 %4</font>")
                          .arg(color, timeStr, typeStr, text.toHtmlEscaped());
    ui->textEdit_logConsole->append(htmlLog);

    QTextCursor cursor = ui->textEdit_logConsole->textCursor();
    cursor.movePosition(QTextCursor::End);
    ui->textEdit_logConsole->setTextCursor(cursor);
}

void MainWindow::updateStatusBar(const QString &status)
{
    ui->lbl_status->setText("Статус: " + status);
}

// ==================== ВСПОМОГАТЕЛЬНЫЕ МЕТОДЫ ====================

QStringList MainWindow::getSourceList() const
{
    QStringList sources;
    for (int i = 0; i < ui->list_sources->count(); ++i) {
        sources.append(ui->list_sources->item(i)->text());
    }
    return sources;
}

QStringList MainWindow::getDestList() const
{
    QStringList dests;
    for (int i = 0; i < ui->list_dests->count(); ++i) {
        dests.append(ui->list_dests->item(i)->text());
    }
    return dests;
}

// ==================== РЕЖИМ БЭКАПА ====================

void MainWindow::on_backupModeChanged(int id)
{
    bool isIncremental = (id == 1);
    bool isDifferential = (id == 2);
    bool isAdvanced = isIncremental || isDifferential;

    ui->chb_archiveMode->setEnabled(!isAdvanced);
    ui->chb_overwrite->setEnabled(!isAdvanced);
    ui->chb_updateOnly->setEnabled(!isAdvanced);
    ui->chb_preserve->setEnabled(!isAdvanced);
    ui->chb_systemBackup->setEnabled(!isAdvanced);
    ui->spin_keepIncrements->setEnabled(isAdvanced);

    if (isAdvanced) {
        logMessage(isDifferential ? "Выбран дифференциальный режим бэкапа" : "Выбран инкрементальный режим бэкапа");
    } else {
        logMessage("Выбран полный режим бэкапа");
    }
}

// ==================== РАСЧЕТ РАЗМЕРА ====================

qint64 MainWindow::getDirectorySize(const QString &path)
{
    qint64 size = 0;
    QDir dir(path);
    const QFileInfoList list = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);

    for (int i = 0; i < list.size(); ++i) {
        const QFileInfo &fileInfo = list.at(i);
        if (fileInfo.isSymLink()) {
            continue;
        }
        if (fileInfo.isDir()) {
            size += getDirectorySize(fileInfo.absoluteFilePath());
        } else {
            size += fileInfo.size();
        }
    }
    return size;
}

void MainWindow::calculateTotalSize()
{
    if (sizeWatcher->isRunning()) {
        sizeWatcher->waitForFinished();
    }

    QStringList paths = getSourceList();

    if (paths.isEmpty()) {
        totalCalculatedSpace = 0;
        return;
    }

    QFuture<qint64> future = QtConcurrent::run([paths]() {
        qint64 size = 0;
        for (int i = 0; i < paths.size(); ++i) {
            const QString &p = paths.at(i);
            QFileInfo fi(p);
            if (fi.isFile()) {
                size += fi.size();
            } else if (fi.isDir()) {
                size += getDirectorySize(p);
            }
        }
        return size;
    });
    sizeWatcher->setFuture(future);
}

void MainWindow::onSizeCalculationFinished()
{
    totalCalculatedSpace = sizeWatcher->result();
    double mb = totalCalculatedSpace / (1024.0 * 1024.0);
    double gb = mb / 1024.0;

    if (gb >= 1.0) {
        logMessage(QString("Общий объем данных для бэкапа: %1 ГБ").arg(gb, 0, 'f', 2));
    } else {
        logMessage(QString("Общий объем данных для бэкапа: %1 МБ").arg(mb, 0, 'f', 2));
    }
}

// ==================== ДОБАВЛЕНИЕ/УДАЛЕНИЕ ПУТЕЙ ====================

void MainWindow::chb_isFileMode_toggled(bool checked)
{
    logMessage(checked ? "Режим выбора файлов активирован" : "Режим выбора папок активирован");
}

void MainWindow::btn_addSource_clicked()
{
    QString path;
    if (ui->chb_isFileMode->isChecked()) {
        path = QFileDialog::getOpenFileName(this, "Выбрать файл для бэкапа", QDir::homePath());
    } else {
        path = QFileDialog::getExistingDirectory(this, "Выбрать папку для бэкапа", QDir::homePath());
    }

    if (!path.isEmpty()) {
        for (int i = 0; i < ui->list_sources->count(); ++i) {
            if (ui->list_sources->item(i)->text() == path) {
                logMessage("Этот путь уже добавлен в источники!", true);
                return;
            }
        }

        ui->list_sources->addItem(new QListWidgetItem(path));
        logMessage("Добавлен источник: " + path);
        calculateTotalSize();
    }
}

void MainWindow::btn_removeSource_clicked()
{
    QListWidgetItem *item = ui->list_sources->currentItem();
    if (item) {
        logMessage("Удален источник: " + item->text());
        delete item;
        calculateTotalSize();
    }
}

void MainWindow::btn_addDest_clicked()
{
    QString path = QFileDialog::getExistingDirectory(this, "Выбрать папку назначения", QDir::homePath());
    if (!path.isEmpty()) {
        for (int i = 0; i < ui->list_dests->count(); ++i) {
            if (ui->list_dests->item(i)->text() == path) {
                logMessage("Эта папка уже добавлена в назначения!", true);
                return;
            }
        }
        ui->list_dests->addItem(new QListWidgetItem(path));
        logMessage("Добавлено место назначения: " + path);
    }
}

void MainWindow::btn_removeDest_clicked()
{
    QListWidgetItem *item = ui->list_dests->currentItem();
    if (item) {
        logMessage("Удалено назначение: " + item->text());
        delete item;
    }
}

void MainWindow::btn_clear_clicked()
{
    ui->list_sources->clear();
    ui->list_dests->clear();
    totalCalculatedSpace = 0;
    logMessage("Списки путей сброшены.");
}

// ==================== УПРАВЛЕНИЕ CRON ====================

void MainWindow::updateCronList()
{
    ui->list_cronJobs->clear();
    QProcess p;
    p.start("crontab", QStringList() << "-l");
    p.waitForFinished();

    QString output = QString::fromUtf8(p.readAllStandardOutput());
    const QStringList lines = output.split('\n', Qt::SkipEmptyParts);

    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        if (line.contains("# CopyKlomJob_ID_")) {
            ui->list_cronJobs->addItem(line);
        }
    }
}

void MainWindow::btn_deleteSelectedCron_clicked()
{
    QListWidgetItem *item = ui->list_cronJobs->currentItem();
    if (!item) {
        QMessageBox::warning(this, "Внимание", "Пожалуйста, выберите задачу из списка для удаления.");
        return;
    }

    QString selectedLine = item->text();

    QProcess pRead;
    pRead.start("crontab", QStringList() << "-l");
    pRead.waitForFinished();
    QString currentCron = QString::fromUtf8(pRead.readAllStandardOutput());
    const QStringList lines = currentCron.split('\n', Qt::SkipEmptyParts);

    QStringList newLines;
    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        if (line.trimmed() != selectedLine.trimmed()) {
            newLines.append(line);
        }
    }

    QProcess pWrite;
    pWrite.start("crontab", QStringList() << "-");
    pWrite.waitForStarted();
    pWrite.write(newLines.join('\n').toUtf8() + "\n");
    pWrite.closeWriteChannel();
    pWrite.waitForFinished();

    logMessage("Выбранная задача успешно удалена из Cron.");
    updateCronList();
}

void MainWindow::btn_clearCron_clicked()
{
    QProcess pRead;
    pRead.start("crontab", QStringList() << "-l");
    pRead.waitForFinished();
    QString currentCron = QString::fromUtf8(pRead.readAllStandardOutput());
    const QStringList lines = currentCron.split('\n', Qt::SkipEmptyParts);

    QStringList newLines;
    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        if (!line.contains("CopyKlomJob_ID_")) {
            newLines.append(line);
        }
    }

    QProcess pWrite;
    pWrite.start("crontab", QStringList() << "-");
    pWrite.waitForStarted();
    pWrite.write(newLines.join('\n').toUtf8() + "\n");
    pWrite.closeWriteChannel();
    pWrite.waitForFinished();

    logMessage("Все автоматические задачи CopyKlom удалены из crontab.");
    updateCronList();

    ui->chb_cron->blockSignals(true);
    ui->chb_cron->setChecked(false);
    ui->chb_cron->blockSignals(false);
    ui->chb_dailyMode->setEnabled(false);
    ui->lbl_timeHint->setEnabled(false);
    ui->dateTimeEdit_cron->setEnabled(false);
}

void MainWindow::btn_openCron_clicked()
{
    const QStringList terminals = {"kitty", "konsole", "gnome-terminal", "xfce4-terminal", "xterm"};
    bool started = false;

    for (int i = 0; i < terminals.size(); ++i) {
        const QString &t = terminals.at(i);
        if (!QStandardPaths::findExecutable(t).isEmpty()) {
            QProcess *terminalProcess = new QProcess(this);
            QStringList args;

            if (t == "kitty") {
                args << "sh" << "-c" << "EDITOR=nano crontab -e; read";
            } else if (t == "gnome-terminal") {
                args << "--" << "sh" << "-c" << "EDITOR=nano crontab -e";
            } else {
                args << "-e" << "sh" << "-c" << "EDITOR=nano crontab -e";
            }

            terminalProcess->start(t, args);
            started = true;
            break;
        }
    }

    if (!started) {
        logMessage("Терминал не найден! Выполните 'crontab -e' вручную.", true);
    }
}

void MainWindow::chb_cron_toggled(bool checked)
{
    ui->chb_dailyMode->setEnabled(checked);
    ui->lbl_timeHint->setEnabled(checked);
    ui->dateTimeEdit_cron->setEnabled(checked);
}

void MainWindow::chb_dailyMode_toggled(bool checked)
{
    logMessage(checked ? "Планировщик: Ежедневно" : "Планировщик: Однократно");
}

// ==================== ОСТАНОВКА ПРОЦЕССА ====================

void MainWindow::btn_stopBackup_clicked()
{
    abortRequested = true;

    if (!activeProcess) {
        logMessage("Активный процесс не найден.", true);
        return;
    }

    if (activeProcess->state() != QProcess::Running) {
        logMessage("Нет выполняющегося процесса для остановки.", true);
        return;
    }

    logMessage("Остановка процесса. Пожалуйста, подождите...", true);
    updateStatusBar("Остановка...");
    ui->btn_stopBackup->setEnabled(false);

    if (isSystemBackupRunning) {
        qint64 pid = activeProcess->processId();

        if (pid > 0) {
            logMessage("Запрос прав root для остановки процесса...");

            QProcess *killProcess = new QProcess(this);

            QStringList args;
            args << "bash" << "-c"
                 << QString("RSYNC_PIDS=$(pgrep -P %1 rsync); "
                            "[ -n \"$RSYNC_PIDS\" ] && kill -TERM $RSYNC_PIDS 2>/dev/null; "
                            "sleep 2; "
                            "[ -n \"$RSYNC_PIDS\" ] && kill -KILL $RSYNC_PIDS 2>/dev/null; "
                            "kill -TERM %1 2>/dev/null; "
                            "sleep 1; "
                            "kill -KILL %1 2>/dev/null; "
                            "exit 0")
                        .arg(pid);

            killProcess->start("pkexec", args);

            if (!killProcess->waitForFinished(15000)) {
                logMessage("Таймаут ожидания. Принудительно завершаем процесс остановки.", true);
                killProcess->kill();
                killProcess->waitForFinished(1000);
            }

            delete killProcess;

            if (!activeProcess->waitForFinished(5000)) {
                logMessage("Основной процесс все еще работает после остановки.", true);
                activeProcess->kill();
                activeProcess->waitForFinished(3000);
            }
        } else {
            logMessage("Не удалось получить PID процесса.", true);
            activeProcess->terminate();
            if (!activeProcess->waitForFinished(5000)) {
                activeProcess->kill();
                activeProcess->waitForFinished(3000);
            }
        }
    } else {
        activeProcess->terminate();

        if (!activeProcess->waitForFinished(5000)) {
            logMessage("Процесс не завершился после SIGTERM, отправляем SIGKILL...", true);
            activeProcess->kill();
            activeProcess->waitForFinished(3000);
        }
    }

    if (activeProcess->state() == QProcess::NotRunning) {
        logMessage("Процесс успешно остановлен.");
    } else {
        logMessage("Не удалось полностью остановить процесс.", true);
    }

    updateStatusBar("Прервано");
    ui->btn_startBackup->setEnabled(true);
    ui->btn_restoreBackup->setEnabled(true);
}

// ==================== ПОИСК ПРЕДЫДУЩИХ БЭКАПОВ ====================

QString MainWindow::findLatestBackup(const QString &destDir, bool fullOnly)
{
    QDir dir(destDir);
    QStringList filters;
    filters << "backup_*_full" << "backup_*_incr" << "backup_*_diff";
    QStringList entries = dir.entryList(filters, QDir::Dirs, QDir::Name | QDir::Reversed);

    for (const QString &entry : entries) {
        if (fullOnly && !entry.endsWith("_full")) continue;
        QString path = dir.filePath(entry);
        if (QDir(path).exists(".")) {
            return path;
        }
    }
    return QString();
}

// ==================== ИНКРЕМЕНТАЛЬНЫЙ/ДИФФЕРЕНЦИАЛЬНЫЙ БЭКАП ====================

void MainWindow::performIncrementalBackup(const QStringList &sources, const QString &destDir, bool differential)
{
    QString rsync = QStandardPaths::findExecutable("rsync");
    if (rsync.isEmpty()) {
        logMessage("rsync не найден. Инкрементальный бэкап невозможен.", true);
        return;
    }

    QString prevBackup = differential ? findLatestBackup(destDir, true) : findLatestBackup(destDir, false);
    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
    QString typeSuffix = differential ? "diff" : "incr";
    QString backupDir = destDir + "/backup_" + timestamp + "_" + typeSuffix;

    if (!QDir().mkpath(backupDir)) {
        logMessage("Не удалось создать директорию бэкапа: " + backupDir, true);
        return;
    }

    QFile typeFile(backupDir + "/.copyklom_type");
    if (typeFile.open(QIODevice::WriteOnly)) {
        typeFile.write(typeSuffix.toUtf8());
        typeFile.close();
    }

    bool success = true;
    for (const QString &src : sources) {
        if (abortRequested) break;

        QFileInfo srcInfo(src);
        QString srcName = srcInfo.fileName();
        QString destPath = backupDir + "/" + srcName;
        QStringList args;
        args << "-aAXv" << "--delete";

        if (!prevBackup.isEmpty()) {
            QString linkDest = prevBackup + "/" + srcName;
            if (QDir(linkDest).exists()) {
                args << "--link-dest=" + linkDest;
            }
        }

        args << (src.endsWith('/') ? src : src + "/") << destPath + "/";

        QProcess rsyncProc;
        rsyncProc.start(rsync, args);
        rsyncProc.waitForFinished(-1);

        if (rsyncProc.exitCode() != 0) {
            logMessage(QString("Ошибка rsync для %1: %2").arg(srcName, rsyncProc.readAllStandardError()), true);
            success = false;
        } else {
            logMessage("Скопировано: " + srcName);
        }
    }

    int keep = ui->spin_keepIncrements->value();
    if (keep > 0 && success) {
        QDir dir(destDir);
        QStringList allBackups = dir.entryList(QStringList() << "backup_*_full" << "backup_*_incr" << "backup_*_diff", QDir::Dirs, QDir::Name);
        while (allBackups.size() > keep) {
            QString oldest = allBackups.takeFirst();
            QDir(dir.filePath(oldest)).removeRecursively();
            logMessage("Удален старый бэкап: " + oldest);
        }
    }

    if (success) {
        logMessage(QString("Инкрементальный бэкап завершен: %1").arg(backupDir));
    }
}

// ==================== СИСТЕМНЫЙ БЭКАП ====================

void MainWindow::performSystemBackup()
{
    QString dest = getDestList().first();
    QStorageInfo storage(dest);
    if (!storage.isValid() || !storage.isReady()) {
        logMessage("Ошибка: Выбранный диск назначения недоступен!", true);
        return;
    }

    qint64 availableBytes = storage.bytesAvailable();
    qint64 minRequired = 10LL * 1024 * 1024 * 1024;
    if (availableBytes < minRequired) {
        double availableGB = availableBytes / (1024.0 * 1024.0 * 1024.0);
        logMessage(QString("Недостаточно места для системного бэкапа! Доступно: %1 ГБ, требуется минимум 10 ГБ").arg(availableGB, 0, 'f', 2), true);
        return;
    }

    QString rsyncExec = QStandardPaths::findExecutable("rsync");
    QString pkexecExec = QStandardPaths::findExecutable("pkexec");

    if (rsyncExec.isEmpty() || pkexecExec.isEmpty()) {
        logMessage("Ошибка: В системе отсутствуют rsync или pkexec!", true);
        return;
    }

    logMessage("Запуск бэкапа всей ОС. Введите root-пароль...");
    updateStatusBar("Создание бэкапа ОС...");

    ui->btn_startBackup->setEnabled(false);
    ui->btn_restoreBackup->setEnabled(false);
    ui->btn_stopBackup->setEnabled(true);

    QString systemDestPath = dest + "/CopyKlom_SystemBackup";
    QDir().mkpath(systemDestPath);

    QStringList excludes;
    excludes << "/dev/*" << "/proc/*" << "/sys/*" << "/tmp/*" << "/run/*"
             << "/mnt/*" << "/media/*" << "/lost+found" << "/var/tmp/*"
             << "/var/run/*" << "/var/lock/*" << "/home/*/.gvfs"
             << "/var/cache/pacman/*" << "/var/lib/pacman/sync/*";
    excludes << systemDestPath + "/*";

    QStringList rsyncArgs;
    rsyncArgs << rsyncExec << "-aAXv" << "--delete";
    for (const QString &exclude : excludes) {
        rsyncArgs << "--exclude=" + exclude;
    }
    rsyncArgs << "/" << systemDestPath;

    if (activeProcess) activeProcess->deleteLater();
    activeProcess = new QProcess(this);
    isSystemBackupRunning = true;

    connect(activeProcess, &QProcess::readyReadStandardOutput, this, [this]() {
        if (abortRequested) return;
        QTextStream stream(activeProcess->readAllStandardOutput());
        while (!stream.atEnd()) {
            QString line = stream.readLine().trimmed();
            if (!line.isEmpty() && !ui->chb_silent->isChecked()) {
                logMessage("[ОС] " + line);
            }
        }
    });

    connect(activeProcess, &QProcess::readyReadStandardError, this, [this]() {
        if (abortRequested) return;
        QTextStream stream(activeProcess->readAllStandardError());
        while (!stream.atEnd()) {
            QString line = stream.readLine().trimmed();
            if (!line.isEmpty() && !line.contains("Operation not permitted")) {
                logMessage("[ОС] " + line);
            }
        }
    });

    connect(activeProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, systemDestPath](int exitCode, QProcess::ExitStatus exitStatus) {
                ui->btn_startBackup->setEnabled(true);
                ui->btn_restoreBackup->setEnabled(true);
                ui->btn_stopBackup->setEnabled(false);

                if (abortRequested || exitCode == 15 || exitCode == 143 || exitCode == 137 || exitStatus == QProcess::CrashExit) {
                    if (abortRequested) {
                        logMessage("Системный бэкап успешно остановлен пользователем.");
                    } else {
                        logMessage("Системный бэкап был прерван (сигнал завершения).");
                    }
                    updateStatusBar("Прервано");
                    isSystemBackupRunning = false;
                    return;
                }

                if (exitCode == 0 && exitStatus == QProcess::NormalExit) {
                    logMessage("Бэкап системы успешно завершен!");
                    updateStatusBar("Успешно");
                } else {
                    logMessage(QString("Ошибка при создании бэкапа системы. Код: %1").arg(exitCode), true);
                    updateStatusBar("Ошибка");
                }
                isSystemBackupRunning = false;
            });

    activeProcess->start(pkexecExec, rsyncArgs);
}

// ==================== ОБЫЧНЫЙ БЭКАП ====================

void MainWindow::performRegularBackup()
{
    QStringList sources = getSourceList();
    if (sources.isEmpty()) {
        logMessage("Ошибка: Не выбраны источники для бэкапа!", true);
        return;
    }

    if (totalCalculatedSpace == 0) {
        calculateTotalSize();
        QMessageBox::information(this, "Информация", "Идет расчет размера данных. Пожалуйста, подождите...");
        return;
    }

    QStringList destinations = getDestList();
    QStringList validDestinations;
    for (const QString &dest : destinations) {
        QStorageInfo storage(dest);
        if (!storage.isValid() || !storage.isReady()) {
            logMessage("Диск недоступен: " + dest, true);
            continue;
        }
        if (storage.bytesAvailable() >= totalCalculatedSpace) {
            validDestinations.append(dest);
        } else {
            double availableGB = storage.bytesAvailable() / (1024.0 * 1024.0 * 1024.0);
            double neededGB = totalCalculatedSpace / (1024.0 * 1024.0 * 1024.0);
            logMessage(QString("Недостаточно места на %1 (доступно: %2 ГБ, нужно: %3 ГБ)")
                           .arg(dest).arg(availableGB, 0, 'f', 2).arg(neededGB, 0, 'f', 2), true);
        }
    }

    if (validDestinations.isEmpty()) {
        logMessage("Критическая ошибка: Нет доступных дисков с нужным объемом места.", true);
        updateStatusBar("Ошибка");
        return;
    }

    logMessage(QString("Начинается бэкап на диски: %1").arg(validDestinations.join(", ")));
    updateStatusBar("Копирование...");
    ui->btn_startBackup->setEnabled(false);
    ui->btn_restoreBackup->setEnabled(false);
    ui->btn_stopBackup->setEnabled(true);

    struct Task {
        QString program;
        QStringList arguments;
        QString info;
    };
    QList<Task> tasks;

    QString cpExec = QStandardPaths::findExecutable("cp");
    QString tarExec = QStandardPaths::findExecutable("tar");
    if (cpExec.isEmpty()) cpExec = "/usr/bin/cp";
    if (tarExec.isEmpty()) tarExec = "/usr/bin/tar";
    bool isArchiveMode = ui->chb_archiveMode->isChecked();

    for (const QString &src : sources) {
        QFileInfo srcInfo(src);

        for (const QString &dest : validDestinations) {
            if (isArchiveMode) {
                QString archiveName = srcInfo.fileName() + "_backup.tar.gz";
                QStringList tarArgs;
                tarArgs << "-czvf" << QString("%1/%2").arg(dest, archiveName)
                        << "-C" << srcInfo.absolutePath() << srcInfo.fileName();
                tasks.append({tarExec, tarArgs, QString("Архивация %1 -> %2").arg(srcInfo.fileName(), dest)});
            } else {
                QStringList cpArgs;
                QString flags = "-rv";
                if (ui->chb_overwrite->isChecked()) flags += "f";
                if (ui->chb_updateOnly->isChecked()) flags += "u";
                if (ui->chb_preserve->isChecked()) flags += "p";
                cpArgs << flags << src << dest;
                tasks.append({cpExec, cpArgs, QString("Копирование %1 -> %2").arg(srcInfo.fileName(), dest)});
            }
        }
    }

    logMessage(QString("Всего задач в очереди: %1").arg(tasks.size()));

    auto runNextTask = new std::function<void()>();
    auto sharedTasks = std::make_shared<QList<Task>>(tasks);

    if (activeProcess) activeProcess->deleteLater();
    activeProcess = new QProcess(this);

    connect(activeProcess, &QProcess::readyReadStandardOutput, this, [this]() {
        if (abortRequested) return;
        QTextStream stream(activeProcess->readAllStandardOutput());
        while (!stream.atEnd()) {
            QString line = stream.readLine().trimmed();
            if (!line.isEmpty() && !ui->chb_silent->isChecked()) {
                logMessage(line);
            }
        }
    });

    connect(activeProcess, &QProcess::readyReadStandardError, this, [this]() {
        if (abortRequested) return;
        QTextStream stream(activeProcess->readAllStandardError());
        while (!stream.atEnd()) {
            QString line = stream.readLine().trimmed();
            if (!line.isEmpty()) {
                logMessage("[STDERR] " + line, true);
            }
        }
    });

    *runNextTask = [this, sharedTasks, runNextTask]() {
        if (abortRequested) {
            logMessage("Очередь задач прервана пользователем.", true);
            sharedTasks->clear();
            delete runNextTask;
            return;
        }

        if (sharedTasks->isEmpty()) {
            logMessage("Копирование завершено успешно!");
            updateStatusBar("Успешно");
            ui->btn_startBackup->setEnabled(true);
            ui->btn_restoreBackup->setEnabled(true);
            ui->btn_stopBackup->setEnabled(false);
            delete runNextTask;
            return;
        }

        Task t = sharedTasks->takeFirst();
        logMessage("Старт: " + t.info);

        disconnect(activeProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), nullptr, nullptr);
        connect(activeProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this, sharedTasks, runNextTask](int exitCode, QProcess::ExitStatus exitStatus) {
            if (abortRequested) {
                return;
            }
            if (exitCode != 0 || exitStatus != QProcess::NormalExit) {
                logMessage(QString("Ошибка при выполнении задачи (код: %1), продолжаем со следующей...").arg(exitCode), true);
            }
            (*runNextTask)();
        });

        activeProcess->start(t.program, t.arguments);
    };

    (*runNextTask)();
}

// ==================== ЗАПУСК БЭКАПА ====================

void MainWindow::btn_startBackup_clicked()
{
    if (getDestList().isEmpty()) {
        logMessage("Ошибка: Не выбрана папка назначения!", true);
        return;
    }

    abortRequested = false;
    isSystemBackupRunning = false;

    // Cron
    if (ui->chb_cron->isChecked()) {
        QProcess pRead;
        pRead.start("crontab", QStringList() << "-l");
        pRead.waitForFinished();
        QString currentCron = QString::fromUtf8(pRead.readAllStandardOutput());
        QStringList cronLines = currentCron.split('\n', Qt::SkipEmptyParts);

        QDateTime dt = ui->dateTimeEdit_cron->dateTime();
        QString minute = QString::number(dt.time().minute());
        QString hour = QString::number(dt.time().hour());
        QString day = ui->chb_dailyMode->isChecked() ? "*" : QString::number(dt.date().day());
        QString month = ui->chb_dailyMode->isChecked() ? "*" : QString::number(dt.date().month());
        QString cronTime = QString("%1 %2 %3 %4 *").arg(minute, hour, day, month);

        QString cpExec = QStandardPaths::findExecutable("cp");
        QString tarExec = QStandardPaths::findExecutable("tar");
        if (cpExec.isEmpty()) cpExec = "/usr/bin/cp";
        if (tarExec.isEmpty()) tarExec = "/usr/bin/tar";

        for (const QString &src : getSourceList()) {
            for (const QString &dest : getDestList()) {
                QString backupCmd;

                if (ui->chb_archiveMode->isChecked()) {
                    QString archiveName = QFileInfo(src).fileName() + "_backup.tar.gz";
                    backupCmd = QString("%1 -czvf '%2/%3' -C '%4' '%5'")
                                    .arg(tarExec, dest, archiveName, QFileInfo(src).absolutePath(), QFileInfo(src).fileName());
                } else {
                    QString flags = "-rv";
                    if (ui->chb_overwrite->isChecked()) flags += "f";
                    if (ui->chb_updateOnly->isChecked()) flags += "u";
                    if (ui->chb_preserve->isChecked()) flags += "p";

                    QString cleanSrc = src;
                    if (cleanSrc.endsWith("/")) cleanSrc.chop(1);
                    backupCmd = QString("%1 %2 '%3' '%4'").arg(cpExec, flags, cleanSrc, dest);
                }

                QString uniqueId = QUuid::createUuid().toString().remove("{").remove("}").left(8);
                QString cronJob = QString("%1 %2 # CopyKlomJob_ID_%3").arg(cronTime, backupCmd, uniqueId);
                cronLines.append(cronJob);
            }
        }

        QProcess pWrite;
        pWrite.start("crontab", QStringList() << "-");
        pWrite.waitForStarted();
        pWrite.write(cronLines.join('\n').toUtf8() + "\n");
        pWrite.closeWriteChannel();
        pWrite.waitForFinished();

        logMessage("Задачи успешно добавлены в crontab.");
        updateCronList();
        return;
    }

    // Системный бэкап
    if (ui->chb_systemBackup->isChecked()) {
        performSystemBackup();
        return;
    }

    // Инкрементальный или дифференциальный
    int mode = backupModeGroup->checkedId();
    if (mode == 1 || mode == 2) {
        QStringList sources = getSourceList();
        if (sources.isEmpty()) {
            logMessage("Ошибка: Не выбраны источники!", true);
            return;
        }
        QString dest = getDestList().first();
        QStorageInfo storage(dest);
        if (!storage.isValid() || !storage.isReady()) {
            logMessage("Диск назначения недоступен!", true);
            return;
        }

        ui->btn_startBackup->setEnabled(false);
        ui->btn_restoreBackup->setEnabled(false);
        ui->btn_stopBackup->setEnabled(true);
        updateStatusBar("Инкрементальный бэкап...");

        performIncrementalBackup(sources, dest, mode == 2);

        ui->btn_startBackup->setEnabled(true);
        ui->btn_restoreBackup->setEnabled(true);
        ui->btn_stopBackup->setEnabled(false);
        updateStatusBar("Завершено");
        return;
    }

    // Обычный бэкап
    performRegularBackup();
}

// ==================== ВОССТАНОВЛЕНИЕ ====================

void MainWindow::performRestore()
{
    logMessage("Начинается восстановление данных...");

    struct Task { QString program; QStringList arguments; QString info; };
    QList<Task> tasks;

    QString cpExec = QStandardPaths::findExecutable("cp");
    if (cpExec.isEmpty()) cpExec = "/usr/bin/cp";
    QString tarExec = QStandardPaths::findExecutable("tar");
    if (tarExec.isEmpty()) tarExec = "/usr/bin/tar";

    QStringList sources = getSourceList();
    QStringList dests = getDestList();

    for (const QString &source : sources) {
        QFileInfo sourceInfo(source);

        for (const QString &dest : dests) {
            if (ui->chb_archiveMode->isChecked()) {
                QDir sourceDir(source);
                const QStringList archives = sourceDir.entryList(QStringList() << "*.tar.gz", QDir::Files);

                if (archives.isEmpty()) {
                    logMessage("В папке " + source + " не найдено архивов .tar.gz", true);
                    continue;
                }

                for (const QString &archive : archives) {
                    QStringList tarArgs;
                    tarArgs << "-xzvf" << source + "/" + archive << "-C" << dest;
                    tasks.append({tarExec, tarArgs, QString("Распаковка %1 -> %2").arg(archive, dest)});
                }
            } else {
                QStringList cpArgs;
                cpArgs << "-rv" << source << dest;
                tasks.append({cpExec, cpArgs, QString("Восстановление %1 -> %2").arg(sourceInfo.fileName(), dest)});
            }
        }
    }

    if (tasks.isEmpty()) {
        logMessage("Нет данных для восстановления! Проверьте, что в папках источников есть файлы для восстановления.", true);
        updateStatusBar("Ошибка: нет данных");
        ui->btn_startBackup->setEnabled(true);
        ui->btn_restoreBackup->setEnabled(true);
        return;
    }

    updateStatusBar("Восстановление...");
    ui->btn_startBackup->setEnabled(false);
    ui->btn_restoreBackup->setEnabled(false);
    ui->btn_stopBackup->setEnabled(true);

    auto runNextTask = new std::function<void()>();
    auto sharedTasks = std::make_shared<QList<Task>>(tasks);

    if (activeProcess) activeProcess->deleteLater();
    activeProcess = new QProcess(this);

    connect(activeProcess, &QProcess::readyReadStandardOutput, this, [this]() {
        QTextStream stream(activeProcess->readAllStandardOutput());
        while (!stream.atEnd()) {
            QString line = stream.readLine().trimmed();
            if (!line.isEmpty() && !ui->chb_silent->isChecked()) {
                logMessage("[Восстановление] " + line);
            }
        }
    });

    *runNextTask = [this, sharedTasks, runNextTask]() {
        if (abortRequested) {
            sharedTasks->clear();
            delete runNextTask;
            return;
        }

        if (sharedTasks->isEmpty()) {
            logMessage("Восстановление данных успешно завершено!");
            updateStatusBar("Восстановление завершено");
            ui->btn_startBackup->setEnabled(true);
            ui->btn_restoreBackup->setEnabled(true);
            ui->btn_stopBackup->setEnabled(false);
            delete runNextTask;
            return;
        }

        Task t = sharedTasks->takeFirst();
        logMessage("Восстановление: " + t.info);

        disconnect(activeProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), nullptr, nullptr);
        connect(activeProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [sharedTasks, runNextTask](int exitCode, QProcess::ExitStatus) {
            if (exitCode != 0) {
                qDebug() << "Restore task failed with exit code:" << exitCode;
            }
            (*runNextTask)();
        });

        activeProcess->start(t.program, t.arguments);
    };

    (*runNextTask)();
}

void MainWindow::btn_restoreBackup_clicked()
{
    if (getSourceList().isEmpty()) {
        logMessage("Ошибка: Не выбраны источники для восстановления (откуда восстанавливать)!", true);
        return;
    }

    if (getDestList().isEmpty()) {
        logMessage("Ошибка: Не выбраны папки назначения для восстановления (куда восстанавливать)!", true);
        return;
    }

    abortRequested = false;

    if (ui->chb_systemBackup->isChecked()) {
        QString backupDir = getSourceList().first();
        QString targetRoot = getDestList().first();

        QString systemBackupPath = backupDir;
        QDir testDir(backupDir + "/CopyKlom_SystemBackup");
        if (testDir.exists()) {
            systemBackupPath = backupDir + "/CopyKlom_SystemBackup";
        } else if (backupDir.contains("CopyKlom_SystemBackup")) {
            systemBackupPath = backupDir;
        } else {
            logMessage("Ошибка: Системный бэкап не найден. Убедитесь, что вы выбрали правильную папку с бэкапом.", true);
            return;
        }

        if (!QDir(systemBackupPath).exists()) {
            logMessage("Ошибка: Системный бэкап не найден: " + systemBackupPath, true);
            return;
        }

        QString rsyncExec = QStandardPaths::findExecutable("rsync");
        QString pkexecExec = QStandardPaths::findExecutable("pkexec");

        if (rsyncExec.isEmpty() || pkexecExec.isEmpty()) {
            logMessage("Ошибка: В системе отсутствуют rsync или pkexec!", true);
            return;
        }

        logMessage("Восстановление системы. Требуются root-права...");
        updateStatusBar("Восстановление системы...");
        ui->btn_startBackup->setEnabled(false);
        ui->btn_restoreBackup->setEnabled(false);
        ui->btn_stopBackup->setEnabled(true);

        if (!targetRoot.endsWith("/")) targetRoot += "/";

        QStringList rsyncArgs;
        rsyncArgs << rsyncExec << "-aAXv" << "--delete" << systemBackupPath + "/" << targetRoot;

        if (activeProcess) activeProcess->deleteLater();
        activeProcess = new QProcess(this);
        isSystemBackupRunning = true;

        connect(activeProcess, &QProcess::readyReadStandardOutput, this, [this]() {
            QTextStream stream(activeProcess->readAllStandardOutput());
            while (!stream.atEnd()) {
                QString line = stream.readLine().trimmed();
                if (!line.isEmpty() && !ui->chb_silent->isChecked()) {
                    logMessage("[Восстановление ОС] " + line);
                }
            }
        });

        connect(activeProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
            ui->btn_startBackup->setEnabled(true);
            ui->btn_restoreBackup->setEnabled(true);
            ui->btn_stopBackup->setEnabled(false);

            if (abortRequested || exitCode == 15 || exitCode == 143 || exitCode == 137 || exitStatus == QProcess::CrashExit) {
                if (abortRequested) {
                    logMessage("Восстановление системы прервано пользователем.");
                } else {
                    logMessage("Восстановление системы было прервано (сигнал завершения).");
                }
                updateStatusBar("Прервано");
                isSystemBackupRunning = false;
                return;
            }

            if (exitCode == 0 && exitStatus == QProcess::NormalExit) {
                logMessage("Система успешно восстановлена!");
                updateStatusBar("Восстановление завершено");
            } else {
                logMessage("Сбой восстановления системы. Код ошибки: " + QString::number(exitCode), true);
                updateStatusBar("Ошибка восстановления");
            }
            isSystemBackupRunning = false;
        });

        activeProcess->start(pkexecExec, rsyncArgs);
        return;
    }

    performRestore();
}

// ==================== СОХРАНЕНИЕ/ЗАГРУЗКА НАСТРОЕК ====================

void MainWindow::saveSettings()
{
    QSettings settings("CopyKlom", "BackupUtility");

    QStringList sources = getSourceList();
    settings.setValue("sources", sources);

    QStringList dests = getDestList();
    settings.setValue("dests", dests);

    settings.setValue("archiveMode", ui->chb_archiveMode->isChecked());
    settings.setValue("isFileMode", ui->chb_isFileMode->isChecked());
    settings.setValue("overwrite", ui->chb_overwrite->isChecked());
    settings.setValue("updateOnly", ui->chb_updateOnly->isChecked());
    settings.setValue("preserve", ui->chb_preserve->isChecked());
    settings.setValue("silent", ui->chb_silent->isChecked());
    settings.setValue("systemBackup", ui->chb_systemBackup->isChecked());
    settings.setValue("backupMode", backupModeGroup->checkedId());
    settings.setValue("keepIncrements", ui->spin_keepIncrements->value());

    logMessage("Настройки сохранены.");
}

void MainWindow::loadSettings()
{
    QSettings settings("CopyKlom", "BackupUtility");

    const QStringList sources = settings.value("sources").toStringList();
    for (const QString &src : sources) {
        if (QFile::exists(src)) {
            ui->list_sources->addItem(src);
        }
    }

    const QStringList dests = settings.value("dests").toStringList();
    for (const QString &dest : dests) {
        if (QFile::exists(dest)) {
            ui->list_dests->addItem(dest);
        }
    }

    ui->chb_archiveMode->setChecked(settings.value("archiveMode", false).toBool());
    ui->chb_isFileMode->setChecked(settings.value("isFileMode", false).toBool());
    ui->chb_overwrite->setChecked(settings.value("overwrite", false).toBool());
    ui->chb_updateOnly->setChecked(settings.value("updateOnly", false).toBool());
    ui->chb_preserve->setChecked(settings.value("preserve", false).toBool());
    ui->chb_silent->setChecked(settings.value("silent", false).toBool());
    ui->chb_systemBackup->setChecked(settings.value("systemBackup", false).toBool());

    int backupMode = settings.value("backupMode", 0).toInt();
    if (backupModeGroup->button(backupMode)) {
        backupModeGroup->button(backupMode)->setChecked(true);
    }

    ui->spin_keepIncrements->setValue(settings.value("keepIncrements", 5).toInt());

    if (!sources.isEmpty()) {
        calculateTotalSize();
    }

    logMessage("Настройки загружены.");
}

void MainWindow::btn_info_clicked()
{
    InfoWindow *infoWindow = new InfoWindow(this);
    infoWindow->exec();
    delete infoWindow;
}