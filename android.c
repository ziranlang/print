#include "android.h"
#include "table.h"

static ZxValue call(ZxRuntime *r, void *state, ZxValue input) {
  if (input.type != ZX_STRING || input.heap->length > TABLE_LIMIT) {
    return zx_utf8(r, "{\"error\":\"request\"}");
  }
  ZxValue request = ziran_json_host_read(r, input).value;
  if (request.type != ZX_OBJECT) {
    return zx_utf8(r, "{\"error\":\"request\"}");
  }
  ZxValue op = zx_get(r, request, zx_utf8(r, "op"));
  if (zx_same_value(op, zx_utf8(r, "table"))) {
    ZxValue plan = table_plan(r, request);
    if (plan.type != ZX_OBJECT) {
      return zx_utf8(r, "{\"opened\":false}");
    }
    ZiranJsonHostResult wire = ziran_json_host_write(r, plan);
    if (wire.error) {
      return zx_utf8(r, "{\"opened\":false}");
    }
    input = wire.value;
  }
  return zx_java_call(r, state, input);
}

void zx_print_prepare(ZxRuntime *r, void *platform) {
  zx_register_service(r, "print", call,
                      zx_java_window_service(platform, "com/ziran/modules/Print"),
                      zx_java_dispose);
}
