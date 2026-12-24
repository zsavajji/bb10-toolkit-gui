#include "hubwindow.h"

#include "blendtab.h"
#include "devicepanel.h"
#include "card.h"
#include "installtab.h"
#include "patcheditor.h"
#ifdef Q_OS_MACOS
#include "macwindow.h"
#endif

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
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>
#include <utility>

static QString batchResult(int code)
{
    switch (code) {
    case 0:
        return HubWindow::tr("Build finished.");
    case 1:
        return HubWindow::tr("Build failed: the input file is missing, or has no radio in it (an _os.exe is "
                             "already split: flash it as it is).");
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

namespace {
// The sidebar's rows: icon and label, the selection a rounded inset pill as in macOS source lists
class SidebarDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return {QStyledItemDelegate::sizeHint(option, index).width(), 28};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const bool selected = opt.state & QStyle::State_Selected;
        const auto group = opt.state & QStyle::State_Active ? QPalette::Active : QPalette::Inactive;
        const QRect pill = opt.rect.adjusted(10, 1, -10, -1);
        if (selected) {
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(Qt::NoPen);
            p->setBrush(opt.palette.brush(group, QPalette::Highlight));
            p->drawRoundedRect(pill, 6, 6);
            p->restore();
        }
        const QRect content = pill.adjusted(8, 0, -8, 0);
        const QSize icon = opt.decorationSize;
        opt.icon.paint(p, QRect(QPoint(content.left(), content.center().y() - icon.height() / 2), icon),
                       Qt::AlignCenter, selected ? QIcon::Selected : QIcon::Normal);
        p->setPen(opt.palette.color(group, selected ? QPalette::HighlightedText : QPalette::Text));
        p->drawText(content.adjusted(icon.width() + 8, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, opt.text);
    }
};
}

// A footnote below a card
static QLabel *note(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

// The Blend page is hidden for now: set to true to bring it and its tool settings back
// (and BLEND in .github/workflows/build.yml, so the packages carry bb-fuse's tools again).
constexpr bool kShowBlend = false;

// The sidebar's rows, in addPage() order, for the Start page's buttons
enum { StartPage, PatchesPage, BuildPage, FlashPage };

static bool confirmFlash(QWidget *parent, const QStringList &files, const QString &tool)
{
    return QMessageBox::warning(parent, HubWindow::tr("Flash"),
                                HubWindow::tr("This replaces the phone's software with:\n\n%1\n\nKeep the phone "
                                              "plugged in until %2 finishes. Continue?")
                                    .arg(files.join(u'\n'), tool),
                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
           == QMessageBox::Yes;
}

HubWindow::HubWindow()
{
    QSettings settings;
#ifdef Q_OS_MACOS
    // The content reaches under the title bar, the traffic lights sit over the translucent sidebar.
    // Not for offscreen renders, which have no NSWindow.
    const bool cocoa = QGuiApplication::platformName() == QLatin1String("cocoa");
    if (cocoa) {
        setWindowFlag(Qt::ExpandedClientAreaHint);
        setWindowFlag(Qt::NoTitleBarBackgroundHint);
        setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
        setAttribute(Qt::WA_TranslucentBackground);
    }
#endif
    m_logAction = new QAction(QIcon::fromTheme(QIcon::ThemeIcon::FormatJustifyLeft), tr("Show &Log"), this);
    m_logAction->setCheckable(true);

    auto *sidebar = new QListWidget;
    sidebar->setItemDelegate(new SidebarDelegate(sidebar));
    sidebar->setFrameShape(QFrame::NoFrame);
    sidebar->setAttribute(Qt::WA_MacShowFocusRect, false);
    sidebar->viewport()->setAutoFillBackground(false);
    sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebar->setIconSize(QSize(18, 18));
    sidebar->setFixedWidth(200);
    m_pages = new QStackedWidget;
    auto addPage = [this, sidebar](QWidget *page, const QIcon &icon, const QString &text) {
        new QListWidgetItem(icon, text, sidebar);
        m_pages->addWidget(page);
    };
    addPage(startTab([sidebar](int page) { sidebar->setCurrentRow(page); }),
            QIcon::fromTheme(QIcon::ThemeIcon::GoHome), tr("Start"));
    m_editor = new PatchEditor;
    addPage(m_editor, QIcon::fromTheme(QIcon::ThemeIcon::DocumentProperties), tr("Patches"));
    addPage(buildTab(), QIcon::fromTheme(QStringLiteral("applications-development")), tr("Build"));
    addPage(flashTab(), QIcon::fromTheme(QIcon::ThemeIcon::MediaFlash), tr("Flash"));
    auto *installer = new InstallTab;
    addPage(installer, QIcon::fromTheme(QIcon::ThemeIcon::Phone), tr("Install apps"));
    if (kShowBlend) {
        m_blend = new BlendTab(m_runner, [this](const QString &text) { log(text); });
        addPage(m_blend, QIcon::fromTheme(QIcon::ThemeIcon::Computer), tr("Blend"));
    }
    addPage(consoleTab(), QIcon::fromTheme(QStringLiteral("utilities-terminal")), tr("Console"));

    auto *title = new QLabel;
    QFont titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.25);
    title->setFont(titleFont);
    auto *fileName = new QLabel; // the patch file, beside the Patches title
    fileName->setForegroundRole(QPalette::PlaceholderText);
    fileName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // a long path never widens the window
    auto *header = new QWidget;
    auto *headerLayout = new QHBoxLayout(header);
    const QMargins margins = headerLayout->contentsMargins();
    headerLayout->setContentsMargins(margins.left(), margins.top(), margins.right(), 0); // the page adds its own
    headerLayout->addWidget(title);
    headerLayout->addWidget(fileName, 1);
    auto showPage = [this, sidebar, title, fileName](int row) {
        m_pages->setCurrentIndex(row);
        title->setText(sidebar->item(row)->text());
        fileName->setVisible(m_pages->currentWidget() == m_editor);
    };
    connect(sidebar, &QListWidget::currentRowChanged, this, showPage);
    // Clicks on the empty part of the list would clear the selection, and with it the pill
    connect(sidebar, &QListWidget::itemSelectionChanged, sidebar, [sidebar] {
        if (sidebar->selectedItems().isEmpty() && sidebar->currentItem())
            sidebar->currentItem()->setSelected(true);
    });

    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(20000);
    m_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    // In a toolbar, so macOS draws them borderless: there a lone QToolButton gets a square bezel
    auto *logBar = new QToolBar;
    logBar->setIconSize(QSize(16, 16));
    auto logButton = [this, logBar](QIcon::ThemeIcon icon, const QString &text, auto slot) {
        QAction *a = logBar->addAction(QIcon::fromTheme(icon), text);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    m_cancel = logButton(QIcon::ThemeIcon::ProcessStop, tr("Cancel"), [this] {
        if (m_runner.isRunning() && confirmStop())
            m_runner.kill();
    });
    static_cast<QToolButton *>(logBar->widgetForAction(m_cancel))->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_cancel->setVisible(false); // shown while a process runs
    auto *spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    logBar->addWidget(spacer);
    logButton(QIcon::ThemeIcon::EditClear, tr("Clear"), [this] { m_log->clear(); });
    logButton(QIcon::ThemeIcon::DocumentSave, tr("Save log…"), [this] {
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
    auto *logPane = new QWidget;
    auto *logLayout = new QVBoxLayout(logPane);
    logLayout->addWidget(m_log);
    logLayout->addWidget(logBar);

    m_splitter = new QSplitter(Qt::Vertical);
    m_splitter->addWidget(m_pages);
    m_splitter->addWidget(logPane);
    m_splitter->setSizes({520, 220});
    logPane->hide();
    connect(m_logAction, &QAction::toggled, logPane, &QWidget::setVisible);

    m_bb10mtLabel = new QLabel;
    m_bb10mtLabel->setIndent(style()->pixelMetric(QStyle::PM_LayoutLeftMargin));
    auto *status = new QStatusBar;
    status->addPermanentWidget(m_bb10mtLabel, 1);
    // Bottom right, as Xcode toggles its debug area: the header row is the title bar on macOS, where a
    // toolbar takes the clicks
    auto *logToggle = new QToolBar;
    logToggle->setIconSize(QSize(16, 16));
    logToggle->addAction(m_logAction);
    status->addPermanentWidget(logToggle);
    updateBb10mtLabel();

    auto *content = new QWidget; // opaque, beside the translucent sidebar
    content->setAutoFillBackground(true);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);
    contentLayout->addWidget(header);
    contentLayout->addWidget(m_splitter, 1);
    contentLayout->addWidget(status);
    auto *root = new QWidget;
    auto *rootLayout = new QHBoxLayout(root);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    auto *sideColumn = new QVBoxLayout;
    sideColumn->setSpacing(0);
    sideColumn->addWidget(sidebar);
    // The phone the Install apps page found, under the page list so every page shows it
    auto *device = new DevicePanel;
    device->setFixedWidth(sidebar->width());
    sideColumn->addWidget(device);
    connect(installer, &InstallTab::deviceChanged, device,
            [installer, device] { device->setDevice(installer->device()); });
    rootLayout->addLayout(sideColumn);
    rootLayout->addWidget(content, 1);
    setCentralWidget(root);
#ifdef Q_OS_MACOS
    winId(); // creates the native window: the material and the safe area need it
    if (cocoa)
        macSidebarWindow(this, sidebar);
    // Below the traffic lights the sidebar starts, beside them the page title sits (none in full screen)
    auto useSafeArea = [sideColumn, header, headerLayout, margins](const QMargins &safe) {
        sideColumn->setContentsMargins(0, safe.top(), 0, 0);
        header->setMinimumHeight(safe.top());
        header->setMaximumHeight(safe.top() > 0 ? safe.top() : QWIDGETSIZE_MAX);
        headerLayout->setContentsMargins(margins.left(), safe.top() > 0 ? 0 : margins.top(), margins.right(), 0);
    };
    connect(windowHandle(), &QWindow::safeAreaMarginsChanged, this, useSafeArea);
    useSafeArea(windowHandle()->safeAreaMargins());
#endif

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
    menuBar()->addMenu(tr("&View"))->addAction(m_logAction);
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    action(help, tr("&About"), QKeySequence(), [this] {
        QMessageBox::about(this, tr("About %1").arg(QApplication::applicationName()),
                           tr("<h3>%1 %2</h3>"
                              "<p>A desktop hub for bb10mt and bbinstaller.</p>"
                              "<p>License: GPL-3.0.</p>"
                              "<p>Patching and flashing are done by <b>bb10mt</b>, made and built by "
                              "<a href=\"https://github.com/bb10root\">Oleksandr (bb10root)</a>.</p>"
                              "<p>App installs: bbinstaller, with the protocol from Sachesi.</p>")
                               .arg(QApplication::applicationName(), QApplication::applicationVersion()));
    });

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

    // Queued: the dialog's event loop must not run inside the runner's read()
    connect(&m_runner, &Runner::passwordPrompt, this, [this](const QString &prompt) {
        bool ok = false;
        const QString password = QInputDialog::getText(
            this, tr("Device password"),
            tr("bb10mt asks for the phone's password.\n%1\n\nToo many wrong passwords wipe the phone. "
               "Cancel stops bb10mt.").arg(prompt),
            QLineEdit::Password, QString(), &ok);
        if (ok && !password.isEmpty()) // an empty one would only use up an attempt
            m_runner.write(password.toUtf8() + '\n');
        else
            m_runner.kill();
    }, Qt::QueuedConnection);

    // The window shows the patch file (macOS: the edited dot; the title text is hidden there)
    auto syncTitle = [this, fileName] {
        const QString path = m_editor->filePath();
        setWindowFilePath(path);
        setWindowTitle(path.isEmpty() ? tr("Untitled") + QStringLiteral("[*]") : QString());
        setWindowModified(m_editor->isDirty());
        const QString native = QDir::toNativeSeparators(path);
        fileName->setText(path.isEmpty()          ? tr("Untitled, not saved to a file yet")
                          : m_editor->isDirty() ? tr("%1 (unsaved changes)").arg(native)
                                                : tr("%1 (saved)").arg(native));
        fileName->setToolTip(QDir::toNativeSeparators(path));
    };
    connect(m_editor, &PatchEditor::changed, this, syncTitle);
    syncTitle();

    const QString patchFile = settings.value(QStringLiteral("patchFile")).toString();
    if (!patchFile.isEmpty() && QFileInfo::exists(patchFile))
        m_editor->open(patchFile);
    if (!restoreGeometry(settings.value(QStringLiteral("geometry")).toByteArray()))
        resize(1000, 760);
    m_splitter->restoreState(settings.value(QStringLiteral("splitter")).toByteArray());
    m_splitter->setChildrenCollapsible(false); // after restoreState, which restores it too: only Log hides the log
    m_logAction->setChecked(settings.value(QStringLiteral("logVisible")).toBool());
    sidebar->setCurrentRow(StartPage);
    showPage(StartPage);
}

QWidget *HubWindow::buildTab()
{
    QSettings settings;
    auto *w = new QWidget;
    auto *layout = new QVBoxLayout(w);
    auto *card = new Card;
    auto *form = new QFormLayout(card);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    layout->addWidget(card);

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
    patchRow->addWidget(new QLabel(tr("edit it in Patches")));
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
    QPushButton *buildButton = startButton(tr("Build"), [this] { build(); });
    buildButton->setDefault(true);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(buildButton);
    layout->addStretch();
    layout->addLayout(buttons);
    return w;
}

QWidget *HubWindow::startTab(const std::function<void(int)> &showPage)
{
    auto *w = new QWidget;
    auto *layout = new QVBoxLayout(w);
    auto choice = [layout, showPage](const QString &title, const QString &text, const QString &button, int page) {
        auto *card = new Card;
        auto *cardLayout = new QVBoxLayout(card);
        auto *heading = new QLabel(title);
        QFont bold = heading->font();
        bold.setBold(true);
        heading->setFont(bold);
        cardLayout->addWidget(heading);
        auto *body = new QLabel(text);
        body->setWordWrap(true);
        cardLayout->addWidget(body);
        auto *go = new QPushButton(button);
        connect(go, &QPushButton::clicked, card, [showPage, page] { showPage(page); });
        cardLayout->addWidget(go, 0, Qt::AlignRight);
        layout->addWidget(card);
    };
    choice(tr("Patch my own autoloader"),
           tr("You have an original autoloader (.exe). Choose what to change in Patches, then Build makes a patched "
              "OS and a patched radio autoloader, and Flash puts them on the phone."),
           tr("Choose patches"), PatchesPage);
    choice(tr("Use a prebuilt autoloader"),
           tr("You already have patched autoloaders: a file ending in _os.exe and one ending in _radio.exe. "
              "Nothing to build, go straight to Flash."),
           tr("Choose files to flash"), FlashPage);
    layout->addStretch();
    return w;
}

QWidget *HubWindow::flashTab()
{
    auto *w = new QWidget;
    auto *layout = new QVBoxLayout(w);
    auto *card = new Card;
    layout->addWidget(card);
    auto *form = new QFormLayout(card);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    auto picker = [this, form](const QString &label, const QString &hint, auto picked) {
        auto *edit = new QLineEdit;
        edit->setPlaceholderText(hint);
        form->addRow(label, browseRow(edit, this, [this, edit, label, picked] {
                         const QString path = QFileDialog::getOpenFileName(this, label, edit->text(),
                                                                           tr("Autoloaders (*.exe);;All files (*)"));
                         if (path.isEmpty())
                             return;
                         edit->setText(QDir::toNativeSeparators(path));
                         picked(path);
                     }));
        return edit;
    };
    m_osLoader = picker(tr("OS autoloader:"), tr("<name>_os.exe"), [this](const QString &path) {
        // Its radio is usually beside it
        static const QLatin1String suffix("_os.exe");
        const QString radio = path.chopped(qMin(path.size(), suffix.size())) + QStringLiteral("_radio.exe");
        if (path.endsWith(suffix, Qt::CaseInsensitive) && QFileInfo(radio).isFile())
            m_radioLoader->setText(QDir::toNativeSeparators(radio));
    });
    m_radioLoader = picker(tr("Radio autoloader:"), tr("<name>_radio.exe"), [](const QString &) {});
    layout->addWidget(note(tr("Build fills these in. For prebuilt autoloaders, choose the files yourself.")));

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(startButton(tr("Device info"), [this] { runBb10mt({QStringLiteral("info")}, QDir::homePath()); }));
#ifdef Q_OS_WIN
    // The autoloaders flash by themselves here, one at a time
    auto flash = [this](QLineEdit *edit, const QString &what, bool os) {
        const QString exe = edit->text().trimmed();
        if (!QFileInfo(exe).isFile()) {
            QMessageBox::warning(this, tr("Flash"), tr("Choose the %1 autoloader first.").arg(what));
            return;
        }
        if (!confirmFlash(this, {exe}, tr("the autoloader")))
            return;
        run(exe, {}, QFileInfo(exe).absolutePath(), true, [this, os](int, bool crashed) {
            if (os && !crashed)
                log(tr("The OS autoloader has finished. With autoroot v4 the error it shows at its end is "
                       "expected. Flash the radio autoloader next."));
        });
    };
    buttons->addWidget(startButton(tr("Flash radio"), [this, flash] { flash(m_radioLoader, tr("radio"), false); }));
    QPushButton *primary = startButton(tr("Flash OS"), [this, flash] { flash(m_osLoader, tr("OS"), true); });
#else
    QPushButton *primary = startButton(tr("Flash"), [this] { flash(); });
#endif
    primary->setDefault(true);
    buttons->addWidget(primary);
    layout->addStretch();
    layout->addLayout(buttons);
    return w;
}

#ifndef Q_OS_WIN
void HubWindow::flash()
{
    QStringList files; // the OS first
    for (const QLineEdit *edit : {m_osLoader, m_radioLoader}) {
        const QString path = edit->text().trimmed();
        if (path.isEmpty())
            continue; // only one of the two is fine
        QString problem;
        if (!QFileInfo(path).isFile())
            problem = tr("This file doesn't exist:\n%1").arg(path);
        else if (path.contains(u','))
            problem = tr("bb10mt takes the files as a comma-separated list, so a path can't contain a comma:\n%1").arg(path);
        if (!problem.isEmpty()) {
            QMessageBox::warning(this, tr("Flash"), problem);
            return;
        }
        files << path;
    }
    if (files.isEmpty()) {
        QMessageBox::warning(this, tr("Flash"), tr("Choose the OS autoloader, the radio autoloader or both first."));
        return;
    }
    if (!confirmFlash(this, files, QStringLiteral("bb10mt")))
        return;
    runBb10mt({QStringLiteral("flash"), QStringLiteral("-i"), files.join(u',')}, QDir::homePath(),
              [this](int code, bool crashed) {
                  if (crashed)
                      return;
                  log(code == 0 ? tr("Flash finished: bb10mt reported no error.")
                                : tr("Flash failed: bb10mt exited with code %1. Read the lines above before "
                                     "you try again.")
                                      .arg(code));
              });
}
#endif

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
    run->setDefault(true);
    connect(m_consoleArgs, &QLineEdit::returnPressed, run, &QPushButton::click);
    auto *card = new Card;
    auto *row = new QHBoxLayout(card);
    row->addWidget(new QLabel(QStringLiteral("bb10mt")));
    row->addWidget(m_consoleArgs);
    layout->addWidget(card);
    layout->addWidget(note(tr("Runs in your home folder: relative paths start there.")));
    layout->addStretch();
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(startButton(tr("Help"), [this] {
        runBb10mt({QStringLiteral("--help-complete")}, QDir::homePath());
    }));
    buttons->addWidget(run);
    layout->addLayout(buttons);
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
                             tr("Fix these lines in Patches first:\n\n%1").arg(problems.join(u'\n')));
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
    runBb10mt(args, QFileInfo(m_editor->filePath()).absolutePath(), [this, out, loader](int code, bool crashed) {
        if (crashed)
            return;
        log(batchResult(code));
        if (code == 0)
            builtInto(out, QFileInfo(loader).completeBaseName());
    });
}

void HubWindow::builtInto(const QString &outDir, const QString &name)
{
    // By exact name: the folder may hold other builds
    QStringList built;
    auto use = [&](QLineEdit *edit, const QString &suffix) {
        const QFileInfo file(QDir(outDir), name + suffix);
        edit->setText(file.isFile() ? QDir::toNativeSeparators(file.absoluteFilePath()) : QString());
        if (file.isFile())
            built << file.fileName();
    };
    use(m_osLoader, QStringLiteral("_os.exe"));
    use(m_radioLoader, QStringLiteral("_radio.exe"));
    log(built.isEmpty() ? tr("No built autoloaders found in the output folder.")
                        : tr("Built %1. Flash has them filled in.").arg(built.join(QStringLiteral(", "))));
}

void HubWindow::log(const QString &text)
{
    m_logAction->setChecked(true);
    m_log->appendPlainText(text);
}

void HubWindow::setBusy(bool busy)
{
    for (QAbstractButton *b : std::as_const(m_startButtons))
        b->setEnabled(!busy);
    m_cancel->setVisible(busy);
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
    auto *card = new Card;
    auto *form = new QFormLayout(card);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    layout->addWidget(card);
    QSettings settings;
    QStringList tools{QStringLiteral("bb10mt")};
    if (kShowBlend) {
        tools << QStringLiteral("bb-link");
#ifdef Q_OS_MACOS
        tools << QStringLiteral("bb-tunnel");
#endif
        tools << QStringLiteral("bb-blend");
    }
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
    layout->addWidget(note(tr("Empty: found next to this app, else on the PATH.")));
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
    if (m_blend)
        m_blend->refresh();
}

void HubWindow::updateBb10mtLabel()
{
    const QString exe = Runner::tool(QStringLiteral("bb10mt"));
    m_bb10mtLabel->setText(exe.isEmpty() ? tr("bb10mt not found: set it in File → Settings")
                                         : tr("bb10mt: %1").arg(QDir::toNativeSeparators(exe)));
}

void HubWindow::mousePressEvent(QMouseEvent *e)
{
    // macOS: the strip under the transparent title bar is ours, so moving the window by it is too
    if (e->button() == Qt::LeftButton && e->position().y() < windowHandle()->safeAreaMargins().top())
        windowHandle()->startSystemMove();
    QMainWindow::mousePressEvent(e);
}

void HubWindow::closeEvent(QCloseEvent *e)
{
    if (!m_editor->maybeSave() || (m_runner.isRunning() && !confirmStop())
        || (m_blend && m_blend->isBusy()
            && QMessageBox::question(this, tr("Quit"),
                                     tr("A scan or pairing is still running in Blend. Quitting stops it "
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
    settings.setValue(QStringLiteral("logVisible"), m_logAction->isChecked());
    e->accept();
}
