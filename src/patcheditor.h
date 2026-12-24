// The Patches tab: switches for the ready-made patches above one row per patch.txt line. The Document is the
// only state, the switches and the tree are redrawn from it.
#pragma once

#include "patchfile.h"

#include <QWidget>

class QAction;
class QCheckBox;
class QLabel;
class QTreeWidget;

class PatchEditor : public QWidget {
    Q_OBJECT
public:
    explicit PatchEditor(QWidget *parent = nullptr);

    void newFile();
    void openDialog();
    bool open(const QString &path);
    bool save();
    bool saveAs();
    bool maybeSave(); // Save/Discard/Cancel prompt when dirty; true = may proceed
    QString filePath() const { return m_path; }
    bool isDirty() const { return m_dirty; }
    QStringList problems() const; // "line N: message" for enabled commands only

signals:
    void changed(); // the file, its path or its dirty state changed

private:
    void refresh(const QList<int> &select);
    void setDirty(bool dirty);
    QList<int> selectedRows() const; // sorted line indexes
    void edit(int index, bool insert);
    void syncSwitches();
    void setRowsEnabled(const QList<int> &rows, bool on);
    void move(int delta);
    bool needFolder(const QString &title); // false: the patch file is still untitled
    void addSshKey(const patch::Template &t);
    void makeHostKeys(const patch::Template &t);
    void turnOn(const patch::Template &t);
    bool writeTo(const QString &path);
    QString baseDir() const;

    patch::Document m_doc;
    QString m_path;
    bool m_dirty = false;
    QTreeWidget *m_tree;
    QList<QCheckBox *> m_switches;
    QList<QLabel *> m_abouts; // under each switch: what it does, or what it still needs
    QAction *m_save;
};
