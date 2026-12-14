#define NAXUI_MACOS_TEST_CONTROL
#include "../../../native/macos.m"
#include <assert.h>

static void publish(NSString *child) {
    NSString *json = [NSString stringWithFormat:
        @"{\"path\":\"0\",\"role\":\"group\",\"label\":\"Panel\",\"children\":[%@]}", child];
    nu_set_a11y_json(json.UTF8String);
}

// Exercise the native publication API in both directions across a popup/JSON
// transition. A rebuilt element is the reference for AppKit's derived geometry.
static void records(const char *label, int length, int y) {
    nu_ax_record_t root = {.path="0", .path_len=1, .role="group", .role_len=5,
                           .w=320, .h=200, .enabled=true};
    nu_ax_record(&root, 0);
    nu_ax_record_t text = {.path="0.0", .path_len=3, .role="text", .role_len=4,
                           .x=8, .y=y, .w=100, .h=20, .enabled=true,
                           .label=label, .label_len=length};
    nu_ax_record(&text, 1);
    nu_ax_commit();
}

static void check_records(void) {
    records("A", 1, 8);
    NaxA11yElement *first = g_view.accessibilityChildren[0];
    const char label[] = "B\0中";
    records(label, sizeof(label) - 1, 28);
    assert(g_view.accessibilityChildren[0] == first && nui_active_context().axLayoutHashStale);
    NSString *expected = [[NSString alloc] initWithBytes:label length:sizeof(label)-1 encoding:NSUTF8StringEncoding];
    assert([first.accessibilityLabel isEqual:expected]);
    NSData *data = [nui_test_a11y_json() dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary *wire = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    assert([wire[@"children"][0][@"label"] isEqual:expected]);
    NSPoint activation = first.accessibilityActivationPoint;
    NSRect screen = first.accessibilityFrame, relative = first.accessibilityFrameInParentSpace;
    publish(@"");
    records(label, sizeof(label)-1, 28);
    NaxA11yElement *fresh = g_view.accessibilityChildren[0];
    assert(fresh != first && NSEqualRects(fresh.accessibilityFrame, screen));
    assert(NSEqualRects(fresh.accessibilityFrameInParentSpace, relative));
    assert(NSEqualPoints(fresh.accessibilityActivationPoint, activation));
}

// The same leaf moves with its parent and then survives a sibling being added.
// Record the externally visible geometry relative to the window so the two
// implementations can be compared across launches at different screen origins.
static void check_scrolling_geometry(void) {
    NaxA11yElement *first = nil;
    for (int step = 0; step < 4; ++step) {
        int y = 62 - step * 8;
        nu_ax_record_t root = {.path="0", .path_len=1, .role="group", .role_len=5,
                               .w=320, .h=200, .enabled=true};
        nu_ax_record_t row = {.path="0.0", .path_len=3, .role="listitem", .role_len=8,
                              .x=10, .y=y, .w=180, .h=40, .enabled=true};
        nu_ax_record_t leaf = {.path="0.0.0", .path_len=5, .role="text", .role_len=4,
                               .x=15, .y=y+4, .w=75, .h=16, .enabled=true};
        nu_ax_record(&root, 0);
        nu_ax_record(&row, 1);
        nu_ax_record(&leaf, 2);
        if (step == 2) {
            leaf.path = "0.0.1";
            leaf.x += 80;
            nu_ax_record(&leaf, 2);
        }
        nu_ax_commit();
        NaxA11yElement *parent = g_view.accessibilityChildren[0];
        NaxA11yElement *child = parent.accessibilityChildren[0];
        assert(parent.accessibilityChildren.count == (step == 2 ? 2 : 1));
        if (!step) first = child;
        assert(first == child);
        NSRect relative = child.accessibilityFrameInParentSpace;
        NSRect frame = child.accessibilityFrame;
        NSPoint point = child.accessibilityActivationPoint;
        assert(NSEqualPoints(point, NSMakePoint(NSMidX(frame), NSMidY(frame))));
        NSPoint origin = g_view.window.frame.origin;
        printf("AX_GEOMETRY %d relative=%s frame=%s activation=%s\n", step,
               NSStringFromRect(relative).UTF8String,
               NSStringFromRect(NSOffsetRect(frame, -origin.x, -origin.y)).UTF8String,
               NSStringFromPoint(NSMakePoint(point.x-origin.x, point.y-origin.y)).UTF8String);
    }
}

int main(void) {
    @autoreleasepool {
        assert(nu_open(320, 200, "Accessibility updates"));
        publish(@"{\"path\":\"0.0\",\"role\":\"text\",\"label\":\"first\",\"_naxPassive\":true,"
                "\"x\":8,\"y\":10,\"w\":100,\"h\":18,\"children\":[]}");
        NaxA11yElement *original = g_view.accessibilityChildren[0];
        assert([original.accessibilityLabel isEqual:@"first"]);
        NSData *data = [nui_test_a11y_json() dataUsingEncoding:NSUTF8StringEncoding];
        NSDictionary *saved = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
        NSDictionary *label = saved[@"children"][0];
        assert([label[@"enabled"] isEqual:@YES] && [label[@"checked"] isEqual:@NO]);
        assert(label[@"_naxPassive"] == nil);

        NSString *next = @"{\"path\":\"0.0\",\"role\":\"text\",\"label\":\"第二行\",\"hint\":\"help\","
            "\"enabled\":false,\"x\":30,\"y\":40,\"w\":90,\"h\":20,\"children\":[]}";
        publish(next);
        assert(original == g_view.accessibilityChildren[0]);
        assert([original.accessibilityLabel isEqual:@"第二行"] && [original.accessibilityHelp isEqual:@"help"]);
        assert(!original.isAccessibilityEnabled);
        NSRect screen = original.accessibilityFrame, relative = original.accessibilityFrameInParentSpace;
        NSPoint activation = original.accessibilityActivationPoint;
        publish(@"");
        assert(g_view.accessibilityChildren.count == 0);
        publish(next);
        NaxA11yElement *fresh = g_view.accessibilityChildren[0];
        assert(fresh != original && NSEqualRects(fresh.accessibilityFrame, screen));
        assert(NSEqualRects(fresh.accessibilityFrameInParentSpace, relative));
        assert(NSEqualPoints(fresh.accessibilityActivationPoint, activation));

        publish(@"{\"path\":\"0.0\",\"role\":\"textbox\",\"label\":\"name\",\"value\":\"abc\","
                "\"focused\":true,\"selectionStart\":1,\"selectionEnd\":2,\"children\":[]}");
        NSAccessibilityElement *input = g_view.accessibilityChildren[0];
        assert(input != fresh && [input.accessibilityRole isEqual:NSAccessibilityTextFieldRole]);
        assert(g_view.accessibilityFocusedUIElement == input);
        assert(NSEqualRanges(input.accessibilitySelectedTextRange, NSMakeRange(1, 1)));
        publish(@"{\"path\":\"0.0\",\"role\":\"listitem\",\"selected\":true,\"children\":[]}");
        NSAccessibilityElement *row = g_view.accessibilityChildren[0];
        assert(row != input && row.isAccessibilitySelected);
        publish(@"{\"path\":\"0.0\",\"role\":\"listitem\",\"selected\":false,\"children\":[]}");
        assert(row == g_view.accessibilityChildren[0] && !row.isAccessibilitySelected);
        assert(nu_window_open(1, 180, 100, "Other window"));
        publish(next);
        assert(g_view.accessibilityChildren[0] != fresh && !g_view.accessibilityFocusedUIElement);
        assert(nu_select_window(0) && g_view.accessibilityChildren[0] == row);
        check_records();
        check_scrolling_geometry();
        nu_close();
        puts("PASS passive identity, compact defaults, changed label/help/bounds, removal, role, selection and window isolation");
    }
    return 0;
}
