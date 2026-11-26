#include "src/br_ui.h"
#define BRUI_IMPLEMENTATION
#include <brui.h>

bool dd = false;
brui_window_t uiw = { 0 };
void test_menu(void) {
  brui_push();
    if (brui_dropdown(&dd, BR_STRL("Test"))) {
      brui_dropdown_itemf(1, "1 Test");
      brui_dropdown_itemf(2, "2 Test");
      brui_dropdown_end();
    }
    brui_textf("Hello");
    brui_textf("Hello");
    brui_textf("Hello");
    brui_textf("Hello");
    brui_textf("Hello");
    if (brui_button(BR_STRL("Hello"))) {
      uiw.theme.font_size += 1;
    }
    brui_textf("Hello");
  brui_pop();
}

int main(void) {
  brui_window_init(&uiw);
  int res_handle = brui_resizable_new(&uiw.resizables, BR_EXTENT(100, 100, 500, 500), 0);
  while(true) {
    while (brui_event_next(&uiw).kind != brpl_event_frame_next);
    brui_frame_start(&uiw);
      test_menu();
//      brui_resizable_push(res_handle);
//        test_menu();
//      brui_resizable_pop();
    brui_frame_end(&uiw);
  }
  return 0;
}

// gcc -g tests/test_dropdown.c -Iinclude -I. -o bin/test_dropdown -lm && gdb bin/test_dropdown
