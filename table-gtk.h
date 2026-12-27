#ifndef ZIRAN_PRINT_TABLE_GTK_H
#define ZIRAN_PRINT_TABLE_GTK_H
#include <gtk/gtk.h>

static void draw_table_page(cairo_t *cr, ZxValue page) {
  PangoLayout *layout = pango_cairo_create_layout(cr);
  PangoFontDescription *font = pango_font_description_from_string("Sans");
  pango_layout_set_single_paragraph_mode(layout, TRUE);
  cairo_set_line_width(cr, 0.5);
  for (size_t i = 0; i < page.heap->length; i += 6) {
    ZxValue *box = page.heap->items + i;
    double x = box[0].number, y = box[1].number;
    double w = box[2].number, h = box[3].number;
    if (i) {
      cairo_set_source_rgb(cr, 0.65, 0.65, 0.65);
      cairo_rectangle(cr, x, y, w, h);
      cairo_stroke(cr);
    }
    if (!box[5].heap->length) {
      continue;
    }
    gchar *s =
        g_utf16_to_utf8(box[5].heap->text, box[5].heap->length, NULL, NULL, NULL);
    pango_font_description_set_absolute_size(font, box[4].number * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, s, -1);
    g_free(s);
    cairo_save(cr);
    cairo_rectangle(cr, x + 2, y, w - 4, h);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_move_to(cr, x + 3, y + 2);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
  }
  pango_font_description_free(font);
  g_object_unref(layout);
}

static void table_draw(GtkPrintOperation *operation, GtkPrintContext *context,
                       gint index, gpointer data) {
  (void)operation;
  ZxValue *pages = data;
  cairo_t *cr = gtk_print_context_get_cairo_context(context);
  double scale = MIN(gtk_print_context_get_width(context) / TABLE_WIDTH,
                     gtk_print_context_get_height(context) / TABLE_HEIGHT);
  cairo_save(cr);
  cairo_scale(cr, scale, scale);
  draw_table_page(cr, pages->heap->items[index]);
  cairo_restore(cr);
}

static int table_dialog(ZxRuntime *r, ZxValue plan) {
  if (!gtk_init_check(NULL, NULL)) {
    return 0;
  }
  ZxValue pages = field(r, plan, "pages");
  GtkPrintOperation *operation = gtk_print_operation_new();
  gtk_print_operation_set_unit(operation, GTK_UNIT_POINTS);
  gtk_print_operation_set_n_pages(operation, pages.heap->length);
  gtk_print_operation_set_job_name(operation, zx_to_utf8(r, field(r, plan, "title")));
  g_signal_connect(operation, "draw-page", G_CALLBACK(table_draw), &pages);
  GtkPrintOperationAction action = field(r, plan, "preview").number
                                       ? GTK_PRINT_OPERATION_ACTION_PREVIEW
                                       : GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG;
  GtkPrintOperationResult result =
      gtk_print_operation_run(operation, action, NULL, NULL);
  g_object_unref(operation);
  return result == GTK_PRINT_OPERATION_RESULT_APPLY ||
         result == GTK_PRINT_OPERATION_RESULT_CANCEL;
}
#endif
