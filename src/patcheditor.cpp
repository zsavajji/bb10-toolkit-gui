#include "patcheditor.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace patch;

static const char *const fileFilter = QT_TRANSLATE_NOOP("PatchEditor", "Patch files (*.txt);;All files (*)");

// The arguments part of a command line, quoted the way formatLine writes them
static QString argsText(Line l)
{
    l.raw.clear();
    l.enabled = true;
    return formatLine(l).mid(l.command.size() + 1);
}

PatchEditor::PatchEditor(QWidget *parent) : QWidget(parent)
{
    auto *buttons = new QHBoxLayout;
    auto button = [&](const QString &text, auto slot) {
        auto *b = new QPushButton(text);
        connect(b, &QPushButton::clicked, this, slot);
        buttons->addWidget(b);
        return b;
    };
    button(tr("New"), [this] { newFile(); });
    button(tr("Open…"), [this] { openDialog(); });
    button(tr("Save"), [this] { save(); });
    button(tr("Save As…"), [this] { saveAs(); });
    button(tr("Add"), [this] { edit(current(), true); });
    auto *tpl = new QPushButton(tr("Templates"));
    auto *menu = new QMenu(tpl);
    for (const Template &t : templates())
        menu->addAction(t.name, this, [this, lines = t.lines] { insertLines(lines); });
    tpl->setMenu(menu);
    buttons->addWidget(tpl);
    button(tr("Edit"), [this] { edit(current(), false); });
    button(tr("Remove"), [this] {
        const int i = current();
        if (i < 0)
            return;
        m_doc.lines.removeAt(i);
        refresh(qMin(i, int(m_doc.lines.size()) - 1));
        setDirty(true);
    });
    button(tr("Up"), [this] { move(-1); });
    button(tr("Down"), [this] { move(1); });
    buttons->addStretch();

    m_pathLabel = new QLabel;
    m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_tree = new QTreeWidget;
    m_tree->setRootIsDecorated(false);
    m_tree->setUniformRowHeights(true);
    m_tree->setHeaderLabels({tr("On"), tr("Command"), tr("Arguments"), tr("Problem")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->setColumnWidth(1, 110);
    m_tree->setColumnWidth(2, 380);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *it) { edit(m_tree->indexOfTopLevelItem(it), false); });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int column) {
        Line &l = m_doc.lines[m_tree->indexOfTopLevelItem(it)];
        const bool on = it->checkState(0) == Qt::Checked;
        if (column != 0 || l.kind != Kind::Command || l.enabled == on)
            return;
        l.enabled = on;
        l.raw.clear();
        setDirty(true);
    });

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addWidget(m_pathLabel);
    layout->addWidget(m_tree);

    newFile();
}

void PatchEditor::newFile()
{
    if (!maybeSave())
        return;
    m_doc = parse(defaultFile());
    m_path.clear();
    refresh(-1);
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
    refresh(-1);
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

void PatchEditor::refresh(int select)
{
    const QSignalBlocker blocker(m_tree);
    m_tree->clear();
    const QString base = baseDir();
    QFont italic = m_tree->font();
    italic.setItalic(true);
    for (const Line &l : std::as_const(m_doc.lines)) {
        auto *it = new QTreeWidgetItem(m_tree);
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
            it->setText(3, validate(l, base));
            it->setForeground(3, Qt::red);
            for (int c = 0; c < 4; ++c)
                it->setToolTip(c, usage(l.command));
        }
    }
    if (QTreeWidgetItem *it = m_tree->topLevelItem(select))
        m_tree->setCurrentItem(it);
}

void PatchEditor::setDirty(bool dirty)
{
    m_dirty = dirty;
    m_pathLabel->setText((m_path.isEmpty() ? tr("Untitled") : QDir::toNativeSeparators(m_path))
                         + (dirty ? QStringLiteral(" *") : QString()));
    emit changed();
}

int PatchEditor::current() const
{
    // The selection, not currentItem(): the view makes row 0 current on keyboard focus without selecting it
    const QList<QTreeWidgetItem *> sel = m_tree->selectedItems();
    return sel.isEmpty() ? -1 : m_tree->indexOfTopLevelItem(sel.first());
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
    dlg.setWindowTitle(insert ? tr("Add line") : tr("Edit line"));
    auto *type = new QComboBox;
    type->addItems(commands());
    type->addItem(commentType);
    auto *field = new QLineEdit;
    field->setMinimumWidth(420);
    auto *use = new QLabel;
    auto *problem = new QLabel;
    problem->setStyleSheet(QStringLiteral("color: red"));
    problem->setWordWrap(true);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *form = new QFormLayout(&dlg);
    form->addRow(tr("Type:"), type);
    form->addRow(tr("Arguments:"), field);
    form->addRow(tr("Usage:"), use);
    form->addRow(problem);
    form->addRow(box);

    if (old.kind == Kind::Command) {
        if (type->findText(old.command) < 0)
            type->addItem(old.command);
        type->setCurrentText(old.command);
        field->setText(argsText(old));
    } else {
        type->setCurrentText(commentType);
        field->setText(old.text);
    }

    auto build = [&] {
        Line l;
        const QString text = field->text();
        if (type->currentText() == commentType) {
            if (!text.isEmpty()) {
                l.kind = Kind::Comment;
                // "#touch x" would read back as a disabled command
                l.text = parseLine(u'#' + text).kind == Kind::Comment ? text : u' ' + text;
            }
        } else {
            l.kind = Kind::Command;
            l.enabled = old.kind != Kind::Command || old.enabled;
            l.command = type->currentText();
            l.args = splitArgs(text);
        }
        return l;
    };
    auto update = [&] {
        const bool comment = type->currentText() == commentType;
        static_cast<QLabel *>(form->labelForField(field))->setText(comment ? tr("Text:") : tr("Arguments:"));
        use->setText(comment ? QString() : usage(type->currentText()));
        QString msg = validate(build(), baseDir());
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
        refresh(at);
    } else {
        old.raw.clear();
        if (formatLine(l) == formatLine(old))
            return; // unchanged: keep the original text, trailing "# note" included
        m_doc.lines[index] = l;
        refresh(index);
    }
    setDirty(true);
}

void PatchEditor::insertLines(const QStringList &lines)
{
    int at = current() < 0 ? int(m_doc.lines.size()) : current() + 1;
    for (const QString &s : lines)
        m_doc.lines.insert(at++, parseLine(s));
    refresh(at - 1);
    setDirty(true);
}

void PatchEditor::move(int delta)
{
    const int i = current();
    const int j = i + delta;
    if (i < 0 || j < 0 || j >= m_doc.lines.size())
        return;
    m_doc.lines.swapItemsAt(i, j);
    refresh(j);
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
    refresh(current()); // push sources now resolve against the new folder
    setDirty(false);
    return true;
}

QString PatchEditor::baseDir() const
{
    return m_path.isEmpty() ? QString() : QFileInfo(m_path).absolutePath();
}
