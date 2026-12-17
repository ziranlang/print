#include "book.h"
#include "zx/json.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ZxValue field(ZxRuntime *r, ZxValue v, const char *k) {
  return zx_get(r, v, zx_utf8(r, k));
}

int main(int argc, char **argv) {
  assert(argc == 2);
  ZxRuntime r = {0};
  FILE *file = fopen(argv[1], "rb");
  assert(file);
  fseek(file, 0, SEEK_END);
  long length = ftell(file);
  rewind(file);
  unsigned char *font = malloc(length);
  assert(font && fread(font, 1, length, file) == (size_t)length);
  fclose(file);
  uint32_t id = zx_resource_append(&r, "font/otf", font, length);
  const char *json =
      "{\"pages\":[{\"caption\":\"\",\"rules\":[{\"x\":14,\"y\":12,\"width\":122.5,"
      "\"height\":190,\"heading\":\"Garden\",\"date\":\"2026-12-16\",\"moon\":0.25,"
      "\"lines\":20,\"columns\":\"notes_tasks\",\"notesShare\":0.6,\"notesLabel\":"
      "\"Notes\",\"tasksLabel\":\"Tasks\",\"tasks\":[{\"text\":\"Water\",\"checked\":"
      "true},{\"text\":\"Plant\",\"checked\":false}]}]}],\"layout\":{\"paper\":\"A5\","
      "\"landscape\":false,\"booklet\":false,\"staples\":false}}";
  ZxValue request = field(&r, zx_json_parse(&r, zx_utf8(&r, json), 1), "value");
  ZxValue key = zx_utf8(&r, "__ziranResource"), value = zx_number(id);
  zx_set(&r, request, zx_utf8(&r, "font"), zx_object(&r, &key, &value, 1));
  ZxValue reply = field(&r, zx_json_parse(&r, zx_print_book(&r, request), 1), "value");
  char *path = zx_to_utf8(&r, field(&r, reply, "path"));
  assert(path && path[0] == '/');
  puts(path);
  free(path);
  zx_set(&r, request, zx_utf8(&r, "preview"), zx_boolean(1));
  reply = field(&r, zx_json_parse(&r, zx_print_book(&r, request), 1), "value");
  ZxValue image = field(&r, reply, "image");
  assert(image.type == ZX_OBJECT);
  int preview = (int)field(&r, image, "__ziranResource").number;
  const ZxResource *resource = &r.program.resources[preview];
  assert(!strcmp(resource->mime, "image/png") && resource->length > 100);
  ZxValue pages = field(&r, request, "pages"),
          rules = field(&r, pages.heap->items[0], "rules");
  zx_set(&r, rules.heap->items[0], zx_utf8(&r, "lines"), zx_number(1e20));
  reply = field(&r, zx_json_parse(&r, zx_print_book(&r, request), 1), "value");
  assert(field(&r, reply, "error").type == ZX_STRING);
  zx_dispose(&r);
  return 0;
}
