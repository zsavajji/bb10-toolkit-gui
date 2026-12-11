// The Patches tab: one row per patch.txt line; the Document is the only state, the tree is redrawn from it.
#pragma once

#include "patchfile.h"

#include <QWidget>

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
    void refresh(int select);
    void setDirty(bool dirty);
    int current() const;
    void edit(int index, bool insert);
    void insertLines(const QStringList &lines);
    void move(int delta);
    bool writeTo(const QString &path);
    QString baseDir() const;

    patch::Document m_doc;
    QString m_path;
    bool m_dirty = false;
    QTreeWidget *m_tree;
};
