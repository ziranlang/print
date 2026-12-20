#ifndef ZIRAN_PRINT_BOOK_H
#define ZIRAN_PRINT_BOOK_H

#include "zx/runtime.h"

#ifndef __EMSCRIPTEN__
/* Native export template owned by the caller (g_free). */
char *zx_print_export_template(const char *name);
#endif

ZxValue zx_print_book(ZxRuntime *runtime, ZxValue request);

#endif
