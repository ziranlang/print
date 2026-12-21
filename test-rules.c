#include "services.h"
#include "../json/host.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
void zx_print_prepare(ZxRuntime *, void *);

static ZxValue field(ZxRuntime *r, ZxValue v, const char *k) {
  return zx_get(r, v, zx_utf8(r, k));
}

void zx_pdf_prepare(ZxRuntime *, void *);

/* Replies are raw JSON data. A value with no RFC 8259 form is a defect in
 * this provider: fail with its name instead of dropping it. */
static ZxValue print_wire(ZxRuntime *r, ZxValue data) {
  ZiranJsonHostResult written = ziran_json_host_write(r, data);
  if (written.error) {
    zx_error("print JSON data: %s", written.error);
  }
  return written.value;
}

static ZxValue render(ZxRuntime *r, ZxValue request) {
  zx_set(r, request, zx_utf8(r, "op"), zx_utf8(r, "book"));
  return r->call_service(r, zx_utf8(r, "pdf"), print_wire(r, request));
}

int main(int argc, char **argv) {
  assert(argc == 2);
  ZxRuntime r = {0};
  zx_pdf_prepare(&r, NULL);
  zx_print_prepare(&r, NULL);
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
      "\"lines\":20,\"spacing\":14,\"columns\":\"notes_tasks\",\"notesShare\":0.6,"
      "\"body\":\"Morning walk along the quiet river before breakfast\","
      "\"notesLabel\":"
      "\"Notes\",\"tasksLabel\":\"Tasks\",\"tasks\":[{\"text\":\"Water the vegetable "
      "garden carefully\",\"checked\":"
      "true},{\"text\":\"Plant caf\\u00e9\\nBring "
      "seeds\",\"checked\":false}]}]}],\"layout\":{\"paper\":\"A5\","
      "\"landscape\":false,\"booklet\":false,\"staples\":false}}";
  ZxValue request = ziran_json_host_read(&r, zx_utf8(&r, json)).value;
  ZxValue key = zx_utf8(&r, "__ziranResource"), value = zx_number(id);
  zx_set(&r, request, zx_utf8(&r, "font"), zx_object(&r, &key, &value, 1));
  ZxValue reply = ziran_json_host_read(&r, render(&r, request)).value;
  char *path = zx_to_utf8(&r, field(&r, reply, "path"));
  assert(path && path[0] == '/');
  puts(path);
  ZxValue keys[] = {zx_utf8(&r, "op"), zx_utf8(&r, "files"), zx_utf8(&r, "title")};
  ZxValue fk[] = {zx_utf8(&r, "path"), zx_utf8(&r, "name")},
          fv[] = {zx_utf8(&r, path), zx_utf8(&r, "part_1/01_cover.pdf")};
  ZxValue item = zx_object(&r, fk, fv, 2), files = zx_array(&r, &item, 1);
  ZxValue values[] = {zx_utf8(&r, "collect"), files, zx_utf8(&r, "Garden")};
  ZxValue collect = zx_object(&r, keys, values, 3);
  reply = ziran_json_host_read(
              &r, r.call_service(&r, zx_utf8(&r, "print"), print_wire(&r, collect)))
              .value;
  char *directory = zx_to_utf8(&r, field(&r, reply, "path"));
  assert(directory && directory[0] == '/');
  char target[512];
  snprintf(target, sizeof target, "%s/part_1/01_cover.pdf", directory);
  FILE *copied = fopen(target, "rb");
  assert(copied);
  char signature[4];
  assert(fread(signature, 1, 4, copied) == 4 && !memcmp(signature, "%PDF", 4));
  fclose(copied);
  assert(access(path, R_OK) == 0);
  puts(directory);
  free(directory);
  zx_set(&r, item, zx_utf8(&r, "name"), zx_utf8(&r, "../escape.pdf"));
  reply = ziran_json_host_read(
              &r, r.call_service(&r, zx_utf8(&r, "print"), print_wire(&r, collect)))
              .value;
  assert(field(&r, reply, "error").type == ZX_STRING);
  free(path);
  zx_set(&r, request, zx_utf8(&r, "preview"), zx_boolean(1));
  ZxValue settings = field(&r, request, "layout");
  zx_set(&r, settings, zx_utf8(&r, "previewPaperColor"), zx_utf8(&r, "#ffff00"));
  reply = ziran_json_host_read(&r, render(&r, request)).value;
  ZxValue image = field(&r, reply, "image");
  assert(image.type == ZX_OBJECT);
  int preview = (int)field(&r, image, "__ziranResource").number;
  const ZxResource *resource = &r.program.resources[preview];
  assert(!strcmp(resource->mime, "image/png") && resource->length > 100);
  char preview_path[] = "/tmp/ziran-stock-XXXXXX.png";
  int fd = mkstemps(preview_path, 4);
  assert(fd >= 0);
  assert(write(fd, resource->bytes, resource->length) == (ssize_t)resource->length);
  close(fd);
  puts(preview_path);
  ZxValue pages = field(&r, request, "pages"),
          rules = field(&r, pages.heap->items[0], "rules");
  zx_set(&r, rules.heap->items[0], zx_utf8(&r, "lines"), zx_number(1e20));
  reply = ziran_json_host_read(&r, render(&r, request)).value;
  assert(field(&r, reply, "error").type == ZX_STRING);
  zx_set(&r, rules.heap->items[0], zx_utf8(&r, "lines"), zx_number(20));
  ZxValue tasks = field(&r, rules.heap->items[0], "tasks");
  char long_task[4096];
  memset(long_task, 'W', sizeof long_task - 1);
  long_task[sizeof long_task - 1] = 0;
  zx_set(&r, tasks.heap->items[0], zx_utf8(&r, "text"), zx_utf8(&r, long_task));
  reply = ziran_json_host_read(&r, render(&r, request)).value;
  assert(field(&r, reply, "error").type == ZX_STRING);
  zx_set(&r, tasks.heap->items[0], zx_utf8(&r, "text"), zx_utf8(&r, "Read"));
  zx_set(&r, tasks.heap->items[1], zx_utf8(&r, "text"), zx_utf8(&r, "Walk"));
  zx_set(&r, rules.heap->items[0], zx_utf8(&r, "notesLabel"), zx_utf8(&r, long_task));
  reply = ziran_json_host_read(&r, render(&r, request)).value;
  assert(field(&r, reply, "error").type == ZX_STRING);
  zx_dispose(&r);
  return 0;
}
