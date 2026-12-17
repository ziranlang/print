#include "book.h"
#include "zx/json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __EMSCRIPTEN__
#include <avif/avif.h>
#include <cairo-ft.h>
#include <cairo-pdf.h>
#include <errno.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sys/stat.h>
#include <unistd.h>

static ZxValue field(ZxRuntime *r, ZxValue object, const char *key) {
  return zx_get(r, object, zx_utf8(r, key));
}

static double number(ZxRuntime *r, ZxValue object, const char *key, double initial) {
  ZxValue value = field(r, object, key);
  return value.type == ZX_NUMBER && isfinite(value.number) ? value.number : initial;
}

static const ZxResource *resource(ZxRuntime *r, ZxValue value) {
  if (value.type != ZX_OBJECT) {
    return NULL;
  }
  ZxValue index = field(r, value, "__ziranResource");
  return index.type == ZX_NUMBER && isfinite(index.number) && index.number >= 0 &&
                 index.number < r->program.resource_count &&
                 floor(index.number) == index.number
             ? &r->program.resources[(uint32_t)index.number]
             : NULL;
}

static cairo_surface_t *image(const ZxResource *source, int embed) {
  if (!source || !source->length) {
    return NULL;
  }
  GdkPixbuf *pixbuf = NULL;
  avifDecoder *decoder = NULL;
  avifRGBImage rgb = {0};
  const unsigned char *pixels = NULL;
  int width = 0, height = 0, stride = 0, channels = 4;
  if (!strcmp(source->mime, "image/avif")) {
    decoder = avifDecoderCreate();
    if (!decoder ||
        avifDecoderSetIOMemory(decoder, source->bytes, source->length) !=
            AVIF_RESULT_OK ||
        avifDecoderParse(decoder) != AVIF_RESULT_OK ||
        avifDecoderNextImage(decoder) != AVIF_RESULT_OK) {
      goto done;
    }
    avifRGBImageSetDefaults(&rgb, decoder->image);
    rgb.depth = 8;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    avifRGBImageAllocatePixels(&rgb);
    if (!rgb.pixels || avifImageYUVToRGB(decoder->image, &rgb) != AVIF_RESULT_OK) {
      goto done;
    }
    width = rgb.width;
    height = rgb.height;
    stride = rgb.rowBytes;
    pixels = rgb.pixels;
  } else {
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    int ok = gdk_pixbuf_loader_write(loader, source->bytes, source->length, NULL);
    ok = gdk_pixbuf_loader_close(loader, NULL) && ok;
    pixbuf = ok ? gdk_pixbuf_loader_get_pixbuf(loader) : NULL;
    if (pixbuf) {
      g_object_ref(pixbuf);
      width = gdk_pixbuf_get_width(pixbuf);
      height = gdk_pixbuf_get_height(pixbuf);
      stride = gdk_pixbuf_get_rowstride(pixbuf);
      channels = gdk_pixbuf_get_n_channels(pixbuf);
      pixels = gdk_pixbuf_get_pixels(pixbuf);
    }
    g_object_unref(loader);
  }
done:;
  cairo_surface_t *surface = NULL;
  if (pixels && width > 0 && height > 0 && (size_t)width * height <= 16777216) {
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if (cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS) {
      unsigned char *data = cairo_image_surface_get_data(surface);
      int row = cairo_image_surface_get_stride(surface);
      int opaque = 1;
      for (int y = 0; y < height; y++) {
        uint32_t *out = (uint32_t *)(data + y * row);
        for (int x = 0; x < width; x++) {
          const unsigned char *in = pixels + y * stride + x * channels;
          unsigned alpha = channels == 4 ? in[3] : 255;
          opaque = opaque && alpha == 255;
          out[x] = alpha << 24 | ((in[0] * alpha + 127) / 255) << 16 |
                   ((in[1] * alpha + 127) / 255) << 8 | (in[2] * alpha + 127) / 255;
        }
      }
      cairo_surface_mark_dirty(surface);
      if (opaque && embed) {
        GdkPixbuf *rgb_image =
            gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, width, height);
        if (rgb_image) {
          unsigned char *target = gdk_pixbuf_get_pixels(rgb_image);
          int target_stride = gdk_pixbuf_get_rowstride(rgb_image);
          for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
              memcpy(target + y * target_stride + x * 3,
                     pixels + y * stride + x * channels, 3);
            }
          }
          gchar *jpeg = NULL;
          gsize length = 0;
          if (gdk_pixbuf_save_to_buffer(rgb_image, &jpeg, &length, "jpeg", NULL,
                                        "quality", "90", NULL)) {
            cairo_status_t status = cairo_surface_set_mime_data(
                surface, CAIRO_MIME_TYPE_JPEG, (unsigned char *)jpeg, length, g_free,
                jpeg);
            if (status != CAIRO_STATUS_SUCCESS) {
              g_free(jpeg);
            }
          }
          g_object_unref(rgb_image);
        }
      }
    } else {
      cairo_surface_destroy(surface);
      surface = NULL;
    }
  }
  if (pixbuf) {
    g_object_unref(pixbuf);
  }
  avifRGBImageFreePixels(&rgb);
  if (decoder) {
    avifDecoderDestroy(decoder);
  }
  return surface;
}

static void draw_image(cairo_t *draw, cairo_surface_t *surface, double x, double y,
                       double width, double height) {
  cairo_save(draw);
  cairo_rectangle(draw, x, y, width, height);
  cairo_clip(draw);
  cairo_translate(draw, x, y);
  double scale = width / cairo_image_surface_get_width(surface);
  cairo_scale(draw, scale, scale);
  cairo_set_source_surface(draw, surface, 0, 0);
  cairo_paint(draw);
  cairo_restore(draw);
}

/* Wrap at words when possible, at Unicode character boundaries otherwise. */
static int caption(cairo_t *draw, const char *text, double x, double y, double width,
                   double height, double size, int paint) {
  cairo_set_font_size(draw, size);
  int lines = 0;
  while (*text) {
    size_t end = 0, fit = 0, space = 0;
    while (text[end] && text[end] != '\n') {
      end++;
      while (((unsigned char)text[end] & 0xc0) == 0x80) {
        end++;
      }
      char *line = strndup(text, end);
      if (!line) {
        return 0;
      }
      cairo_text_extents_t extents;
      cairo_text_extents(draw, line, &extents);
      free(line);
      if (extents.x_advance > width && fit) {
        break;
      }
      fit = end;
      if (text[end - 1] == ' ') {
        space = end;
      }
    }
    if (text[fit] && text[fit] != '\n' && space) {
      fit = space;
    }
    if (!fit && *text != '\n') {
      return 0;
    }
    lines++;
    if (lines * size * 1.4 > height) {
      return 0;
    }
    if (paint) {
      size_t ink = fit;
      while (ink && text[ink - 1] == ' ') {
        ink--;
      }
      char *line = strndup(text, ink);
      if (!line) {
        return 0;
      }
      cairo_text_extents_t extents;
      cairo_text_extents(draw, line, &extents);
      cairo_move_to(draw, x + (width - extents.x_advance) / 2, y + lines * size * 1.4);
      cairo_show_text(draw, line);
      free(line);
    }
    text += fit;
    if (*text == '\n') {
      text++;
    }
    while (*text == ' ') {
      text++;
    }
  }
  return lines ? lines : 1;
}

static int flag(ZxRuntime *r, ZxValue object, const char *name) {
  ZxValue value = field(r, object, name);
  return value.type == ZX_BOOLEAN && value.number;
}

typedef struct {
  double width, height, page_width, page_height;
  int booklet, landscape, staples, preview, bound, turns, moon_southern;
} Layout;

static Layout layout_for(ZxRuntime *r, ZxValue request) {
  ZxValue layout = field(r, request, "layout");
  Layout result = {0};
  result.bound = layout.type != ZX_OBJECT;
  result.preview = flag(r, request, "preview");
  ZxValue southern = field(r, layout, "moonSouthern");
  result.moon_southern = !(southern.type == ZX_BOOLEAN && !southern.number);
  int small = 0;
  if (!result.bound) {
    ZxValue paper = field(r, layout, "paper");
    small = paper.type == ZX_STRING && paper.heap->length == 2 &&
            paper.heap->text[0] == 'A' && paper.heap->text[1] == '5';
    result.landscape = flag(r, layout, "landscape");
    result.booklet = small && flag(r, layout, "booklet");
    result.turns = (int)fmod(fabs(number(r, layout, "turns", 0)), 4);
    if (result.booklet) {
      result.landscape = 0;
    }
    result.staples = result.booklet && flag(r, layout, "staples");
  }
  const double mm = 72.0 / 25.4;
  int wide = result.booklet || result.landscape;
  double short_edge = (small && !result.booklet ? 148.5 : 210) * mm;
  double long_edge = (small && !result.booklet ? 210 : 297) * mm;
  result.width = wide ? long_edge : short_edge;
  result.height = wide ? short_edge : long_edge;
  result.page_width = result.width / (result.booklet ? 2 : 1);
  result.page_height = result.height;
  if (result.turns % 2) {
    double edge = result.width;
    result.width = result.height;
    result.height = edge;
  }
  return result;
}

/* Use one sheet transform, so neither line breaks nor image crops change. */
static void sheet_turn(cairo_t *draw, const Layout *layout) {
  const double width = (layout->booklet ? 2 : 1) * layout->page_width;
  const double height = layout->page_height;
  for (int n = 0; n < layout->turns; n++) {
    cairo_translate(draw, (layout->turns - n) % 2 ? height : width, 0);
    cairo_rotate(draw, 1.5707963267948966);
  }
}

static void guides(cairo_t *draw, const Layout *layout) {
  double half = layout->page_width, length = layout->page_height;
  cairo_save(draw);
  double pattern[] = {3, 4};
  cairo_set_dash(draw, pattern, 2, 0);
  cairo_set_source_rgba(draw, 0.25, 0.28, 0.23, .55);
  cairo_set_line_width(draw, .55);
  cairo_move_to(draw, half, 0);
  cairo_line_to(draw, half, length);
  cairo_stroke(draw);
  cairo_set_dash(draw, NULL, 0, 0);
  if (layout->staples) {
    for (int i = 0; i < 2; i++) {
      cairo_set_source_rgb(draw, 1 - i, 1 - i, 1 - i);
      cairo_set_line_width(draw, i ? .9 : 2);
      for (int n = 1; n <= 3; n += 2) {
        double y = length * n / 4;
        cairo_move_to(draw, half - 5, y);
        cairo_line_to(draw, half + 5, y);
        cairo_move_to(draw, half, y - 6);
        cairo_line_to(draw, half, y + 6);
      }
      cairo_stroke(draw);
    }
  }
  cairo_restore(draw);
}

/* Moon phase icon: dark ink fills the shadow, paper stays unprinted. */
static void moon_icon(cairo_t *draw, double cx, double cy, double radius, double phase,
                      int southern) {
  const double tau = 6.283185307179586;
  double axis = cos(phase * tau) * radius;
  int lit_right = phase < .5;
  if (southern) {
    lit_right = !lit_right;
  }
  cairo_save(draw);
  cairo_translate(draw, cx, cy);
  cairo_set_source_rgb(draw, .2, .2, .2);
  cairo_new_sub_path(draw);
  cairo_arc(draw, 0, 0, radius, 0, tau);
  cairo_fill(draw);
  cairo_set_source_rgb(draw, 1, 1, 1);
  cairo_new_sub_path(draw);
  if (lit_right) {
    cairo_arc(draw, 0, 0, radius, -M_PI_2, M_PI_2);
  } else {
    cairo_arc(draw, 0, 0, radius, M_PI_2, 3 * M_PI_2);
  }
  cairo_close_path(draw);
  cairo_fill(draw);
  if (fabs(axis) > .02 * radius) {
    cairo_save(draw);
    cairo_scale(draw, fabs(axis) / radius, 1);
    cairo_new_sub_path(draw);
    cairo_arc(draw, 0, 0, radius, 0, tau);
    cairo_restore(draw);
    if (axis > 0) {
      cairo_set_source_rgb(draw, .2, .2, .2);
    } else {
      cairo_set_source_rgb(draw, 1, 1, 1);
    }
    cairo_fill(draw);
  }
  cairo_set_source_rgb(draw, .2, .2, .2);
  cairo_set_line_width(draw, .45);
  cairo_new_sub_path(draw);
  cairo_arc(draw, 0, 0, radius, 0, tau);
  cairo_stroke(draw);
  cairo_restore(draw);
}

static void rule_line(cairo_t *draw, double x, double width, double y) {
  cairo_set_source_rgb(draw, .58, .58, .55);
  cairo_set_line_width(draw, .35);
  cairo_move_to(draw, x, y);
  cairo_line_to(draw, x + width, y);
  cairo_stroke(draw);
}

static void rule_checkbox(cairo_t *draw, double x, double y, double size, int checked) {
  cairo_set_source_rgb(draw, .3, .3, .3);
  cairo_set_line_width(draw, .45);
  cairo_rectangle(draw, x, y, size, size);
  cairo_stroke(draw);
  if (checked) {
    cairo_set_line_width(draw, .8);
    cairo_move_to(draw, x + size * .2, y + size * .55);
    cairo_line_to(draw, x + size * .42, y + size * .8);
    cairo_line_to(draw, x + size * .85, y + size * .2);
    cairo_stroke(draw);
  }
}

/* One left-aligned line, truncated to the width at character boundaries. */
static double text_height(cairo_t *draw, const char *str, double width, double size);

static void rule_text(cairo_t *draw, const char *text, double x, double baseline,
                      double width, double size) {
  cairo_set_font_size(draw, size);
  size_t fit = strlen(text);
  while (fit) {
    cairo_text_extents_t extents;
    char *line = strndup(text, fit);
    if (!line) {
      return;
    }
    cairo_text_extents(draw, line, &extents);
    free(line);
    if (extents.x_advance <= width) {
      break;
    }
    do {
      fit--;
    } while (fit && ((unsigned char)text[fit] & 0xc0) == 0x80);
  }
  if (!fit) {
    return;
  }
  char *line = strndup(text, fit);
  if (!line) {
    return;
  }
  cairo_set_source_rgb(draw, .2, .2, .2);
  cairo_move_to(draw, x, baseline);
  cairo_show_text(draw, line);
  free(line);
}

/* Ruled writing sections: fixed heading band, moon icon, lines, checkboxes
 * and optional notes/tasks columns with localized subheaders. Rows always
 * start under the heading and labels; no dividers are drawn. */
static int rule_section(ZxRuntime *r, cairo_t *draw, ZxValue section,
                        const Layout *layout) {
  const double mm = 72.0 / 25.4;
  double x = number(r, section, "x", -1);
  double y = number(r, section, "y", -1);
  double width = number(r, section, "width", 0);
  double height = number(r, section, "height", 0);
  if (x < 0 || y < 0 || width <= 0 || height <= 0 ||
      x + width > layout->page_width / mm + .5 ||
      y + height > layout->page_height / mm + .5) {
    return 0;
  }
  x *= mm;
  y *= mm;
  width *= mm;
  height *= mm;
  double spacing = number(r, section, "spacing", 0) * mm;
  double lines = number(r, section, "lines", 0);
  ZxValue tasks = field(r, section, "tasks");
  size_t rows = tasks.type == ZX_ARRAY ? tasks.heap->length : 0;
  if (lines < 0 || lines > 1000 || floor(lines) != lines || rows > 1000 ||
      spacing < 0 || height < 4 * mm) {
    return 0;
  }
  ZxValue columns_value = field(r, section, "columns");
  char *columns = columns_value.type == ZX_STRING ? zx_to_utf8(r, columns_value) : NULL;
  int split = columns && !strcmp(columns, "notes_tasks");
  free(columns);
  ZxValue heading_value = field(r, section, "heading");
  char *heading = heading_value.type == ZX_STRING ? zx_to_utf8(r, heading_value) : NULL;
  double moon = number(r, section, "moon", -1);
  int has_moon = moon >= 0 && moon <= 1;
  double size = 4.6 * mm;
  if (heading && *heading) {
    while (size > 2.4 * mm && text_height(draw, heading, width, size) > size * 1.45) {
      size -= .1 * mm;
    }
    if (text_height(draw, heading, width, size) > size * 1.45) {
      free(heading);
      return 0;
    }
  }
  double band = heading && *heading ? 6.5 * mm : 0;
  ZxValue date_value = field(r, section, "date");
  char *date = date_value.type == ZX_STRING ? zx_to_utf8(r, date_value) : NULL;
  double heading_band = band;
  if (date && *date) {
    band += 6 * mm;
  } else if (has_moon && band == 0) {
    band = 6.5 * mm;
  }
  if (band >= height && (rows || lines > 0)) {
    free(heading);
    free(date);
    return 0;
  }
  double share = number(r, section, "notesShare", .5);
  if (share < .2) {
    share = .2;
  } else if (share > .8) {
    share = .8;
  }
  cairo_save(draw);
  cairo_rectangle(draw, x, y, width, height);
  cairo_clip(draw);
  cairo_set_source_rgb(draw, .15, .15, .15);
  if (heading && *heading) {
    caption(draw, heading, x, y, width, heading_band + 1, size, 1);
  }
  if (date && *date) {
    caption(draw, date, x, y + heading_band, width - (has_moon ? 8 * mm : 0), 6 * mm,
            3.5 * mm, 1);
  }
  if (has_moon) {
    double cy = y + (date && *date ? heading_band + 3 * mm : band * .5);
    moon_icon(draw, x + width - 3.6 * mm, cy, 2.7 * mm, moon, layout->moon_southern);
  }
  double top = y + band;
  double free_height = height - band;
  double bottom = y + height - .4;
  double gutter = 4.5 * mm;
  int ok = 1;
  if (split) {
    double share_width = width * share;
    double left_width = share_width - gutter / 2;
    double right_x = x + share_width + gutter / 2;
    double right_width = width - share_width - gutter / 2;
    double label_band = 0;
    ZxValue notes_value = field(r, section, "notesLabel");
    ZxValue tasks_value = field(r, section, "tasksLabel");
    if (notes_value.type == ZX_STRING || tasks_value.type == ZX_STRING) {
      label_band = 4.6 * mm;
    }
    if (notes_value.type == ZX_STRING) {
      char *label = zx_to_utf8(r, notes_value);
      if (!label) {
        ok = 0;
      } else {
        rule_text(draw, label, x, top + 3.4 * mm, left_width, 3.2 * mm);
        free(label);
      }
    }
    if (ok && tasks_value.type == ZX_STRING) {
      char *label = zx_to_utf8(r, tasks_value);
      if (!label) {
        ok = 0;
      } else {
        rule_text(draw, label, right_x, top + 3.4 * mm, right_width, 3.2 * mm);
        free(label);
      }
    }
    double left_top = top + label_band;
    double pitch_left = (free_height - label_band) / fmax(1, lines);
    double pitch_right = (free_height - label_band) / (rows ? rows : 1);
    if (spacing > 0) {
      pitch_left = fmin(spacing, pitch_left);
      pitch_right = fmin(spacing, pitch_right);
    }
    for (int i = 0; ok && i < (int)lines; i++) {
      double yy = left_top + pitch_left * (i + .72);
      if (yy > bottom) {
        break;
      }
      rule_line(draw, x, left_width, yy);
    }
    for (size_t i = 0; ok && i < rows; i++) {
      double yy = left_top + pitch_right * (i + .72);
      if (yy > bottom) {
        break;
      }
      rule_line(draw, right_x, right_width, yy);
      ZxValue task = tasks.heap->items[i];
      ZxValue checked = field(r, task, "checked");
      rule_checkbox(draw, right_x, yy - 3.4 * mm, 3 * mm,
                    checked.type == ZX_BOOLEAN && checked.number);
      ZxValue text_value = field(r, task, "text");
      if (text_value.type == ZX_STRING) {
        char *text = zx_to_utf8(r, text_value);
        if (!text) {
          ok = 0;
          break;
        }
        rule_text(draw, text, right_x + 4.2 * mm, yy - .8, right_width - 4.2 * mm,
                  3.3 * mm);
        free(text);
      }
    }
  } else if (rows || lines > 0) {
    size_t total = (size_t)lines + rows;
    double pitch =
        spacing > 0 ? fmin(spacing, free_height / total) : free_height / total;
    for (int i = 0; ok && i < (int)lines; i++) {
      double yy = top + pitch * (i + .72);
      if (yy > bottom) {
        break;
      }
      rule_line(draw, x, width, yy);
    }
    for (size_t i = 0; ok && i < rows; i++) {
      double yy = top + pitch * (lines + i + .72);
      if (yy > bottom) {
        break;
      }
      rule_line(draw, x, width, yy);
      ZxValue task = tasks.heap->items[i];
      ZxValue checked = field(r, task, "checked");
      rule_checkbox(draw, x, yy - 3.4 * mm, 3 * mm,
                    checked.type == ZX_BOOLEAN && checked.number);
      ZxValue text_value = field(r, task, "text");
      if (text_value.type == ZX_STRING) {
        char *text = zx_to_utf8(r, text_value);
        if (!text) {
          ok = 0;
          break;
        }
        rule_text(draw, text, x + 4.2 * mm, yy - .8, width - 4.2 * mm, 3.3 * mm);
        free(text);
      }
    }
  }
  cairo_restore(draw);
  free(heading);
  free(date);
  return ok && cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

static int render_rules(ZxRuntime *r, cairo_t *draw, ZxValue rules,
                        const Layout *layout) {
  if (rules.heap->length > 64) {
    return 0;
  }
  int ok = 1;
  for (size_t i = 0; ok && i < rules.heap->length; i++) {
    ok = rule_section(r, draw, rules.heap->items[i], layout);
  }
  return ok;
}

/* Two fine rules and a sprig on the axis of each leaf. */
static void sprig(cairo_t *cr, double x, double y) {
  cairo_save(cr);
  cairo_translate(cr, x, y);
  cairo_set_source_rgb(cr, .66, .48, .24);
  cairo_set_line_width(cr, .65);
  for (int i = -1; i <= 1; i += 2) {
    cairo_move_to(cr, 16 * i, 0);
    cairo_line_to(cr, 58 * i, 0);
  }
  cairo_stroke(cr);
  cairo_set_source_rgb(cr, .15, .34, .26);
  for (int i = -1; i <= 1; i++) {
    cairo_save(cr);
    cairo_rotate(cr, i * 1.08);
    cairo_move_to(cr, 0, 3);
    cairo_curve_to(cr, -4, 0, -2.5, -4, 0, -7);
    cairo_curve_to(cr, 2.5, -4, 4, 0, 0, 3);
    cairo_fill(cr);
    cairo_restore(cr);
  }
  cairo_restore(cr);
}

static double text_height(cairo_t *draw, const char *str, double width, double size) {
  return caption(draw, str, 0, 0, width, 100000, size, 0) * size * 1.4;
}

/* Keep type clear of the fold. Balance the last line without changing leading. */
static void set_block(cairo_t *draw, const char *str, double width, double y,
                      double size, double span) {
  double height = text_height(draw, str, span, size);
  if (height > size * 1.5 && !strchr(str, '\n')) {
    while (span > width * .62 && text_height(draw, str, span - 5, size) <= height) {
      span -= 5;
    }
  }
  caption(draw, str, (width - span) / 2, y - size * .34, span, height + 1, size, 1);
}

/* Reserve space for stacked captions before scaling the illustration. A
 * chapter heading and its prose are a single story, not parallel captions. */
static double booklet_art_height(cairo_t *draw, const char *heading, const char *text,
                                 double width, double height, int chapter) {
  if (chapter || (!heading && !strchr(text, '\n')) || !*text) {
    return height * .71;
  }
  int rows = heading ? 2 : 1;
  for (const char *p = text; *p && rows < 4; p++) {
    if (*p == '\n') {
      rows++;
    }
  }
  /* Keep at least 12 pt body type where possible, accounting for wrapped
   * translations and the larger first line of an illustrated cover. */
  double span = width * .856;
  double required = text_height(draw, text, span, 12);
  if (heading) {
    required += text_height(draw, heading, span, 25) + 10;
  }
  double box = height * (rows > 3 ? .49 : .62);
  return fmin(box, fmax(height * .3, height - 65 - 27 - required));
}

static int book_text(cairo_t *draw, const char *heading, const char *text, double width,
                     double height, double bottom, int folio, int cover,
                     int hide_folio) {
  const double span = width * .856;
  double title = cover ? 32 : 23, size = bottom > 0 ? 19 : 16;
  double available = height - bottom - 65;
  double header, body;
  for (;;) {
    header = heading ? text_height(draw, heading, span, title) : 0;
    body = *text ? text_height(draw, text, span, size) : 0;
    if (header + body + (header && body ? 10 : 0) <= available - 27) {
      break;
    }
    if (size <= 8) {
      return 0;
    }
    size -= .5;
    title -= .5;
  }
  double y =
      bottom + (available - header - body - (header && body ? 10 : 0) - 27) * .48 + 12;
  sprig(draw, width / 2, y + 5);
  y += 27;
  if (heading) {
    cairo_set_source_rgb(draw, .10, .29, .22);
    set_block(draw, heading, width, y, title, span);
    y += header + 10;
  }
  cairo_set_source_rgb(draw, .16, .14, .11);
  if (*text) {
    set_block(draw, text, width, y, size, span);
  }
  if (!cover && !hide_folio) {
    char digits[24];
    snprintf(digits, sizeof digits, "%d", folio);
    cairo_set_source_rgb(draw, .16, .32, .25);
    set_block(draw, digits, width, height - 36, 11, span);
    cairo_set_source_rgb(draw, .66, .48, .24);
    cairo_set_line_width(draw, .55);
    for (int d = -1; d <= 1; d += 2) {
      cairo_move_to(draw, width / 2 + 17 * d, height - 28);
      cairo_line_to(draw, width / 2 + 35 * d, height - 28);
    }
    cairo_stroke(draw);
  }
  return cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

/* Two columns of independently captioned illustrations. Reserve equal art
 * height within each row, including when the last item stands alone. */
static int picture_grid(ZxRuntime *r, cairo_t *draw, ZxValue items, const char *title,
                        const Layout *layout, int folio) {
  const double mm = 72.0 / 25.4;
  double width = layout->page_width, height = layout->page_height;
  size_t count = items.heap->length;
  double cell = width * .445, span = cell - 4 * mm;
  double pitch = (height - 29 * mm) / ((count + 1) / 2);
  cairo_set_source_rgb(draw, .13, .31, .25);
  cairo_set_font_size(draw, 5 * mm);
  cairo_text_extents_t extents;
  cairo_text_extents(draw, title, &extents);
  double heading = 5 * mm * fmin(1, width * .86 / fmax(1, extents.x_advance));
  if (!caption(draw, title, 0, 10 * mm - heading * 1.4, width, 10 * mm, heading, 1)) {
    return 0;
  }
  for (size_t first = 0; first < count; first += 2) {
    int n = first + 1 < count ? 2 : 1;
    double top = 14 * mm + pitch * (first / 2);
    char *labels[2] = {NULL, NULL};
    int ok = 1;
    for (int i = 0; i < n; i++) {
      ZxValue value = field(r, items.heap->items[first + i], "caption");
      if (value.type != ZX_STRING || !(labels[i] = zx_to_utf8(r, value))) {
        ok = 0;
      }
    }
    double size = 4.2 * mm, space = 0;
    while (ok) {
      double used = 0;
      for (int i = 0; i < n; i++) {
        used = fmax(used, text_height(draw, labels[i], span, size));
      }
      space = pitch - 4 * mm - used;
      if (space >= pitch * .37) {
        break;
      }
      size -= .1 * mm;
      if (size < 2.65 * mm) {
        ok = 0;
      }
    }
    for (int i = 0; ok && i < n; i++) {
      ZxValue item = items.heap->items[first + i];
      cairo_surface_t *art =
          image(resource(r, field(r, item, "picture")), !layout->preview);
      if (!art) {
        ok = 0;
        break;
      }
      double x = width / 2 + (i - (n - 1) * .5) * cell;
      double w = cairo_image_surface_get_width(art),
             h = cairo_image_surface_get_height(art);
      double scale = fmin((cell - 5 * mm) / w, space / h);
      draw_image(draw, art, x - w * scale / 2, top + (space - h * scale) / 2, w * scale,
                 h * scale);
      cairo_surface_destroy(art);
      cairo_set_source_rgb(draw, .16, .14, .11);
      ok = caption(draw, labels[i], x - span / 2, top + space, span, pitch - space,
                   size, 1);
    }
    free(labels[0]);
    free(labels[1]);
    if (!ok) {
      return 0;
    }
  }
  if (folio) {
    char digits[24];
    snprintf(digits, sizeof digits, "%d", folio);
    cairo_set_source_rgb(draw, .16, .32, .25);
    set_block(draw, digits, width, height - 36, 11, span);
  }
  return cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

/* Poster coordinates use millimetres from the top left of the sheet. The
 * background covers the printable area. Each layer fits inside its own box. */
static int poster_image(ZxRuntime *r, cairo_t *draw, ZxValue item, double x, double y,
                        double w, double h, int cover, int embed) {
  if (w <= 0 || h <= 0) {
    return 0;
  }
  cairo_surface_t *art = image(resource(r, field(r, item, "picture")), embed);
  if (!art) {
    return 0;
  }
  double iw = cairo_image_surface_get_width(art),
         ih = cairo_image_surface_get_height(art);
  double scale = cover ? fmax(w / iw, h / ih) : fmin(w / iw, h / ih);
  iw *= scale;
  ih *= scale;
  draw_image(draw, art, x + (w - iw) / 2, y + (h - ih) / 2, iw, ih);
  cairo_surface_destroy(art);
  return 1;
}

static int poster_label(ZxRuntime *r, cairo_t *draw, ZxValue label) {
  double x = number(r, label, "x", 0), y = number(r, label, "y", 0);
  double w = number(r, label, "width", 0), h = number(r, label, "height", 0);
  double size = number(r, label, "size", 0);
  ZxValue value = field(r, label, "caption");
  if (value.type != ZX_STRING || !value.heap->length || w <= 0 || h <= 0 || size <= 0) {
    return 0;
  }
  char *text = zx_to_utf8(r, value);
  if (!text) {
    return 0;
  }
  double used = text_height(draw, text, w, size);
  int ok = used > 0 && used <= h;
  if (ok) {
    /* Soft translucent edges, with an opaque enough centre for small type. */
    ZxValue background = field(r, label, "background");
    int backing = background.type != ZX_BOOLEAN || background.number;
    for (int i = 0; backing && i < 5; i++) {
      double inset = i * .3;
      double radius = fmin(6, fmin(w, h) / 2);
      double edge = fmax(.01, radius - inset);
      cairo_new_sub_path(draw);
      cairo_arc(draw, x + w - radius, y + radius, edge, -M_PI_2, 0);
      cairo_arc(draw, x + w - radius, y + h - radius, edge, 0, M_PI_2);
      cairo_arc(draw, x + radius, y + h - radius, edge, M_PI_2, M_PI);
      cairo_arc(draw, x + radius, y + radius, edge, M_PI, 3 * M_PI_2);
      cairo_close_path(draw);
      cairo_set_source_rgba(draw, 1, 1, 1, .12 + i * .14);
      cairo_fill(draw);
    }
    double red = .145, green = .306, blue = .251;
    ZxValue color = field(r, label, "color");
    if (color.type == ZX_STRING) {
      char *hex = zx_to_utf8(r, color);
      unsigned rgb;
      if (!hex || strlen(hex) != 7 || hex[0] != '#' ||
          strspn(hex + 1, "0123456789abcdefABCDEF") != 6 ||
          sscanf(hex + 1, "%x", &rgb) != 1) {
        free(hex);
        free(text);
        return 0;
      }
      red = ((rgb >> 16) & 255) / 255.;
      green = ((rgb >> 8) & 255) / 255.;
      blue = (rgb & 255) / 255.;
      free(hex);
    }
    cairo_set_source_rgb(draw, red, green, blue);
    ok = caption(draw, text, x, y + (h - used) / 2 - size * .34, w, h, size, 1);
  }
  free(text);
  return ok;
}

static int poster_page(ZxRuntime *r, cairo_t *draw, ZxValue page, ZxValue poster,
                       const Layout *layout) {
  const double mm = 72.0 / 25.4;
  double margin = number(r, poster, "margin", 0);
  double w = layout->page_width / mm - margin * 2;
  double h = layout->page_height / mm - margin * 2;
  ZxValue layers = field(r, page, "layers"), labels = field(r, poster, "labels");
  if (margin < 0 || labels.type != ZX_ARRAY || layers.type != ZX_ARRAY) {
    return 0;
  }
  cairo_scale(draw, mm, mm);
  cairo_rectangle(draw, margin, margin, w, h);
  cairo_clip(draw);
  ZxValue fit = field(r, poster, "fit");
  int cover = 1;
  if (fit.type == ZX_STRING) {
    char *name = zx_to_utf8(r, fit);
    if (!name || (strcmp(name, "contain") && strcmp(name, "cover"))) {
      free(name);
      return 0;
    }
    cover = strcmp(name, "contain") != 0;
    free(name);
  }
  if (!poster_image(r, draw, page, margin, margin, w, h, cover, !layout->preview)) {
    return 0;
  }
  for (size_t i = 0; i < layers.heap->length; i++) {
    ZxValue layer = layers.heap->items[i];
    if (!poster_image(r, draw, layer, number(r, layer, "x", 0),
                      number(r, layer, "y", 0), number(r, layer, "width", 0),
                      number(r, layer, "height", 0), 0, !layout->preview)) {
      return 0;
    }
  }
  for (size_t i = 0; i < labels.heap->length; i++) {
    if (!poster_label(r, draw, labels.heap->items[i])) {
      return 0;
    }
  }
  return cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

static int render_page(ZxRuntime *r, cairo_t *draw, ZxValue page, int folio,
                       const Layout *layout) {
  if (flag(r, page, "blank")) {
    return 1;
  }
  ZxValue rules = field(r, page, "rules");
  if (rules.type == ZX_ARRAY) {
    return render_rules(r, draw, rules, layout);
  }
  ZxValue poster = field(r, page, "poster");
  if (poster.type == ZX_OBJECT) {
    return poster_page(r, draw, page, poster, layout);
  }
  double width = layout->page_width, height = layout->page_height;
  double left = layout->bound ? (folio % 2 ? 54 : 36) : 0;
  double span = layout->bound ? width - 90 : width;
  double top = layout->bound ? 48 : 0;
  double bottom = layout->bound ? 72 : 0;
  double footer = layout->bound ? 90 : 21;
  double gap = layout->bound ? 12 : 0;
  ZxValue value = field(r, page, "caption");
  char *text = value.type == ZX_STRING ? zx_to_utf8(r, value) : NULL;
  if (!text) {
    return 0;
  }
  int ok = 0;
  ZxValue items = field(r, page, "items");
  if (items.type == ZX_ARRAY && items.heap->length) {
    ok = picture_grid(r, draw, items, text, layout,
                      flag(r, page, "hideFolio") ? 0 : folio);
    goto done;
  }
  ZxValue base = field(r, page, "picture");
  cairo_surface_t *picture = image(resource(r, base), !layout->preview);
  const int chapter = flag(r, page, "rightHand");
  const ZxValue cover_override = field(r, page, "cover");
  const int cover = cover_override.type == ZX_BOOLEAN
                        ? cover_override.number != 0
                        : folio == 1 && !chapter && picture;
  const int hide_folio = flag(r, page, "hideFolio");
  const char *heading = NULL;
  const char *body = text;
  if (layout->booklet && (chapter || cover)) {
    heading = text;
    char *line = strchr(text, '\n');
    if (line) {
      *line = 0;
      body = line + 1;
    } else {
      body = text + strlen(text);
    }
  }
  double size = layout->bound ? 20 : fmin(width, height) / 26;
  if (picture) {
    double crop = fmax(0.01, fmin(1, number(r, page, "crop", 1)));
    double pw = cairo_image_surface_get_width(picture);
    double ph = cairo_image_surface_get_height(picture) * crop;
    double box = 530;
    if (layout->booklet) {
      box = booklet_art_height(draw, heading, body, width, height, chapter);
    } else if (!layout->bound) {
      /* Only the lines actually needed for text reduce the painting area. */
      double lines = 1;
      while (lines < 7 &&
             !caption(draw, text, 0, 0, span, lines * size * 1.4, size, 0)) {
        lines++;
      }
      box = fmax(height * .48, height - footer - lines * size * 1.4 - 2);
    }
    double scale = fmin(span / pw, box / ph);
    double x = left + (span - pw * scale) / 2;
    bottom = top + ph * scale;
    draw_image(draw, picture, x, top, pw * scale, ph * scale);
    cairo_surface_destroy(picture);
    ZxValue layers = field(r, page, "layers");
    if (layers.type == ZX_ARRAY) {
      for (size_t i = 0; i < layers.heap->length; i++) {
        ZxValue layer = layers.heap->items[i];
        picture = image(resource(r, field(r, layer, "picture")), !layout->preview);
        if (!picture) {
          goto done;
        }
        draw_image(draw, picture, x + number(r, layer, "x", 0) * scale,
                   top + number(r, layer, "y", 0) * scale,
                   number(r, layer, "width", 0) * scale,
                   number(r, layer, "height", 0) * scale);
        cairo_surface_destroy(picture);
      }
    }
  } else if (base.type != ZX_VOID) {
    goto done;
  }
  if (layout->booklet) {
    ok =
        book_text(draw, heading, body, width, height, bottom, folio, cover, hide_folio);
    goto done;
  }
  cairo_set_source_rgb(draw, 0.22, 0.19, 0.15);
  double available = height - bottom - footer;
  while (size >= 7 &&
         !caption(draw, text, left, bottom + gap, span, available, size, 0)) {
    size--;
  }
  ok = size >= 7 && caption(draw, text, left, bottom + gap, span, available, size, 1);
  if (hide_folio) {
    goto done;
  }
  char number_text[24];
  snprintf(number_text, sizeof number_text, "%d", folio);
  cairo_set_font_size(draw, 10);
  cairo_text_extents_t extents;
  cairo_text_extents(draw, number_text, &extents);
  cairo_move_to(draw, (width - extents.x_advance) / 2,
                height - (layout->bound ? 28 : 4));
  cairo_show_text(draw, number_text);
done:
  free(text);
  return ok && cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

static cairo_status_t append_png(void *data, const unsigned char *bytes,
                                 unsigned length) {
  g_byte_array_append(data, bytes, length);
  return CAIRO_STATUS_SUCCESS;
}

static ZxValue snapshot(ZxRuntime *r, cairo_surface_t *surface) {
  GByteArray *png = g_byte_array_new();
  if (cairo_surface_write_to_png_stream(surface, append_png, png) !=
      CAIRO_STATUS_SUCCESS) {
    g_byte_array_free(png, TRUE);
    return zx_void();
  }
  size_t size = png->len;
  unsigned char *bytes = g_byte_array_free(png, FALSE);
  uint32_t id = zx_resource_append(r, "image/png", bytes, size);
  ZxValue keys[] = {zx_utf8(r, "__ziranResource"), zx_utf8(r, "mime")};
  ZxValue values[] = {zx_number(id), zx_utf8(r, "image/png")};
  return zx_object(r, keys, values, 2);
}
#endif

ZxValue zx_print_book(ZxRuntime *r, ZxValue request) {
#ifdef __EMSCRIPTEN__
  (void)request;
  return zx_utf8(r, "{\"error\":\"book-export-unavailable\"}");
#else
  ZxValue pages = field(r, request, "pages");
  const ZxResource *font = resource(r, field(r, request, "font"));
  if (pages.type != ZX_ARRAY || !pages.heap->length || pages.heap->length > 2048 ||
      !font) {
    return zx_utf8(r, "{\"error\":\"book\"}");
  }
  Layout layout = layout_for(r, request);
  int slots = layout.booklet ? 2 : 1;
  if ((layout.preview && pages.heap->length != (size_t)slots) ||
      (layout.booklet && pages.heap->length % 2 != 0)) {
    return zx_utf8(r, "{}");
  }
  FT_Library library = NULL;
  FT_Face face = NULL;
  if (FT_Init_FreeType(&library) ||
      FT_New_Memory_Face(library, font->bytes, font->length, 0, &face)) {
    if (library) {
      FT_Done_FreeType(library);
    }
    return zx_utf8(r, "{\"error\":\"font\"}");
  }
  char path[] = "/tmp/ziran-book-XXXXXX.pdf";
  int file = layout.preview ? -1 : mkstemps(path, 4);
  if (!layout.preview && file < 0) {
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    return zx_utf8(r, "{\"error\":\"file\"}");
  }
  if (file >= 0) {
    close(file);
  }
  cairo_font_face_t *typeface = cairo_ft_font_face_create_for_ft_face(face, 0);
  double zoom = 1024 / fmax(layout.width, layout.height);
  cairo_surface_t *pdf =
      layout.preview ? cairo_image_surface_create(CAIRO_FORMAT_RGB24,
                                                  (int)ceil(layout.width * zoom),
                                                  (int)ceil(layout.height * zoom))
                     : cairo_pdf_surface_create(path, layout.width, layout.height);
  cairo_t *draw = cairo_create(pdf);
  cairo_set_font_face(draw, typeface);
  ZxValue title = field(r, request, "title");
  char *name = title.type == ZX_STRING ? zx_to_utf8(r, title) : NULL;
  if (name && !layout.preview) {
    cairo_pdf_surface_set_metadata(pdf, CAIRO_PDF_METADATA_TITLE, name);
  }
  free(name);
  cairo_font_options_t *options = cairo_font_options_create();
  cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
  cairo_set_font_options(draw, options);
  cairo_font_options_destroy(options);
  if (layout.preview) {
    cairo_scale(draw, zoom, zoom);
  }
  int ok = 1, folio = 1;
  for (size_t i = 0; ok && i < pages.heap->length; i += slots) {
    if (layout.bound && flag(r, pages.heap->items[i], "rightHand") && folio % 2 == 0) {
      cairo_show_page(draw);
      folio++;
    }
    cairo_set_source_rgb(draw, 1, 1, 1);
    cairo_paint(draw);
    cairo_save(draw);
    sheet_turn(draw, &layout);
    for (int j = 0; ok && j < slots; j++) {
      ZxValue page = pages.heap->items[i + j];
      cairo_save(draw);
      cairo_translate(draw, j * layout.page_width, 0);
      if (layout.booklet && !layout.preview && flag(r, page, "rightHand")) {
        ZxValue caption_value = field(r, page, "caption");
        if (caption_value.type == ZX_STRING) {
          char *heading = zx_to_utf8(r, caption_value);
          if (heading) {
            heading[strcspn(heading, "\n")] = 0;
            char destination[48];
            snprintf(destination, sizeof destination, "page=%zu", i / slots + 1);
            cairo_pdf_surface_add_outline(pdf, CAIRO_PDF_OUTLINE_ROOT, heading,
                                          destination, 0);
            free(heading);
          }
        }
      }
      cairo_rectangle(draw, 0, 0, layout.page_width, layout.page_height);
      cairo_clip(draw);
      double label = number(r, page, "folio", folio);
      ok = label >= 1 && label <= 100000 &&
           render_page(r, draw, page, (int)label, &layout);
      cairo_restore(draw);
      folio++;
    }
    if (layout.booklet) {
      guides(draw, &layout);
    }
    cairo_restore(draw);
    if (!layout.preview) {
      cairo_show_page(draw);
    }
  }
  ok = ok && cairo_status(draw) == CAIRO_STATUS_SUCCESS;
  cairo_destroy(draw);
  ZxValue result = ok && layout.preview ? snapshot(r, pdf) : zx_void();
  cairo_surface_finish(pdf);
  ok = ok && cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS;
  cairo_surface_destroy(pdf);
  cairo_font_face_destroy(typeface);
  FT_Done_Face(face);
  FT_Done_FreeType(library);
  if (!ok) {
    if (!layout.preview) {
      unlink(path);
    }
    return zx_utf8(r, "{\"error\":\"render\"}");
  }
  ZxValue key = zx_utf8(r, layout.preview ? "image" : "path"),
          value = layout.preview ? result : zx_utf8(r, path);
  return zx_json_stringify(r, zx_object(r, &key, &value, 1));
#endif
}
