#include "native.c"
#include <assert.h>
#include <cairo-pdf.h>

int main(int argc, char **argv) {
  assert(argc == 2);
  ZxRuntime runtime = {0}, *r = &runtime;
  ZxValue request =
      ziran_json_host_read(
          r, zx_utf8(r, "{\"title\":\"Synthetic\",\"preview\":true,\"lines\":[]}"))
          .value;
  assert(table_plan(r, request).type == ZX_VOID);
  ZxValue rows = field(r, request, "lines");
  for (int i = 0; i < 43; ++i) {
    ZxValue row = zx_array(r, NULL, 0);
    for (int j = 0; j < 7; ++j) {
      char text[32];
      snprintf(text, sizeof text, "Café %d,%d", i, j);
      zx_array_push(r, row, zx_utf8(r, text));
    }
    zx_array_push(r, rows, row);
  }
  ZxValue plan = table_plan(r, request);
  ZxValue pages = field(r, plan, "pages");
  assert(pages.type == ZX_ARRAY && pages.heap->length == 4);
  assert(!ziran_json_host_write(r, plan).error);
  cairo_surface_t *surface =
      cairo_pdf_surface_create(argv[1], TABLE_WIDTH, TABLE_HEIGHT);
  cairo_t *cr = cairo_create(surface);
  int seen[43][7] = {0};
  for (int i = 0; i < 4; ++i) {
    ZxValue page = pages.heap->items[i];
    for (size_t j = 6; j < page.heap->length; j += 6) {
      ZxValue *box = page.heap->items + j;
      assert(box[0].number + box[2].number <= TABLE_WIDTH - 27);
      assert(box[1].number + box[3].number <= TABLE_HEIGHT - 27);
      int row, col;
      assert(sscanf(zx_to_utf8(r, box[5]), "Café %d,%d", &row, &col) == 2);
      assert(row / 42 * 2 + col / 6 == i);
      ++seen[row][col];
    }
    draw_table_page(cr, page);
    cairo_show_page(cr);
  }
  cairo_destroy(cr);
  cairo_surface_finish(surface);
  assert(cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS);
  cairo_surface_destroy(surface);
  for (int i = 0; i < 43; ++i) {
    for (int j = 0; j < 7; ++j) {
      assert(seen[i][j] == 1);
    }
  }
  zx_array_push(r, rows, zx_array(r, NULL, 0));
  assert(table_plan(r, request).type == ZX_VOID);
  ZxValue wide = zx_array(r, NULL, 0);
  ZxValue empty = zx_utf8(r, "");
  for (int i = 0; i < 3073; ++i) {
    zx_array_push(r, wide, empty);
  }
  rows = zx_array(r, &wide, 1);
  zx_set(r, request, zx_utf8(r, "lines"), rows);
  assert(table_plan(r, request).type == ZX_VOID); /* 513 horizontal pages */
  for (int i = 1; i < 33; ++i) {
    zx_array_push(r, rows, wide);
  }
  assert(table_plan(r, request).type == ZX_VOID); /* over 100,000 cells */
  ZxValue line = zx_utf8(r, "two\nlines");
  ZxValue row = zx_array(r, &line, 1);
  zx_set(r, request, zx_utf8(r, "lines"), zx_array(r, &row, 1));
  zx_set(r, request, zx_utf8(r, "preview"), zx_boolean(0));
  plan = table_plan(r, request);
  assert(!field(r, plan, "preview").number);
  ZxValue normalized = field(r, plan, "pages").heap->items[0].heap->items[11];
  assert(equal(normalized, "two lines") && equal(line, "two\nlines"));
  zx_set(r, request, zx_utf8(r, "title"), line);
  assert(table_plan(r, request).type == ZX_VOID);
  puts("Table pagination, Unicode, bounds and headless PDF painting passed");
}
