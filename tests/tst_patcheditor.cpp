// The Patches page's own behaviour: the patch switches and acting on several rows at once.
// These lean on how Qt's item views handle clicks on a selection, so they run against the real widget.
#include "patcheditor.h"

#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>

class TstPatchEditor : public QObject {
    Q_OBJECT
private slots:
    void init();
    void cleanup();
    void switches();
    void checkboxOnSelection();
    void spaceKey();
    void moveAndRemove();
    void explains();

private:
    QCheckBox *box(const QString &name) const;
    void select(const QList<int> &rows);
    QList<bool> checked(const QList<int> &rows) const;
    QByteArray saved();
    void trigger(const QString &action);

    QTemporaryDir *m_dir = nullptr;
    PatchEditor *m_editor = nullptr;
    QTreeWidget *m_tree = nullptr;
    QString m_path;
};

// The default file: 1 = use.root, 4 = use.sshd (both on), 7 = use.berrycore (off)
void TstPatchEditor::init()
{
    m_dir = new QTemporaryDir;
    m_path = m_dir->filePath(QStringLiteral("patch.txt"));
    QFile f(m_path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(patch::defaultFile());
    f.close();

    m_editor = new PatchEditor;
    QVERIFY(m_editor->open(m_path));
    m_tree = m_editor->findChild<QTreeWidget *>();
    QVERIFY(m_tree);
    m_editor->resize(900, 600);
    m_editor->show();
    m_editor->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_editor));
    m_tree->setFocus();
}

void TstPatchEditor::cleanup()
{
    delete m_editor;
    delete m_dir;
}

QCheckBox *TstPatchEditor::box(const QString &name) const
{
    for (QCheckBox *b : m_editor->findChildren<QCheckBox *>())
        if (b->text() == name)
            return b;
    return nullptr;
}

void TstPatchEditor::select(const QList<int> &rows)
{
    m_tree->clearSelection();
    for (int r : rows)
        m_tree->topLevelItem(r)->setSelected(true);
}

QList<bool> TstPatchEditor::checked(const QList<int> &rows) const
{
    QList<bool> out;
    for (int r : rows)
        out << (m_tree->topLevelItem(r)->checkState(0) == Qt::Checked);
    return out;
}

QByteArray TstPatchEditor::saved()
{
    if (!m_editor->save())
        return "save failed";
    QFile f(m_path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("read failed");
}

void TstPatchEditor::trigger(const QString &action)
{
    for (QAction *a : m_tree->actions()) {
        if (a->text() == action)
            return a->trigger();
    }
    QFAIL(qPrintable(action));
}

void TstPatchEditor::switches()
{
    QCOMPARE(box("Root helpers")->checkState(), Qt::Checked);
    QCOMPARE(box("BerryCore apps as root")->checkState(), Qt::Unchecked);
    QVERIFY(!m_editor->isDirty());

    box("BerryCore apps as root")->click();
    QVERIFY(m_editor->isDirty());
    QCOMPARE(checked({7}), (QList<bool>{true}));
    QCOMPARE(m_tree->topLevelItemCount(), 8);

    // A missing patch is added; switching one of its lines off by hand shows as partial
    QCheckBox *key = box("SSH authorized key");
    key->click();
    QCOMPARE(m_tree->topLevelItemCount(), 13);
    QCOMPARE(key->checkState(), Qt::Checked);
    m_tree->topLevelItem(12)->setCheckState(0, Qt::Unchecked);
    QCOMPARE(key->checkState(), Qt::PartiallyChecked);
    // From partial a click completes the patch, and the next one turns it off: never back to partial
    key->click();
    QCOMPARE(key->checkState(), Qt::Checked);
    QCOMPARE(checked({10, 11, 12}), (QList<bool>{true, true, true}));
    key->click();
    QCOMPARE(key->checkState(), Qt::Unchecked);
    QCOMPARE(checked({10, 11, 12}), (QList<bool>{false, false, false}));
    QCOMPARE(m_tree->topLevelItemCount(), 13);

    QByteArray expected = patch::defaultFile();
    expected.replace("#touch /var/rootdata/use.berrycore", "touch /var/rootdata/use.berrycore");
    expected += "\n# SSH authorized key\n"
                "#push patchdata/var/etc/ssh/authorized_keys2 /var/etc/ssh/authorized_keys2\n"
                "#chmod 644 /var/etc/ssh/authorized_keys2\n"
                "#chown 0:0 /var/etc/ssh/authorized_keys2\n";
    QCOMPARE(saved(), expected);
}

void TstPatchEditor::checkboxOnSelection()
{
    select({1, 4, 7});
    // A real click on row 1's checkbox, as the view sees it
    QStyleOptionViewItem opt;
    opt.initFrom(m_tree);
    opt.rect = m_tree->visualRect(m_tree->indexFromItem(m_tree->topLevelItem(1), 0));
    opt.features |= QStyleOptionViewItem::HasCheckIndicator;
    const QRect indicator = m_tree->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, m_tree);
    QTest::mouseClick(m_tree->viewport(), Qt::LeftButton, {}, indicator.center());

    QCOMPARE(checked({1, 4, 7}), (QList<bool>{false, false, false}));
    QCOMPARE(box("Root helpers")->checkState(), Qt::Unchecked);
    QCOMPARE(box("SSH daemon at boot")->checkState(), Qt::Unchecked);
    QVERIFY(m_editor->isDirty());

    // A row outside the selection switches alone
    select({4});
    m_tree->topLevelItem(1)->setCheckState(0, Qt::Checked);
    QCOMPARE(checked({1, 4, 7}), (QList<bool>{true, false, false}));
}

void TstPatchEditor::spaceKey()
{
    select({0, 1, 4, 7}); // row 0 is a comment: left alone
    QTest::keyClick(m_tree, Qt::Key_Space);
    QCOMPARE(checked({1, 4, 7}), (QList<bool>{true, true, true})); // one was off: all on
    QTest::keyClick(m_tree, Qt::Key_Space);
    QCOMPARE(checked({1, 4, 7}), (QList<bool>{false, false, false}));
    QCOMPARE(m_tree->selectedItems().size(), 4);
    QCOMPARE(saved(), QByteArray(patch::defaultFile()).replace("\ntouch", "\n#touch"));
}

void TstPatchEditor::moveAndRemove()
{
    select({1, 4});
    trigger(QStringLiteral("Move down"));
    QCOMPARE(m_tree->topLevelItem(2)->text(2), QStringLiteral("/var/rootdata/use.root"));
    QCOMPARE(m_tree->topLevelItem(5)->text(2), QStringLiteral("/var/rootdata/use.sshd"));
    QCOMPARE(m_tree->selectedItems().size(), 2); // still the two that moved
    QVERIFY(m_tree->topLevelItem(2)->isSelected() && m_tree->topLevelItem(5)->isSelected());

    QTest::keyClick(m_tree, Qt::Key_Delete);
    QCOMPARE(m_tree->topLevelItemCount(), 6);
    QCOMPARE(m_tree->selectedItems().size(), 1);
    QCOMPARE(saved(), QByteArray("# Enable base root helpers (__root, u_root)\n"
                                 "\n"
                                 "# Auto-start SSH daemon as root\n"
                                 "\n"
                                 "# BerryCore application execution (disabled by default)\n"
                                 "#touch /var/rootdata/use.berrycore\n"));
}

// Each line and switch says what it does, and an SSH switch says when its key is still missing
void TstPatchEditor::explains()
{
    auto shows = [this](const QString &text) {
        for (QLabel *l : m_editor->findChildren<QLabel *>())
            if (l->text() == text)
                return true;
        return false;
    };
    QCOMPARE(m_tree->topLevelItem(1)->text(3), patch::templates().first().about); // not just "an empty file"
    for (const patch::Template &t : patch::templates())
        QVERIFY2(!t.about.isEmpty() && shows(t.about), qPrintable(t.name));
    for (const QString &c : patch::commands())
        QVERIFY2(!patch::about(c).isEmpty(), qPrintable(c));

    const QString needs = QStringLiteral("No key yet: click Add key…");
    box("SSH authorized key")->click();
    QVERIFY(shows(needs));
    QVERIFY(m_tree->topLevelItem(10)->text(3).contains(QStringLiteral("source not found")));
    QCOMPARE(patch::addAuthorizedKeys(m_dir->path(), "ssh-rsa AAAAB3NzaC1yc2EAAAADAQAB me@mac\n"), QString());
    QVERIFY(m_editor->save());
    QVERIFY(!shows(needs));
    QCOMPARE(m_tree->topLevelItem(10)->text(3), patch::about(QStringLiteral("push")));
}

QTEST_MAIN(TstPatchEditor)
#include "tst_patcheditor.moc"
