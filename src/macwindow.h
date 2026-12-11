// macOS only: a window with a translucent sidebar, as in System Settings.
#pragma once

class QWidget;

// Puts the sidebar material behind sidebar, adds an empty unified toolbar for a System Settings-height
// title-bar row and hides the title text, which would sit over the sidebar
// and the page title. sidebar must be at the window's left edge, fixed in width and not fill its
// background; window needs Qt::WA_TranslucentBackground.
void macSidebarWindow(QWidget *window, QWidget *sidebar);
