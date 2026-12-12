#include "macwindow.h"

#include <QWidget>

#include <AppKit/AppKit.h>

// The material only shows through: clicks go to Qt's view
@interface BB10MTSidebarMaterial : NSVisualEffectView
@end

@implementation BB10MTSidebarMaterial
- (NSView *)hitTest:(NSPoint)point
{
    Q_UNUSED(point);
    return nil;
}
@end

void macSidebarWindow(QWidget *window, QWidget *sidebar)
{
    // Since Qt 6.10 the widgets are drawn into a sublayer of this view, so a subview at the lowest
    // z position stays behind them (Qt stacks its own visual effect areas the same way)
    auto *view = reinterpret_cast<NSView *>(window->winId());
    auto *material = [[BB10MTSidebarMaterial alloc]
        initWithFrame:NSMakeRect(0, 0, sidebar->width(), view.bounds.size.height)];
    material.material = NSVisualEffectMaterialSidebar;
    material.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    material.state = NSVisualEffectStateFollowsWindowActiveState;
    material.autoresizingMask = NSViewHeightSizable; // the width is fixed
    material.wantsLayer = YES;
    material.layer.zPosition = -FLT_MAX;
    [view addSubview:material];
    [material release];

    // An empty unified toolbar makes the title-bar row as tall as in System Settings: the traffic lights move
    // down and the page title gets room above it (Qt follows through the window's safe area). AppKit then
    // drags and zooms the window from that row itself.
    NSWindow *nsWindow = view.window;
    auto *toolbar = [[NSToolbar alloc] initWithIdentifier:@"io.github.bb10toolkit.main"];
    nsWindow.toolbar = toolbar;
    [toolbar release];
    nsWindow.toolbarStyle = NSWindowToolbarStyleUnified;
    nsWindow.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    nsWindow.titleVisibility = NSWindowTitleHidden;
}
