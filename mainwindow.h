#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QProcess>
#include <QFutureWatcher>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QFileDialog>
#include <QDateTime>
#include <QDir>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QSettings>
#include <QButtonGroup>
#include <QtConcurrent/QtConcurrentRun>
#include <QUuid>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void btn_addSource_clicked();
    void btn_removeSource_clicked();
    void btn_addDest_clicked();
    void btn_removeDest_clicked();
    void btn_clear_clicked();
    void btn_startBackup_clicked();
    void btn_restoreBackup_clicked();
    void btn_stopBackup_clicked();
    void btn_info_clicked();

    void btn_clearCron_clicked();
    void btn_deleteSelectedCron_clicked();
    void btn_openCron_clicked();
    void chb_cron_toggled(bool checked);
    void chb_dailyMode_toggled(bool checked);

    void onSizeCalculationFinished();
    void chb_isFileMode_toggled(bool checked);
    void on_backupModeChanged(int id);

private:
    Ui::MainWindow *ui;
    QProcess *activeProcess;
    QFutureWatcher<qint64> *sizeWatcher;
    qint64 totalCalculatedSpace;
    bool abortRequested;
    bool isSystemBackupRunning;
    QButtonGroup *backupModeGroup;

    void logMessage(const QString &text, bool isError = false);
    void updateCronList();
    static qint64 getDirectorySize(const QString &path);
    void saveSettings();
    void loadSettings();
    void performRestore();
    void updateStatusBar(const QString &status);
    void calculateTotalSize();

    QStringList getSourceList() const;
    QStringList getDestList() const;
    QString findLatestBackup(const QString &destDir, bool fullOnly = false);
    void performIncrementalBackup(const QStringList &sources, const QString &destDir, bool differential);
    void performRegularBackup();
    void performSystemBackup();
};

#endif // MAINWINDOW_H