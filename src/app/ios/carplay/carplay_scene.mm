// SPDX-License-Identifier: MIT
// CarPlay scene delegate: a tab bar with two list templates (Continue, Library) and the system Now Playing template.
// ARC. See carplay_scene.h and docs/ios/PLAN.md section 7.
#include "carplay_scene.h"

#import <CarPlay/CarPlay.h>

namespace {
std::function<abp::carplay::Catalog()> g_provider;
std::function<void(const QString &)> g_play;
CPInterfaceController *g_controller = nil;
CPListTemplate *g_continue = nil;
CPListTemplate *g_library = nil;

NSArray<CPListSection *> *sections(const QVector<abp::carplay::Row> &rows)
{
    NSMutableArray<CPListItem *> *items = [NSMutableArray array];
    for (const auto &r : rows) {
        CPListItem *it = [[CPListItem alloc] initWithText:r.title.toNSString() detailText:r.subtitle.toNSString()];
        const QString bookId = r.id;
        it.handler = ^(id<CPSelectableListItem> item, dispatch_block_t completion) {
            if (g_play) g_play(bookId);
            [g_controller pushTemplate:[CPNowPlayingTemplate sharedTemplate] animated:YES completion:nil];
            completion();
        };
        [items addObject:it];
    }
    return @[[[CPListSection alloc] initWithItems:items]];
}

void refresh()
{
    if (!g_provider || !g_continue) return;
    const abp::carplay::Catalog c = g_provider();
    [g_continue updateSections:sections(c.continueListening)];
    [g_library updateSections:sections(c.library)];
}
} // namespace

namespace abp::carplay {
void setCatalogProvider(std::function<Catalog()> p) { g_provider = std::move(p); }
void setPlayHandler(std::function<void(const QString &)> h) { g_play = std::move(h); }
void catalogChanged() { dispatch_async(dispatch_get_main_queue(), ^{ refresh(); }); }
}

@interface OrielCarPlaySceneDelegate : UIResponder <CPTemplateApplicationSceneDelegate>
@end

@implementation OrielCarPlaySceneDelegate
- (void)templateApplicationScene:(CPTemplateApplicationScene *)scene didConnectInterfaceController:(CPInterfaceController *)controller
{
    g_controller = controller;
    g_continue = [[CPListTemplate alloc] initWithTitle:@"Continue" sections:@[]];
    g_library = [[CPListTemplate alloc] initWithTitle:@"Library" sections:@[]];
    g_continue.tabImage = [UIImage systemImageNamed:@"play.circle"];
    g_library.tabImage = [UIImage systemImageNamed:@"books.vertical"];
    CPTabBarTemplate *tabs = [[CPTabBarTemplate alloc] initWithTemplates:@[g_continue, g_library]];
    [controller setRootTemplate:tabs animated:NO completion:nil];
    refresh();
}
- (void)templateApplicationScene:(CPTemplateApplicationScene *)scene didDisconnectInterfaceController:(CPInterfaceController *)controller
{
    g_controller = nil; g_continue = nil; g_library = nil;
}
@end
