#ifndef ZIRAN_PRINT_RULES_H
#define ZIRAN_PRINT_RULES_H
#include "zx/runtime.h"

typedef enum {
  PRINT_RULE_SAVE,
  PRINT_RULE_RESTORE,
  PRINT_RULE_CLIP,
  PRINT_RULE_COLOR,
  PRINT_RULE_WIDTH,
  PRINT_RULE_MOVE,
  PRINT_RULE_LINE,
  PRINT_RULE_ARC,
  PRINT_RULE_CLOSE,
  PRINT_RULE_FILL,
  PRINT_RULE_STROKE,
  PRINT_RULE_TRANSLATE,
  PRINT_RULE_SCALE,
  PRINT_RULE_TEXT
} PrintRuleOp;

typedef struct {
  PrintRuleOp op;
  double a, b, c, d, e;
  const char *text;
} PrintRuleCommand;

typedef struct {
  void *host;
  int (*emit)(void *, const PrintRuleCommand *);
  double (*measure)(void *, const char *, double);
} PrintRulePainter;

/* Coordinates, line widths and font sizes are millimetres. Text is borrowed. */
int zx_print_rules(ZxRuntime *, ZxValue, double, double, int, PrintRulePainter *);
#endif
