// Exercise the controller's real model and filter without opening any window
// or constructing its custom cells.
@interface workspace_chooser_test_panel : NSObject {
@public
    int orderOutCalls;
}
@end
@implementation workspace_chooser_test_panel
- (BOOL)isVisible { return YES; }
- (BOOL)visible { return YES; }
- (void)close {}
- (void)orderOut:(id)sender { (void)sender; ++orderOutCalls; }
@end

@interface workspace_chooser_test_table : NSObject {
@public
    NSInteger selected;
}
@end
@implementation workspace_chooser_test_table
- (NSInteger)selectedRow { return selected; }
- (void)reloadData {}
@end

@interface workspace_chooser_refresh_probe : command_palette_controller {
@public
    int resizeCalls;
    command_palette_space_item *first, *second;
}
- (void)openTestList;
- (NSUInteger)shownCount;
- (NSString *)queryText;
- (native_palette_item *)selection;
- (int)orderOutCalls;
@end

@implementation workspace_chooser_refresh_probe
- (void)openTestList
{
    _panel = (command_palette_panel *)[[workspace_chooser_test_panel alloc] init];
    _tableView = (NSTableView *)[[workspace_chooser_test_table alloc] init];
    _searchField = [[NSSearchField alloc] initWithFrame:NSZeroRect];
    _content = COMMAND_PALETTE_CONTENT_SPACES;
    _state = COMMAND_PALETTE_VIEW_LIST;
    first = [command_palette_space_item itemWithTitle:@"Old label" detail:@"" category:@"" symbolName:@"" kind:NATIVE_PALETTE_ITEM_SPACE];
    first.spaceID = first.representedValue = 1;
    first.spaceIndex = 1;
    second = [command_palette_space_item itemWithTitle:@"Team notes" detail:@"" category:@"" symbolName:@"" kind:NATIVE_PALETTE_ITEM_SPACE];
    second.spaceID = second.representedValue = 25;
    second.spaceIndex = 2;
    [_spaceItems addObject:first];
    [_spaceItems addObject:second];
    _searchField.stringValue = @"team";
    [self filterActions];
}
- (void)selectPaletteRow:(NSInteger)row { ((workspace_chooser_test_table *)_tableView)->selected = row; }
- (void)ensurePaletteRowVisible:(NSInteger)row { (void)row; }
- (void)resizePanelForState { ++resizeCalls; }
- (NSUInteger)shownCount { return _filteredActions.count; }
- (NSString *)queryText { return _searchField.stringValue; }
- (native_palette_item *)selection
{
    NSInteger row = _tableView.selectedRow;
    return row < 0 ? nil : _filteredActions[row];
}
- (int)orderOutCalls { return ((workspace_chooser_test_panel *)_panel)->orderOutCalls; }
- (void)dealloc
{
    [_tableView release];
    [_searchField release];
    [super dealloc];
}
@end

TEST_FUNC(workspace_chooser_refreshes_labels_without_reopening, {
    @autoreleasepool {
        workspace_chooser_refresh_probe *probe = [[workspace_chooser_refresh_probe alloc] init];
        [probe openTestList];
        TEST_CHECK((int)[probe shownCount], 1);
        TEST_CHECK([probe selection] == probe->second, true);
        [probe refreshSpaceLabel:@"Team work" forSpace:1 displaced:0];
        TEST_CHECK((int)[probe shownCount], 2);
        TEST_CHECK([probe->first.title isEqualToString:@"Team work"], true);
        TEST_CHECK([probe selection] == probe->second, true);
        TEST_CHECK([[probe queryText] isEqualToString:@"team"], true);
        TEST_CHECK(probe->resizeCalls, 1);
        [probe refreshSpaceLabel:@"Team notes" forSpace:1 displaced:25];
        TEST_CHECK((int)[probe shownCount], 1);
        TEST_CHECK([probe->second.title isEqualToString:@"Space 2"], true);
        TEST_CHECK([probe selection] == probe->first, true);
        [probe showRenameSuccess]; // Late rename completion cannot dismiss the chooser.
        TEST_CHECK([probe orderOutCalls], 0);
        [probe release];
    }
})
