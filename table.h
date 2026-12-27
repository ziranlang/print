#ifndef ZIRAN_PRINT_TABLE_H
#define ZIRAN_PRINT_TABLE_H
#include "../json/host.h"

/* Fixed A4 point coordinates. Each page is a packed list of drawing commands
 * [left, top, width, height, font size, text]. Title comes first, without a
 * border. Split both axes before painting so hosts never paginate cell data. */
enum { TABLE_WIDTH = 595, TABLE_HEIGHT = 842, TABLE_LIMIT = 4 * 1024 * 1024 };

static void table_box(ZxRuntime *r, ZxValue page, int x, int y, int w, int h, int size,
                      ZxValue text) {
  zx_array_push(r, page, zx_number(x));
  zx_array_push(r, page, zx_number(y));
  zx_array_push(r, page, zx_number(w));
  zx_array_push(r, page, zx_number(h));
  zx_array_push(r, page, zx_number(size));
  zx_array_push(r, page, text);
}

/* Keep one display line on all painters
 * and reject unpaired UTF-16 before passing strings to native font APIs. */
static int table_text(ZxRuntime *r, ZxValue value, ZxValue *cell) {
  int copied = 0;
  for (size_t i = 0; i < value.heap->length; ++i) {
    unsigned c = value.heap->text[i];
    if (c < 32 || c == 127 || c == 0x2028 || c == 0x2029) {
      if (!cell) {
        return 0;
      }
      if (!copied) {
        *cell = value = zx_string(r, value.heap->text, value.heap->length);
        copied = 1;
      }
      value.heap->text[i] = ' ';
    } else if (c >= 0xd800 && c <= 0xdfff) {
      if (c >= 0xdc00 || ++i == value.heap->length || value.heap->text[i] < 0xdc00 ||
          value.heap->text[i] > 0xdfff) {
        return 0;
      }
    }
  }
  return 1;
}

static ZxValue table_plan(ZxRuntime *r, ZxValue request) {
  ZxValue title = zx_get(r, request, zx_utf8(r, "title"));
  ZxValue lines = zx_get(r, request, zx_utf8(r, "lines"));
  ZxValue preview = zx_get(r, request, zx_utf8(r, "preview"));
  if (title.type != ZX_STRING || !title.heap->length || title.heap->length > 200 ||
      preview.type != ZX_BOOLEAN || lines.type != ZX_ARRAY || !lines.heap->length ||
      lines.heap->length > 100000) {
    return zx_void();
  }
  if (!table_text(r, title, NULL)) {
    return zx_void();
  }
  int rows = lines.heap->length, cols = 0;
  size_t units = 0;
  for (int i = 0; i < rows; ++i) {
    ZxValue row = lines.heap->items[i];
    if (row.type != ZX_ARRAY || !row.heap->length ||
        row.heap->length > 100000u / rows || (i && row.heap->length != (size_t)cols)) {
      return zx_void();
    }
    cols = row.heap->length;
    for (int j = 0; j < cols; ++j) {
      ZxValue cell = row.heap->items[j];
      if (cell.type != ZX_STRING || (units += cell.heap->length) > 1000000 ||
          !table_text(r, cell, &row.heap->items[j])) {
        return zx_void();
      }
    }
  }

  enum { across = 6, down = 42, usable = TABLE_WIDTH - 54 };

  if (((rows + down - 1) / down) * ((cols + across - 1) / across) > 512) {
    return zx_void();
  }
  ZxValue pages = zx_array(r, NULL, 0);
  int width = usable / (cols < across ? cols : across);
  for (int top = 0; top < rows; top += down) {
    for (int left = 0; left < cols; left += across) {
      ZxValue page = zx_array(r, NULL, 0);
      table_box(r, page, 27, 27, usable, 26, 14, title);
      for (int i = top; i < rows && i < top + down; ++i) {
        ZxValue row = lines.heap->items[i];
        for (int j = left; j < cols && j < left + across; ++j) {
          table_box(r, page, 27 + (j - left) * width, 56 + (i - top) * 18, width, 18,
                    10, row.heap->items[j]);
        }
      }
      zx_array_push(r, pages, page);
    }
  }
  ZxValue keys[] = {zx_utf8(r, "op"),    zx_utf8(r, "width"),   zx_utf8(r, "height"),
                    zx_utf8(r, "pages"), zx_utf8(r, "preview"), zx_utf8(r, "title")};
  ZxValue values[] = {zx_utf8(r, "table"),
                      zx_number(TABLE_WIDTH),
                      zx_number(TABLE_HEIGHT),
                      pages,
                      preview,
                      title};
  return zx_object(r, keys, values, 6);
}
#endif
