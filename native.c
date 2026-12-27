#include "table.h"
#include "zx/runtime.h"

#ifdef __EMSCRIPTEN__
#include "platform/web/service.h"

extern int zx_print_preview(const char *path, const char *title);
#else
#include "services.h"
#include "../pdf/export.h"
#include <spawn.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

extern char **environ;
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int equal(ZxValue value, const char *s) {
  if (value.type != ZX_STRING || value.heap->length != strlen(s)) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (value.heap->text[i] != (unsigned char)s[i]) {
      return 0;
    }
  }
  return 1;
}
#ifndef __EMSCRIPTEN__
static int relative_name(const char *name) {
  size_t n = strlen(name), segment = 0;
  int levels = 0;
  if (!n || n > 200 || name[0] == '/' || name[n - 1] == '/') {
    return 0;
  }
  for (size_t i = 0; i <= n; i++) {
    unsigned char c = name[i];
    if (c == '/' || c == 0) {
      if (!segment || segment > 64 || (segment == 1 && name[i - 1] == '.') ||
          (segment == 2 && name[i - 1] == '.' && name[i - 2] == '.') || ++levels > 8) {
        return 0;
      }
      segment = 0;
    } else {
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) {
        return 0;
      }
      segment++;
    }
  }
  return n > 4 && !strcmp(name + n - 4, ".pdf");
}

static int copy_pdf(const char *source, char *target) {
  for (char *p = target + 1; *p; p++) {
    if (*p == '/') {
      *p = 0;
      int ok = mkdir(target, 0700) == 0 || errno == EEXIST;
      *p = '/';
      if (!ok) {
        return 0;
      }
    }
  }
  int in = open(source, O_RDONLY),
      out = in >= 0 ? open(target, O_WRONLY | O_CREAT | O_EXCL, 0600) : -1;
  int ok = in >= 0 && out >= 0;
  unsigned char buffer[65536];
  ssize_t n;
  while (ok && (n = read(in, buffer, sizeof buffer)) != 0) {
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      ok = 0;
      break;
    }
    ssize_t at = 0;
    while (at < n) {
      ssize_t written = write(out, buffer + at, (size_t)(n - at));
      if (written < 0 && errno == EINTR) {
        continue;
      }
      if (written <= 0) {
        ok = 0;
        break;
      }
      at += written;
    }
  }
  if (in >= 0) {
    close(in);
  }
  if (out >= 0 && close(out) != 0) {
    ok = 0;
  }
  if (!ok) {
    unlink(target);
  }
  return ok;
}

/* Replies are raw JSON data. A value with no RFC 8259 form is a defect in
 * this provider: fail with its name instead of dropping it. */
static ZxValue print_wire(ZxRuntime *r, ZxValue data) {
  ZiranJsonHostResult written = ziran_json_host_write(r, data);
  if (written.error) {
    zx_error("print JSON data: %s", written.error);
  }
  return written.value;
}

static ZxValue collect(ZxRuntime *r, ZxValue request) {
  ZxValue files = field(r, request, "files");
  if (files.type != ZX_ARRAY || !files.heap->length || files.heap->length > 2048) {
    return zx_utf8(r, "{\"error\":\"files\"}");
  }
  char *directory = zx_pdf_export_template("ziran-print-XXXXXX");
  if (!directory || !mkdtemp(directory)) {
    g_free(directory);
    return zx_utf8(r, "{\"error\":\"directory\"}");
  }
  char **targets = calloc(files.heap->length, sizeof *targets);
  int ok = targets != NULL;
  for (size_t i = 0; ok && i < files.heap->length; i++) {
    char *source = text(field(r, files.heap->items[i], "path"), 4096),
         *name = text(field(r, files.heap->items[i], "name"), 200);
    if (!source || !name || !pdf(source) || !relative_name(name)) {
      ok = 0;
    }
    if (ok) {
      targets[i] = malloc(strlen(directory) + strlen(name) + 2);
      if (!targets[i]) {
        ok = 0;
      }
    }
    if (ok) {
      sprintf(targets[i], "%s/%s", directory, name);
      ok = copy_pdf(source, targets[i]);
    }
    free(source);
    free(name);
  }
  for (size_t i = 0; targets && i < files.heap->length; i++) {
    if (targets[i]) {
      if (!ok) {
        unlink(targets[i]);
        for (char *p = targets[i] + strlen(targets[i]);
             p > targets[i] + strlen(directory); p--) {
          if (*p == '/') {
            *p = 0;
            rmdir(targets[i]);
          }
        }
      }
      free(targets[i]);
    }
  }
  free(targets);
  if (!ok) {
    rmdir(directory);
    g_free(directory);
    return zx_utf8(r, "{\"error\":\"files\"}");
  }
  ZxValue k = zx_utf8(r, "path"), v = zx_utf8(r, directory);
  g_free(directory);
  return print_wire(r, zx_object(r, &k, &v, 1));
}

static ZxValue open_pdf(ZxRuntime *r, ZxValue request) {
  char *path = text(field(r, request, "path"), 4096);
  struct stat st;
  int ok = 0;
  if (path && path[0] == '/' && !stat(path, &st) &&
      (S_ISDIR(st.st_mode) || pdf(path))) {
    char *arguments[] = {"gio", "open", path, NULL};
    pid_t child;
    int status;
    ok = !posix_spawnp(&child, "gio", NULL, NULL, arguments, environ) &&
         waitpid(child, &status, 0) == child && WIFEXITED(status) &&
         WEXITSTATUS(status) == 0;
  }
  free(path);
  return zx_utf8(r, ok ? "{\"opened\":true}" : "{\"opened\":false}");
}
#endif
#ifdef __EMSCRIPTEN__
extern int zx_print_table(const uint16_t *plan, size_t length);
static int table_dialog(ZxRuntime *r, ZxValue plan) {
  ZiranJsonHostResult wire = ziran_json_host_write(r, plan);
  return !wire.error && zx_print_table(wire.value.heap->text, wire.value.heap->length);
}
#else
#include "table-gtk.h"
#endif

static ZxValue call(ZxRuntime *runtime, void *state, ZxValue input) {
  (void)state;
  if (input.type != ZX_STRING || input.heap->length > TABLE_LIMIT) {
    return zx_utf8(runtime, "{\"error\":\"request\"}");
  }
  ZxValue request = ziran_json_host_read(runtime, input).value;
  ZxValue op = field(runtime, request, "op");
  if (equal(op, "table")) {
    ZxValue plan = table_plan(runtime, request);
    int opened = plan.type == ZX_OBJECT && table_dialog(runtime, plan);
    return zx_utf8(runtime, opened ? "{\"opened\":true}" : "{\"opened\":false}");
  }
#ifndef __EMSCRIPTEN__
  if (equal(op, "collect")) {
    return collect(runtime, request);
  }
  if (equal(op, "open")) {
    return open_pdf(runtime, request);
  }
#endif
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
  if (length < 0 || length > TABLE_LIMIT) {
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
