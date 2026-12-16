#include "zx/json.h"
#include "zx/runtime.h"

#ifdef __EMSCRIPTEN__
#include "platform/web/service.h"

extern int zx_print_preview(const char *path, const char *title);
#else
#include "services.h"
#include <spawn.h>
#include <sys/wait.h>

extern char **environ;
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "book.h"

/*
 * Printing: sends a PDF the app made to the system's
 * default printer. On Linux the native `print` service hands it to CUPS
 * with `lp`.
 */

static ZxValue field(ZxRuntime *runtime, ZxValue value, const char *name) {
  return value.type == ZX_OBJECT ? zx_get(runtime, value, zx_utf8(runtime, name))
                                 : zx_void();
}

/* A copy of a string value as UTF-8 with no control bytes, or NULL. */
static char *text(ZxValue value, size_t limit) {
  if (value.type != ZX_STRING || value.heap->length > limit) {
    return NULL;
  }
  char *out = malloc(value.heap->length * 3 + 1);
  size_t at = 0;
  for (size_t i = 0; out && i < value.heap->length; i++) {
    unsigned code = value.heap->text[i];
    if (code < 32 || code == 127 || (code >= 0xd800 && code < 0xe000)) {
      free(out);
      return NULL;
    }
    if (code < 0x80) {
      out[at++] = (char)code;
    } else if (code < 0x800) {
      out[at++] = (char)(0xc0 | code >> 6);
      out[at++] = (char)(0x80 | (code & 63));
    } else {
      out[at++] = (char)(0xe0 | code >> 12);
      out[at++] = (char)(0x80 | ((code >> 6) & 63));
      out[at++] = (char)(0x80 | (code & 63));
    }
  }
  if (out) {
    out[at] = 0;
  }
  return out;
}

static int pdf(const char *path) {
  size_t length = strlen(path);
  FILE *file = path[0] == '/' && length > 4 && !strcmp(path + length - 4, ".pdf")
                   ? fopen(path, "rb")
                   : NULL;
  char head[5] = {0};
  int ok = file && fread(head, 1, 4, file) == 4 && !memcmp(head, "%PDF", 4);
  if (file) {
    fclose(file);
  }
  return ok;
}

static ZxValue call(ZxRuntime *runtime, void *state, ZxValue input) {
  (void)state;
  ZxValue request = field(runtime, zx_json_parse(runtime, input, 1), "value");
  ZxValue op = field(runtime, request, "op");
  if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'b' &&
      op.heap->text[1] == 'o' && op.heap->text[2] == 'o' && op.heap->text[3] == 'k') {
    return zx_print_book(runtime, request);
  }
  static const char name[] = "print";
  int known = op.type == ZX_STRING && op.heap->length == sizeof name - 1;
  for (size_t i = 0; known && i < sizeof name - 1; i++) {
    known = op.heap->text[i] == (unsigned char)name[i];
  }
  if (!known) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  char *path = text(field(runtime, request, "path"), 4096);
  char *title = text(field(runtime, request, "title"), 200);
  const char *reply = "{\"printed\":false}";
  if (path && title && pdf(path)) {
#ifdef __EMSCRIPTEN__
    if (zx_print_preview(path, title)) {
      reply = "{\"printed\":true,\"preview\":true}";
    }
#else
    char *arguments[26] = {"lp", "-t", title};
    size_t count = 3;
    ZxValue layout = field(runtime, request, "layout");
    if (layout.type == ZX_OBJECT) {
      ZxValue paper = field(runtime, layout, "paper");
      ZxValue pair = field(runtime, layout, "booklet");
      int small = paper.type == ZX_STRING && paper.heap->length == 2 &&
                  paper.heap->text[0] == 'A' && paper.heap->text[1] == '5';
      int booklet = small && pair.type == ZX_BOOLEAN && pair.number;
      arguments[count++] = "-o";
      arguments[count++] = small && !booklet ? "media=A5" : "media=A4";
      arguments[count++] = "-o";
      arguments[count++] = "print-scaling=none";
      ZxValue simplex = field(runtime, layout, "simplex");
      if (simplex.type == ZX_BOOLEAN && simplex.number) {
        arguments[count++] = "-n";
        arguments[count++] = "1";
        arguments[count++] = "-o";
        arguments[count++] = "sides=one-sided";
        arguments[count++] = "-o";
        arguments[count++] = "number-up=1";
        arguments[count++] = "-o";
        arguments[count++] = "outputorder=normal";
        arguments[count++] = "-o";
        arguments[count++] = "fit-to-page=false";
        arguments[count++] = "-o";
        arguments[count++] = "print-blank-pages=true";
      } else if (booklet) {
        arguments[count++] = "-o";
        arguments[count++] = "sides=two-sided-short-edge";
      }
    }
    arguments[count++] = "--";
    arguments[count++] = path;
    pid_t child;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", 1, 0);
    posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", 1, 0);
    int status;
    if (!posix_spawnp(&child, "lp", &actions, NULL, arguments, environ) &&
        waitpid(child, &status, 0) == child && WIFEXITED(status) &&
        WEXITSTATUS(status) == 0) {
      reply = "{\"printed\":true}";
    }
    posix_spawn_file_actions_destroy(&actions);
#endif
  }
  free(path);
  free(title);
  return zx_utf8(runtime, reply);
}

#ifdef __EMSCRIPTEN__
static ptrdiff_t call_web(void *state, ptrdiff_t length, const uint16_t **response) {
  ZxRuntime *runtime = state;
  if (length < 0 || length > 32768) {
    return -1;
  }
  uint16_t *request = malloc((length + 1) * sizeof *request);
  if (!request) {
    return -1;
  }
  zx_web_request_units(0, length, request);
  ZxValue input = zx_string(runtime, request, length);
  free(request);
  ZxValue reply = call(runtime, NULL, input);
  *response = reply.heap->text;
  return reply.heap->length;
}
#endif

void zx_print_prepare(ZxRuntime *runtime, void *platform) {
  (void)platform;
#ifdef __EMSCRIPTEN__
  zx_web_register_service("print", call_web, NULL, runtime);
#else
  zx_register_service(runtime, "print", call, NULL, NULL);
#endif
}
