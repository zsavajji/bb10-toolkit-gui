#pragma once

#include "runner.h"

#include <QMainWindow>
#include <functional>

class BlendTab;
class PatchEditor;
class QAbstractButton;
class QAction;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QToolButton;

class HubWindow : public QMainWindow {
    Q_OBJECT
public:
    HubWindow();

protected:
    void closeEvent(QCloseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;

private:
    QWidget *startTab(const std::function<void(int)> &showPage);
    QWidget *buildTab();
    QWidget *flashTab();
    QWidget *consoleTab();
    QPushButton *startButton(const QString &text, const std::function<void()> &onClick);

    void run(const QString &program, const QStringList &args, const QString &workDir, bool ownConsole = false,
             std::function<void(int, bool)> after = {});
    void runBb10mt(const QStringList &args, const QString &workDir, std::function<void(int, bool)> after = {});
    void build();
    void builtInto(const QString &outDir, const QString &name);
#ifndef Q_OS_WIN
    void flash();
#endif
    void log(const QString &text);
    void setBusy(bool busy);
    bool confirmStop();
    void settingsDialog();
    void updateBb10mtLabel();

    Runner m_runner;
    std::function<void(int, bool)> m_after;
    QList<QAbstractButton *> m_startButtons; // disabled while a process runs

    PatchEditor *m_editor;
    BlendTab *m_blend = nullptr;
    QStackedWidget *m_pages;
    QSplitter *m_splitter;
    QPlainTextEdit *m_log;
    QAction *m_logAction;
    QAction *m_cancel; // in the log's toolbar, visible while a process runs
    QLabel *m_bb10mtLabel;

    QLineEdit *m_autoloader;
    QLineEdit *m_patchPath;
    QLineEdit *m_outDir;
    QCheckBox *m_compact;
    QLineEdit *m_osLoader;
    QLineEdit *m_radioLoader;
    QLineEdit *m_consoleArgs;
};
