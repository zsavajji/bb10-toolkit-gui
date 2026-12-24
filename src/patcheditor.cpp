#include "patcheditor.h"

#include "card.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

using namespace patch;

static const char *const fileFilter = QT_TRANSLATE_NOOP("PatchEditor", "Patch files (*.txt);;All files (*)");

// The arguments part of a command line, quoted the way formatLine writes them
static QString argsText(Line l)
{
    l.raw.clear();
    l.enabled = true;
    return formatLine(l).mid(l.command.size() + 1);
}

// What a line does. "touch use.sshd" makes an empty file, but what counts is that it starts the SSH server: a
// ready-made patch of one command explains its line better than the command does.
static QString lineAbout(const Line &l)
{
    for (const Template &t : templates()) {
        const Line c = parseLine(t.lines.last());
        if (t.lines.size() == 2 && c.command == l.command && c.args == l.args)
            return t.about;
    }
    return about(l.command);
}

// Rows can be dragged to a new place; the editor then puts the document in the same order
class RowTree : public QTreeWidget {
public:
    std::function<void()> dropped;

protected:
    void dropEvent(QDropEvent *e) override
    {
        QTreeWidget::dropEvent(e);
        if (dropped)
            dropped();
    }
};

PatchEditor::PatchEditor(QWidget *parent) : QWidget(parent)
{
    auto *tree = new RowTree;
    m_tree = tree;
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setRootIsDecorated(false);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setAttribute(Qt::WA_MacShowFocusRect, false);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->viewport()->setAutoFillBackground(false); // on the card
    m_tree->setHeaderLabels({tr("On"), tr("Command"), tr("Arguments"), tr("What it does")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->setColumnWidth(1, 110);
    m_tree->setColumnWidth(2, 320);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *it) { edit(m_tree->indexOfTopLevelItem(it), false); });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int column) {
        const int row = m_tree->indexOfTopLevelItem(it);
        const bool on = it->checkState(0) == Qt::Checked;
        if (column != 0 || m_doc.lines[row].kind != Kind::Command || m_doc.lines[row].enabled == on)
            return;
        // A click on the checkbox of one of several selected rows switches them all
        QList<int> rows = selectedRows();
        if (!rows.contains(row))
            rows = {row};
        setRowsEnabled(rows, on);
    });
    // After a drag the list is in the new order: put the document in the same one
    tree->dropped = [this] {
        if (m_tree->topLevelItemCount() != m_doc.lines.size()) {
            // Not a plain reorder: the document is the truth, redraw from it
            QTimer::singleShot(0, this, [this] { refresh({}); });
            return;
        }
        const QSignalBlocker blocker(m_tree);
        QList<Line> lines;
        bool moved = false;
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *it = m_tree->topLevelItem(i);
            const int from = it->data(0, Qt::UserRole).toInt();
            moved |= from != i;
            lines << m_doc.lines[from];
            it->setData(0, Qt::UserRole, i);
        }
        if (!moved)
            return;
        m_doc.lines = lines;
        setDirty(true);
    };

    // In a toolbar, so macOS draws them borderless: there a lone QToolButton gets a square bezel
    auto *bar = new QToolBar;
    bar->setIconSize(QSize(16, 16));
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    auto button = [&](QIcon::ThemeIcon icon, const QString &text, auto slot, const QList<QKeySequence> &keys = {}) {
        auto *a = new QAction(QIcon::fromTheme(icon), text, this);
        a->setShortcuts(keys);
        a->setShortcutContext(Qt::WidgetShortcut);
        connect(a, &QAction::triggered, this, slot);
        m_tree->addAction(a); // its keys work while the list has focus
        bar->addAction(a);
    };
    button(QIcon::ThemeIcon::ListAdd, tr("Add command…"), [this] {
        const QList<int> rows = selectedRows();
        edit(rows.isEmpty() ? -1 : rows.last(), true);
    });
    button(QIcon::ThemeIcon::ListRemove, tr("Remove"), [this] {
        const QList<int> rows = selectedRows();
        if (rows.isEmpty())
            return;
        for (auto it = rows.crbegin(); it != rows.crend(); ++it)
            m_doc.lines.removeAt(*it);
        const int next = qMin(rows.first(), int(m_doc.lines.size()) - 1);
        refresh(next < 0 ? QList<int>() : QList<int>{next});
        setDirty(true);
    }, {Qt::Key_Delete, Qt::Key_Backspace});
    button(QIcon::ThemeIcon::MailMessageNew, tr("Edit…"), [this] {
        const QList<int> rows = selectedRows();
        if (rows.size() == 1)
            edit(rows.first(), false);
    }, {Qt::Key_Return, Qt::Key_Enter});
    button(QIcon::ThemeIcon::GoUp, tr("Move up"), [this] { move(-1); });
    button(QIcon::ThemeIcon::GoDown, tr("Move down"), [this] { move(1); });
    auto *spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    connect(bar->addAction(QIcon::fromTheme(QIcon::ThemeIcon::DocumentOpen), tr("Open…")), &QAction::triggered, this,
            &PatchEditor::openDialog);
    m_save = bar->addAction(QIcon::fromTheme(QIcon::ThemeIcon::DocumentSave), tr("Save"));
    connect(m_save, &QAction::triggered, this, &PatchEditor::save);

    // Space switches the selected commands: on if any is off, otherwise off
    auto *space = new QAction(this);
    space->setShortcut(Qt::Key_Space);
    space->setShortcutContext(Qt::WidgetShortcut);
    connect(space, &QAction::triggered, this, [this] {
        const QList<int> rows = selectedRows();
        bool anyOff = false;
        for (int r : rows)
            anyOff |= m_doc.lines[r].kind == Kind::Command && !m_doc.lines[r].enabled;
        setRowsEnabled(rows, anyOff);
    });
    m_tree->addAction(space);

    // The ready-made patches as switches; the list below shows the lines behind them
    auto *switches = new Card;
    auto *grid = new QGridLayout(switches);
    const QList<Template> all = templates();
    for (int i = 0; i < all.size(); ++i) {
        auto *box = new QCheckBox(all[i].name);
        box->setToolTip(all[i].lines.mid(1).join(u'\n'));
        connect(box, &QCheckBox::clicked, this, [this, box, t = all[i]] {
            setTemplate(m_doc, t, box->checkState() == Qt::Checked);
            refresh({});
            setDirty(true);
        });
        m_switches << box;
        auto *about = new QLabel;
        about->setContentsMargins(0, 0, 0, 6);
        m_abouts << about;
        const int row = i / 2 * 2; // the switch, and what it does under it
        grid->addWidget(box, row, i % 2);
        grid->addWidget(about, row + 1, i % 2);
        // The SSH switches push files from patchdata/: a button next to each makes them
        const QString lines = all[i].lines.join(u'\n');
        QPushButton *make = nullptr;
        if (lines.contains(QLatin1String(authorizedKeysFile))) {
            make = new QPushButton(tr("Add key…"));
            make->setToolTip(tr("Adds your public SSH key (an RSA .pub file) to %1, next to the patch file")
                                 .arg(QLatin1String(authorizedKeysFile)));
            connect(make, &QPushButton::clicked, this, [this, t = all[i]] { addSshKey(t); });
        } else if (lines.contains(QLatin1String(hostKeyFile))) {
            make = new QPushButton(tr("Create keys"));
            make->setToolTip(tr("Makes the phone's SSH host key pair in %1, next to the patch file, so the phone "
                                "keeps one identity across flashes").arg(QLatin1String(hostKeyFile)));
            connect(make, &QPushButton::clicked, this, [this, t = all[i]] { makeHostKeys(t); });
        }
        if (make)
            grid->addWidget(make, row, i % 2 + 1, Qt::AlignLeft);
    }
    grid->setColumnStretch(2, 1);

    auto *card = new Card;
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->addWidget(m_tree);
    cardLayout->addWidget(bar);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(switches);
    layout->addWidget(card, 1);

    newFile();
}

void PatchEditor::newFile()
{
    if (!maybeSave())
        return;
    m_doc = parse(defaultFile());
    m_path.clear();
    refresh({});
    setDirty(false);
}

void PatchEditor::openDialog()
{
    if (!maybeSave())
        return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Open patch file"), baseDir(), tr(fileFilter));
    if (!path.isEmpty())
        open(path);
}

bool PatchEditor::open(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Open"),
                             tr("Cannot open %1:\n%2").arg(QDir::toNativeSeparators(path), f.errorString()));
        return false;
    }
    m_doc = parse(f.readAll());
    m_path = QFileInfo(path).absoluteFilePath();
    refresh({});
    setDirty(false);
    return true;
}

bool PatchEditor::save()
{
    return m_path.isEmpty() ? saveAs() : writeTo(m_path);
}

bool PatchEditor::saveAs()
{
    const QString start = m_path.isEmpty() ? QDir::home().filePath(QStringLiteral("patch.txt")) : m_path;
    const QString path = QFileDialog::getSaveFileName(this, tr("Save patch file"), start, tr(fileFilter));
    return !path.isEmpty() && writeTo(path);
}

bool PatchEditor::maybeSave()
{
    if (!m_dirty)
        return true;
    const QString name = m_path.isEmpty() ? tr("the untitled patch file") : QFileInfo(m_path).fileName();
    const auto answer = QMessageBox::warning(this, tr("Unsaved changes"), tr("Save the changes to %1?").arg(name),
                                             QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                             QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

QStringList PatchEditor::problems() const
{
    QStringList out;
    const QString base = baseDir();
    for (int i = 0; i < m_doc.lines.size(); ++i) {
        const Line &l = m_doc.lines[i];
        if (l.kind != Kind::Command || !l.enabled)
            continue;
        const QString msg = validate(l, base);
        if (!msg.isEmpty())
            out << tr("line %1: %2").arg(i + 1).arg(msg);
    }
    return out;
}

void PatchEditor::refresh(const QList<int> &select)
{
    const QSignalBlocker blocker(m_tree);
    m_tree->clear();
    const QString base = baseDir();
    QFont italic = m_tree->font();
    italic.setItalic(true);
    for (const Line &l : std::as_const(m_doc.lines)) {
        auto *it = new QTreeWidgetItem(m_tree);
        it->setData(0, Qt::UserRole, m_tree->topLevelItemCount() - 1);
        it->setFlags(it->flags() & ~Qt::ItemIsDropEnabled); // else a dropped row would become its child
        if (l.kind == Kind::Comment) {
            it->setText(1, QStringLiteral("#"));
            it->setText(2, l.text);
            for (int c : {1, 2}) {
                it->setFont(c, italic);
                it->setForeground(c, palette().color(QPalette::PlaceholderText));
            }
        } else if (l.kind == Kind::Command) {
            it->setCheckState(0, l.enabled ? Qt::Checked : Qt::Unchecked);
            it->setText(1, l.command);
            it->setText(2, argsText(l));
            const QString problem = validate(l, base);
            it->setText(3, problem.isEmpty() ? lineAbout(l) : problem);
            it->setForeground(3, problem.isEmpty() ? palette().color(QPalette::PlaceholderText) : QColor(Qt::red));
            for (int c = 0; c < 4; ++c)
                it->setToolTip(c, c == 3 ? it->text(3) : usage(l.command));
        }
    }
    if (!select.isEmpty())
        m_tree->setCurrentItem(m_tree->topLevelItem(select.first()));
    for (int r : select) {
        if (QTreeWidgetItem *it = m_tree->topLevelItem(r))
            it->setSelected(true);
    }
    syncSwitches();
}

void PatchEditor::syncSwitches()
{
    const QList<Template> all = templates();
    for (int i = 0; i < all.size(); ++i) {
        const State s = templateState(m_doc, all[i]);
        // Tristate only while partial, so a click never cycles into "partial"
        m_switches[i]->setTristate(s == State::Partial);
        m_switches[i]->setCheckState(s == State::On ? Qt::Checked
                                     : s == State::Partial ? Qt::PartiallyChecked : Qt::Unchecked);
        // An SSH switch that is on does nothing without its files: say so where the button is
        const QString lines = all[i].lines.join(u'\n');
        auto missing = [&](const char *file) {
            return s != State::Off && lines.contains(QLatin1String(file))
                   && (m_path.isEmpty() || !QFile::exists(QDir(baseDir()).filePath(QLatin1String(file))));
        };
        const QString needs = missing(authorizedKeysFile) ? tr("No key yet: click Add key…")
                              : missing(hostKeyFile)      ? tr("No keys yet: click Create keys")
                                                          : QString();
        m_abouts[i]->setText(needs.isEmpty() ? all[i].about : needs);
        m_abouts[i]->setForegroundRole(needs.isEmpty() ? QPalette::PlaceholderText : QPalette::Text);
    }
}

void PatchEditor::setDirty(bool dirty)
{
    m_dirty = dirty;
    m_save->setText(m_path.isEmpty() ? tr("Save…") : tr("Save")); // untitled: asks where
    m_save->setEnabled(m_path.isEmpty() || dirty);
    emit changed();
}

QList<int> PatchEditor::selectedRows() const
{
    // The selection, not currentItem(): the view makes row 0 current on keyboard focus without selecting it
    QList<int> rows;
    for (QTreeWidgetItem *it : m_tree->selectedItems())
        rows << m_tree->indexOfTopLevelItem(it);
    std::sort(rows.begin(), rows.end());
    return rows;
}

void PatchEditor::edit(int index, bool insert)
{
    if (!insert && index < 0)
        return;
    Line old;
    if (insert) {
        old.kind = Kind::Command;
        old.command = QStringLiteral("touch");
    } else {
        old = m_doc.lines[index];
    }
    const QString commentType = tr("Comment");

    QDialog dlg(this);
    dlg.setWindowTitle(insert ? tr("Add command") : tr("Edit line"));
    auto *type = new QComboBox;
    for (const QString &c : commands())
        type->addItem(c + QStringLiteral(": ") + about(c), c);
    type->addItem(commentType, commentType);
    auto *field = new QLineEdit;
    field->setMinimumWidth(420);
    auto *use = new QLabel;
    use->setTextFormat(Qt::PlainText); // "<path>" is no tag
    auto *problem = new QLabel;
    problem->setStyleSheet(QStringLiteral("color: red"));
    problem->setWordWrap(true);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *form = new QFormLayout(&dlg);
    form->addRow(tr("Command:"), type);
    form->addRow(tr("Arguments:"), field);
    form->addRow(tr("Write it as:"), use);
    form->addRow(problem);
    form->addRow(box);

    if (old.kind == Kind::Command) {
        if (type->findData(old.command) < 0)
            type->addItem(old.command, old.command);
        type->setCurrentIndex(type->findData(old.command));
        field->setText(argsText(old));
    } else {
        type->setCurrentIndex(type->findData(commentType));
        field->setText(old.text);
    }

    auto build = [&] {
        Line l;
        const QString text = field->text();
        if (type->currentData() == commentType) {
            if (!text.isEmpty()) {
                l.kind = Kind::Comment;
                // "#touch x" would read back as a disabled command
                l.text = parseLine(u'#' + text).kind == Kind::Comment ? text : u' ' + text;
            }
        } else {
            l.kind = Kind::Command;
            l.enabled = old.kind != Kind::Command || old.enabled;
            l.command = type->currentData().toString();
            l.args = splitArgs(text);
        }
        return l;
    };
    auto update = [&] {
        const bool comment = type->currentData() == commentType;
        static_cast<QLabel *>(form->labelForField(field))->setText(comment ? tr("Text:") : tr("Arguments:"));
        use->setText(comment ? QString() : usage(type->currentData().toString()));
        // A new command starts out incomplete: no error before anything is typed
        QString msg = insert && field->text().isEmpty() ? QString() : validate(build(), baseDir());
        if (!comment && field->text().contains(u'#'))
            msg = tr("Everything after # is dropped, as bb10mt does.");
        problem->setText(msg);
    };
    connect(type, &QComboBox::currentTextChanged, &dlg, update);
    connect(field, &QLineEdit::textChanged, &dlg, update);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    update();
    field->setFocus();
    if (dlg.exec() != QDialog::Accepted)
        return;

    const Line l = build();
    if (insert) {
        const int at = index < 0 ? int(m_doc.lines.size()) : index + 1;
        m_doc.lines.insert(at, l);
        refresh({at});
    } else {
        old.raw.clear();
        if (formatLine(l) == formatLine(old))
            return; // unchanged: keep the original text, trailing "# note" included
        m_doc.lines[index] = l;
        refresh({index});
    }
    setDirty(true);
}

// The SSH files go in patchdata/ next to patch.txt, so an untitled patch is saved first. Says why: a bare
// save panel (macOS shows no title on it) looks like the button opened the wrong dialog
bool PatchEditor::needFolder(const QString &title)
{
    if (!m_path.isEmpty())
        return true;
    const auto answer = QMessageBox::information(
        this, title,
        tr("The key goes in a patchdata folder next to the patch file, and this patch file isn't saved yet.\n\n"
           "Save it first."),
        QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Save);
    return answer == QMessageBox::Save && saveAs();
}

void PatchEditor::addSshKey(const Template &t)
{
    const QString pub = QFileDialog::getOpenFileName(this, tr("Choose your public SSH key"),
                                                     QDir::home().filePath(QStringLiteral(".ssh")),
                                                     tr("Public keys (*.pub);;All files (*)"));
    if (pub.isEmpty() || !needFolder(tr("Add SSH key")))
        return;
    QFile f(pub);
    const QString error = f.open(QIODevice::ReadOnly) ? addAuthorizedKeys(baseDir(), f.read(64 * 1024)) : f.errorString();
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Add SSH key"), tr("Cannot add %1:\n%2").arg(QDir::toNativeSeparators(pub), error));
        return;
    }
    turnOn(t);
    QMessageBox::information(this, tr("Add SSH key"),
                             tr("Your key is in %1. Build and flash to put it on the phone.")
                                 .arg(QDir::toNativeSeparators(QDir(baseDir()).filePath(QLatin1String(authorizedKeysFile)))));
}

void PatchEditor::makeHostKeys(const Template &t)
{
    if (!needFolder(tr("Create SSH host keys")))
        return;
    const QString key = QDir(baseDir()).filePath(QLatin1String(hostKeyFile));
    if (!QFile::exists(key) || !QFile::exists(key + QStringLiteral(".pub"))) {
        const QString error = createHostKeys(baseDir());
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Create SSH host keys"), tr("Cannot create the host keys:\n%1").arg(error));
            return;
        }
    }
    turnOn(t);
    QMessageBox::information(this, tr("Create SSH host keys"),
                             tr("The phone's SSH host keys are in %1. Keep them: every flash with this patch gives "
                                "the phone the same identity, so SSH doesn't warn about a changed host key.")
                                 .arg(QDir::toNativeSeparators(QFileInfo(key).path())));
}

// A button made a switch's files: the switch goes on, and the push lines lose their "source not found"
void PatchEditor::turnOn(const Template &t)
{
    const bool changed = templateState(m_doc, t) != State::On;
    if (changed)
        setTemplate(m_doc, t, true);
    refresh(selectedRows());
    if (changed)
        setDirty(true);
}

void PatchEditor::move(int delta)
{
    QList<int> rows = selectedRows();
    if (!moveLines(m_doc, rows, delta))
        return;
    refresh(rows);
    setDirty(true);
}

// Enables or disables the command lines among rows, in the document and in the list. No rebuild of the
// list: this also runs inside the list's own click handling.
void PatchEditor::setRowsEnabled(const QList<int> &rows, bool on)
{
    const QSignalBlocker blocker(m_tree);
    bool any = false;
    for (int r : rows) {
        Line &l = m_doc.lines[r];
        if (l.kind != Kind::Command || l.enabled == on)
            continue;
        l.enabled = on;
        l.raw.clear();
        m_tree->topLevelItem(r)->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        any = true;
    }
    if (!any)
        return;
    syncSwitches();
    setDirty(true);
}

bool PatchEditor::writeTo(const QString &path)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(serialize(m_doc)) < 0 || !f.commit()) {
        QMessageBox::warning(this, tr("Save"),
                             tr("Cannot save %1:\n%2").arg(QDir::toNativeSeparators(path), f.errorString()));
        return false;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    refresh(selectedRows()); // push sources now resolve against the new folder
    setDirty(false);
    return true;
}

QString PatchEditor::baseDir() const
{
    return m_path.isEmpty() ? QString() : QFileInfo(m_path).absolutePath();
}
