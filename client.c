#include "zx/json.h"

static ZxValue request_print(ZxRuntime *r, const ZxValue *args, size_t count) {
  if (count != 3) {
    return zx_void();
  }
  ZxValue keys[] = {zx_utf8(r, "op"), zx_utf8(r, "path"), zx_utf8(r, "title")};
  ZxValue values[] = {zx_utf8(r, "print"), zx_lua_text(r, args[1]),
                      zx_lua_text(r, args[2])};
  ZxValue wire = zx_json_stringify(r, zx_object(r, keys, values, 3));
  ZxValue reply = zx_call(r, args[0], &wire, 1);
  if (reply.type != ZX_STRING) {
    return zx_void();
  }
  ZxValue parsed = zx_json_parse(r, reply, 1);
  ZxValue value = zx_get(r, parsed, zx_utf8(r, "value"));
  if (value.type != ZX_OBJECT && value.type != ZX_ARRAY) {
    return zx_void();
  }
  ZxValue printed = zx_get(r, value, zx_utf8(r, "printed"));
  if (printed.type != ZX_BOOLEAN || !printed.number) {
    return zx_void();
  }
  ZxValue preview = zx_get(r, value, zx_utf8(r, "preview"));
  return zx_utf8(r, preview.type == ZX_BOOLEAN && preview.number ? "preview"
                                                                 : "submitted");
}

static ZxValue print_pdf(ZxRuntime *r, ZxValue self, const ZxValue *args,
                         size_t count) {
  (void)self;
  return zx_boolean(request_print(r, args, count).type == ZX_STRING);
}

static ZxValue print_result(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  return request_print(r, args, count);
}

void zx_print_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "print.printPdf", print_pdf);
  zx_register_native(r, "print.result", print_result);
}
