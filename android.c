#include "android.h"

static ZxValue call(ZxRuntime *r, void *state, ZxValue input) {
  if (input.type != ZX_STRING || input.heap->length > 4u * 1024u * 1024u) {
    return zx_utf8(r, "{\"error\":\"request\"}");
  }
  return zx_java_call(r, state, input);
}

void zx_print_prepare(ZxRuntime *r, void *platform) {
  zx_register_service(r, "print", call,
                      zx_java_window_service(platform, "com/ziran/modules/Print"),
                      zx_java_dispose);
}
