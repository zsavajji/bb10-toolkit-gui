#include "hubwindow.h"

#include "blendtab.h"
#include "mainwindow.h" // bbinstaller
#include "patcheditor.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QVBoxLayout>
#include <utility>

static QString batchResult(int code)
{
    switch (code) {
    case 0:
        return HubWindow::tr("Build finished.");
    case 1:
        return HubWindow::tr("Build failed: input file missing.");
    case 2:
        return HubWindow::tr("Build failed: OS bundle not found, or compaction failed.");
    case 3:
        return HubWindow::tr("Build failed: not enough disk space (bb10mt needs 4× the autoloader's size).");
    case 4:
        return HubWindow::tr("Build failed: nothing to pack.");
    case 5:
        return HubWindow::tr("Build failed: rebuilding an autoloader failed.");
    case 255:
    case -1:
        return HubWindow::tr("Build failed: UFS or LST file not found, or more than one. "
                             "Use an empty output folder: leftovers from another build cause this.");
    default:
        return HubWindow::tr("Build failed: bb10mt exited with code %1.").arg(code);
    }
}

// A line edit followed by a Browse… button
static QLayout *browseRow(QLineEdit *edit, QObject *context, const std::function<void()> &onBrowse)
{
    auto *row = new QHBoxLayout;
    auto *b = new QPushButton(HubWindow::tr("Browse…"));
    QObject::connect(b, &QPushButton::clicked, context, onBrowse);
    row->addWidget(edit);
    row->addWidget(b);
    return row;
}

static bool confirmFlash(QWidget *parent, const QString &what, const QString &tool)
{
    return QMessageBox::warning(parent, HubWindow::tr("Flash"),
                                HubWindow::tr("This replaces the phone's %1. Keep it plugged in until %2 finishes. "
                                              "Continue?")
                                    .arg(what, tool),
                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
           == QMessageBox::Yes;
}

HubWindow::HubWindow()
{
    setWindowTitle(QApplication::applicationName());
    QSettings settings;

    m_editor = new PatchEditor;
    auto *tabs = new QTabWidget;
    tabs->addTab(m_editor, tr("Patches"));
    tabs->addTab(buildTab(), tr("Build"));
    tabs->addTab(flashTab(), tr("Flash"));
    tabs->addTab(new MainWindow, tr("Install apps"));
    m_blend = new BlendTab(m_runner, [this](const QString &text) { log(text); });
    tabs->addTab(m_blend, tr("Blend"));
    tabs->addTab(consoleTab(), tr("Console"));

    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(20000);
    m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_cancel = new QPushButton(tr("Cancel"));
    m_cancel->setEnabled(false);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        if (m_runner.isRunning() && confirmStop())
            m_runner.kill();
    });
    auto *clear = new QPushButton(tr("Clear"));
    connect(clear, &QPushButton::clicked, m_log, &QPlainTextEdit::clear);
    auto *saveLog = new QPushButton(tr("Save log…"));
    connect(saveLog, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save log"),
                                                          QDir::home().filePath(QStringLiteral("bb10mt-log.txt")),
                                                          tr("Text files (*.txt);;All files (*)"));
        if (path.isEmpty())
            return;
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(m_log->toPlainText().toUtf8()) < 0 || !f.commit())
            QMessageBox::warning(this, tr("Save log"),
                                 tr("Cannot save %1:\n%2").arg(QDir::toNativeSeparators(path), f.errorString()));
    });
    auto *logButtons = new QHBoxLayout;
    logButtons->addWidget(m_cancel);
    logButtons->addWidget(clear);
    logButtons->addWidget(saveLog);
    logButtons->addStretch();
    auto *logPane = new QWidget;
    auto *logLayout = new QVBoxLayout(logPane);
    logLayout->setContentsMargins(0, 0, 0, 0);
    logLayout->addWidget(m_log);
    logLayout->addLayout(logButtons);

    m_splitter = new QSplitter(Qt::Vertical);
    m_splitter->addWidget(tabs);
    m_splitter->addWidget(logPane);
    m_splitter->setSizes({520, 220});
    setCentralWidget(m_splitter);

    QMenu *file = menuBar()->addMenu(tr("&File"));
    auto action = [this](QMenu *menu, const QString &text, const QKeySequence &key, auto slot) {
        QAction *a = menu->addAction(text);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
    };
    action(file, tr("&New"), QKeySequence::New, [this] { m_editor->newFile(); });
    action(file, tr("&Open…"), QKeySequence::Open, [this] { m_editor->openDialog(); });
    action(file, tr("&Save"), QKeySequence::Save, [this] { m_editor->save(); });
    action(file, tr("Save &As…"), QKeySequence::SaveAs, [this] { m_editor->saveAs(); });
    file->addSeparator();
    action(file, tr("Se&ttings…"), QKeySequence::Preferences, [this] { settingsDialog(); });
    file->addSeparator();
    action(file, tr("&Quit"), QKeySequence::Quit, [this] { close(); });
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    action(help, tr("&About"), QKeySequence(), [this] {
        QMessageBox::about(this, tr("About %1").arg(QApplication::applicationName()),
                           tr("<h3>%1 %2</h3>"
                              "<p>A desktop hub for bb10mt and bbinstaller.</p>"
                              "<p>License: GPL-3.0.</p>"
                              "<p>Credits: bb10mt by bb10root; bbinstaller (protocol from Sachesi).</p>")
                               .arg(QApplication::applicationName(), QApplication::applicationVersion()));
    });

    m_bb10mtLabel = new QLabel;
    statusBar()->addPermanentWidget(m_bb10mtLabel, 1);
    updateBb10mtLabel();

    connect(&m_runner, &Runner::line, this, [this](const QString &text, bool replaceLast) {
        if (!replaceLast) {
            m_log->appendPlainText(text);
            return;
        }
        QTextCursor c(m_log->document()->lastBlock());
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        c.insertText(text);
    });
    connect(&m_runner, &Runner::started, this,
            [this](const QString &commandLine) {
                log(QStringLiteral("> ") + commandLine);
                setBusy(true); // here, so it also covers what the Blend tab runs
            });
    connect(&m_runner, &Runner::finished, this, [this](int code, bool crashed) {
        log(crashed ? tr("Stopped, crashed or failed to start.") : tr("Exited with code %1.").arg(code));
        setBusy(false);
        if (auto after = std::exchange(m_after, nullptr))
            after(code, crashed);
    });

    const QString patchFile = settings.value(QStringLiteral("patchFile")).toString();
    if (!patchFile.isEmpty() && QFileInfo::exists(patchFile))
        m_editor->open(patchFile);
    if (!restoreGeometry(settings.value(QStringLiteral("geometry")).toByteArray()))
        resize(1000, 760);
    m_splitter->restoreState(settings.value(QStringLiteral("splitter")).toByteArray());
}

QWidget *HubWindow::buildTab()
{
    QSettings settings;
    auto *w = new QWidget;
    auto *form = new QFormLayout(w);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_autoloader = new QLineEdit(settings.value(QStringLiteral("autoloader")).toString());
    form->addRow(tr("Autoloader (.exe):"), browseRow(m_autoloader, this, [this] {
                     const QString path = QFileDialog::getOpenFileName(this, tr("Autoloader to patch"),
                                                                       m_autoloader->text(),
                                                                       tr("Autoloaders (*.exe);;All files (*)"));
                     if (!path.isEmpty())
                         m_autoloader->setText(QDir::toNativeSeparators(path));
                 }));

    m_patchPath = new QLineEdit;
    m_patchPath->setReadOnly(true);
    m_patchPath->setPlaceholderText(tr("Untitled: you'll be asked where to save it"));
    auto syncPatchPath = [this] {
        const QString path = m_editor->filePath();
        m_patchPath->setText(path.isEmpty() ? QString()
                                            : QDir::toNativeSeparators(path)
                                                  + (m_editor->isDirty() ? QStringLiteral(" *") : QString()));
    };
    connect(m_editor, &PatchEditor::changed, this, syncPatchPath);
    syncPatchPath();
    auto *patchRow = new QHBoxLayout;
    patchRow->addWidget(m_patchPath);
    patchRow->addWidget(new QLabel(tr("edit it in the Patches tab")));
    form->addRow(tr("patch.txt:"), patchRow);

    m_outDir = new QLineEdit(settings.value(QStringLiteral("outputFolder")).toString());
    m_outDir->setPlaceholderText(tr("<autoloader folder>/<autoloader name>_patched"));
    form->addRow(tr("Output folder:"), browseRow(m_outDir, this, [this] {
                     const QString path = QFileDialog::getExistingDirectory(this, tr("Output folder"), m_outDir->text());
                     if (!path.isEmpty())
                         m_outDir->setText(QDir::toNativeSeparators(path));
                 }));

    m_compact = new QCheckBox(tr("Compact image"));
    form->addRow(QString(), m_compact);
    form->addRow(QString(), startButton(tr("Build"), [this] { build(); }));
    return w;
}

QWidget *HubWindow::flashTab()
{
    auto *w = new QWidget;
    auto *layout = new QVBoxLayout(w);
    auto *buttons = new QHBoxLayout;
#ifdef Q_OS_WIN
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    auto picker = [this, form](const QString &label) {
        auto *edit = new QLineEdit;
        form->addRow(label, browseRow(edit, this, [this, edit, label] {
                         const QString path = QFileDialog::getOpenFileName(this, label, edit->text(),
                                                                           tr("Autoloaders (*.exe);;All files (*)"));
                         if (!path.isEmpty())
                             edit->setText(QDir::toNativeSeparators(path));
                     }));
        return edit;
    };
    m_osLoader = picker(tr("OS autoloader:"));
    m_radioLoader = picker(tr("Radio autoloader:"));
    layout->addLayout(form);

    auto flash = [this](QLineEdit *edit, const QString &what, bool os) {
        const QString exe = edit->text().trimmed();
        if (!QFileInfo(exe).isFile()) {
            QMessageBox::warning(this, tr("Flash"), tr("Choose the %1 autoloader first.").arg(what));
            return;
        }
        if (!confirmFlash(this, what, tr("the autoloader")))
            return;
        run(exe, {}, QFileInfo(exe).absolutePath(), true, [this, os](int, bool crashed) {
            if (os && !crashed)
                log(tr("The OS autoloader has finished. With autoroot v4 the error it shows at its end is "
                       "expected. Flash the radio autoloader next."));
        });
    };
    buttons->addWidget(startButton(tr("Flash OS"), [this, flash] { flash(m_osLoader, tr("OS"), true); }));
    buttons->addWidget(startButton(tr("Flash radio"), [this, flash] { flash(m_radioLoader, tr("radio"), false); }));
#else
    m_flashList = new QListWidget;
    auto *add = new QPushButton(tr("Add…"));
    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Files to flash"), QString(),
                                                                tr("Bundles (*.signed *.unsigned *.exe);;All files (*)"));
        for (const QString &f : files)
            m_flashList->addItem(QDir::toNativeSeparators(f));
    });
    auto *remove = new QPushButton(tr("Remove"));
    connect(remove, &QPushButton::clicked, this, [this] { delete m_flashList->currentItem(); });
    auto *listButtons = new QVBoxLayout;
    listButtons->addWidget(add);
    listButtons->addWidget(remove);
    listButtons->addStretch();
    auto *listRow = new QHBoxLayout;
    listRow->addWidget(m_flashList);
    listRow->addLayout(listButtons);
    layout->addLayout(listRow);
    auto *note = new QLabel(tr("Which files bb10mt flash expects (the OS .unsigned and radio .signed bundles, "
                               "or the _os.exe) still needs confirming on a device."));
    note->setWordWrap(true);
    layout->addWidget(note);

    buttons->addWidget(startButton(tr("Flash"), [this] {
        QStringList files;
        for (int i = 0; i < m_flashList->count(); ++i)
            files << m_flashList->item(i)->text();
        if (files.isEmpty()) {
            QMessageBox::warning(this, tr("Flash"), tr("Add the files to flash first."));
            return;
        }
        for (const QString &f : std::as_const(files)) {
            if (f.contains(u',')) {
                QMessageBox::warning(this, tr("Flash"),
                                     tr("bb10mt takes the files as a comma-separated list, so a path can't "
                                        "contain a comma:\n%1")
                                         .arg(f));
                return;
            }
        }
        if (confirmFlash(this, tr("OS/radio"), QStringLiteral("bb10mt")))
            runBb10mt({QStringLiteral("flash"), QStringLiteral("-i"), files.join(u',')}, QDir::homePath());
    }));
#endif
    buttons->addWidget(startButton(tr("Device info"), [this] { runBb10mt({QStringLiteral("info")}, QDir::homePath()); }));
    buttons->addStretch();
    layout->addLayout(buttons);
#ifdef Q_OS_WIN
    layout->addStretch();
#endif
    return w;
}

QWidget *HubWindow::consoleTab()
{
    auto *w = new QWidget;
    auto *layout = new QVBoxLayout(w);
    m_consoleArgs = new QLineEdit;
    m_consoleArgs->setPlaceholderText(tr("e.g. split -i Z30.exe -o out"));
    QPushButton *run = startButton(tr("Run"), [this] {
        const QStringList args = QProcess::splitCommand(m_consoleArgs->text());
        if (!args.isEmpty())
            runBb10mt(args, QDir::homePath());
    });
    connect(m_consoleArgs, &QLineEdit::returnPressed, run, &QPushButton::click);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("bb10mt")));
    row->addWidget(m_consoleArgs);
    row->addWidget(run);
    row->addWidget(startButton(tr("Help"), [this] {
        runBb10mt({QStringLiteral("--help-complete")}, QDir::homePath());
    }));
    layout->addLayout(row);
    layout->addWidget(new QLabel(tr("Runs in your home folder: relative paths start there.")));
    layout->addStretch();
    return w;
}

QPushButton *HubWindow::startButton(const QString &text, const std::function<void()> &onClick)
{
    auto *b = new QPushButton(text);
    connect(b, &QPushButton::clicked, this, onClick);
    m_startButtons << b;
    return b;
}

void HubWindow::run(const QString &program, const QStringList &args, const QString &workDir, bool ownConsole,
                    std::function<void(int, bool)> after)
{
    if (m_runner.isRunning())
        return; // the start buttons are disabled meanwhile
    m_after = std::move(after);
    if (!m_runner.start(program, args, workDir, ownConsole))
        m_after = nullptr;
}

void HubWindow::runBb10mt(const QStringList &args, const QString &workDir, std::function<void(int, bool)> after)
{
    updateBb10mtLabel();
    const QString exe = Runner::tool(QStringLiteral("bb10mt"));
    if (exe.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("bb10mt"), tr("bb10mt not found: set it in File → Settings."));
        return;
    }
    run(exe, args, workDir, false, std::move(after));
}

void HubWindow::build()
{
    const QString loader = m_autoloader->text().trimmed();
    if (!QFileInfo(loader).isFile()) {
        QMessageBox::warning(this, tr("Build"), tr("Choose the autoloader (.exe) to patch first."));
        return;
    }
    // bb10mt reads the file from disk, so what the editor shows must be saved first
    if (m_editor->isDirty() && !m_editor->filePath().isEmpty()
        && QMessageBox::question(this, tr("Build"), tr("Save the changes to the patch file and build?"),
                                 QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Save)
               != QMessageBox::Save)
        return;
    if ((m_editor->isDirty() || m_editor->filePath().isEmpty()) && !m_editor->save())
        return;
    const QStringList problems = m_editor->problems();
    if (!problems.isEmpty()) {
        QMessageBox::warning(this, tr("Build"),
                             tr("Fix these lines in the Patches tab first:\n\n%1").arg(problems.join(u'\n')));
        return;
    }

    QString out = m_outDir->text().trimmed();
    if (out.isEmpty()) {
        const QFileInfo fi(loader);
        out = QDir::toNativeSeparators(fi.absolutePath() + u'/' + fi.completeBaseName() + QStringLiteral("_patched"));
    }
    QStringList args{QStringLiteral("batch"), QStringLiteral("-i"), loader,
                     QStringLiteral("-s"), QDir::toNativeSeparators(m_editor->filePath()),
                     QStringLiteral("-o"), out};
    if (m_compact->isChecked())
        args << QStringLiteral("-c");
    // cwd = patch.txt's folder, so relative push sources resolve
    runBb10mt(args, QFileInfo(m_editor->filePath()).absolutePath(), [this, out](int code, bool crashed) {
        if (crashed)
            return;
        log(batchResult(code));
        if (code == 0)
            builtInto(out);
    });
}

void HubWindow::builtInto(const QString &outDir)
{
    const QDir dir(outDir);
    const QStringList os = dir.entryList({QStringLiteral("*_os.exe")}, QDir::Files);
    const QStringList radio = dir.entryList({QStringLiteral("*_radio.exe")}, QDir::Files);
    const QStringList built = os + radio;
    log(tr("Built autoloaders: %1").arg(built.isEmpty() ? tr("none found") : built.join(QStringLiteral(", "))));
#ifdef Q_OS_WIN
    if (!os.isEmpty())
        m_osLoader->setText(QDir::toNativeSeparators(dir.filePath(os.first())));
    if (!radio.isEmpty())
        m_radioLoader->setText(QDir::toNativeSeparators(dir.filePath(radio.first())));
#else
    m_flashList->clear();
    const auto bundles = dir.entryInfoList({QStringLiteral("*.unsigned"), QStringLiteral("*.signed")}, QDir::Files,
                                           QDir::Name);
    for (const QFileInfo &fi : bundles) {
        if (fi.suffix() == QLatin1String("unsigned") || fi.size() < 100 * 1024 * 1024)
            m_flashList->addItem(QDir::toNativeSeparators(fi.absoluteFilePath()));
    }
    log(m_flashList->count() ? tr("The Flash tab now lists %1 bundle(s) from the output folder.").arg(m_flashList->count())
                             : tr("No .unsigned/.signed bundles in the output folder: add the files to flash by hand."));
#endif
}

void HubWindow::log(const QString &text)
{
    m_log->appendPlainText(text);
}

void HubWindow::setBusy(bool busy)
{
    for (QAbstractButton *b : std::as_const(m_startButtons))
        b->setEnabled(!busy);
    m_cancel->setEnabled(busy);
}

bool HubWindow::confirmStop()
{
    return QMessageBox::warning(this, tr("Stop"),
                                tr("Stopping bb10mt or an autoloader while it writes to the phone can leave it "
                                   "unbootable. Stop anyway?"),
                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
           == QMessageBox::Yes;
}

void HubWindow::settingsDialog()
{
    QDialog d(this);
    d.setWindowTitle(tr("Settings"));
    auto *layout = new QVBoxLayout(&d);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    layout->addLayout(form);
    QSettings settings;
    QStringList tools{QStringLiteral("bb10mt"), QStringLiteral("bb-link"), QStringLiteral("bb-blend")};
#ifdef Q_OS_MACOS
    tools.insert(2, QStringLiteral("bb-tunnel"));
#endif
    QList<QLineEdit *> edits;
    for (const QString &name : std::as_const(tools)) {
        auto *edit = new QLineEdit(QDir::toNativeSeparators(settings.value(QStringLiteral("toolPath/") + name).toString()));
        const QString found = Runner::tool(name, false);
        edit->setPlaceholderText(found.isEmpty() ? tr("not found") : QDir::toNativeSeparators(found));
        edit->setMinimumWidth(360);
        QLayout *row = browseRow(edit, &d, [&d, edit, name] {
            const QString path = QFileDialog::getOpenFileName(&d, tr("Choose the %1 executable").arg(name), edit->text());
            if (!path.isEmpty())
                edit->setText(QDir::toNativeSeparators(path));
        });
        auto *clear = new QPushButton(tr("Clear"));
        connect(clear, &QPushButton::clicked, edit, &QLineEdit::clear);
        row->addWidget(clear);
        form->addRow(name + u':', row);
        edits << edit;
    }
    layout->addWidget(new QLabel(tr("Empty: found next to this app, else on the PATH.")));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    layout->addWidget(buttons);
    if (d.exec() != QDialog::Accepted)
        return;
    for (qsizetype i = 0; i < tools.size(); ++i) {
        const QString key = QStringLiteral("toolPath/") + tools[i];
        const QString path = edits[i]->text().trimmed();
        if (path.isEmpty())
            settings.remove(key);
        else
            settings.setValue(key, QDir::fromNativeSeparators(path));
    }
    updateBb10mtLabel();
    m_blend->refresh();
}

void HubWindow::updateBb10mtLabel()
{
    const QString exe = Runner::tool(QStringLiteral("bb10mt"));
    m_bb10mtLabel->setText(exe.isEmpty() ? tr("bb10mt not found: set it in File → Settings")
                                         : tr("bb10mt: %1").arg(QDir::toNativeSeparators(exe)));
}

void HubWindow::closeEvent(QCloseEvent *e)
{
    if (!m_editor->maybeSave() || (m_runner.isRunning() && !confirmStop())
        || (m_blend->isBusy()
            && QMessageBox::question(this, tr("Quit"),
                                     tr("A scan or pairing is still running in the Blend tab. Quitting stops it "
                                        "midway. Quit anyway?"),
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                   != QMessageBox::Yes)) {
        e->ignore();
        return;
    }
    m_runner.kill();
    QSettings settings;
    settings.setValue(QStringLiteral("autoloader"), m_autoloader->text());
    settings.setValue(QStringLiteral("outputFolder"), m_outDir->text());
    settings.setValue(QStringLiteral("patchFile"), m_editor->filePath());
    settings.setValue(QStringLiteral("geometry"), saveGeometry());
    settings.setValue(QStringLiteral("splitter"), m_splitter->saveState());
    e->accept();
}
