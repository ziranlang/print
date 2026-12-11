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

static cairo_surface_t *image(const ZxResource *source) {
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
      if (opaque) {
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
    if (text[end] && text[end] != '\n' && space) {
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
      char *line = strndup(text, fit);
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
  return 1;
}

static int render_page(ZxRuntime *r, cairo_t *draw, ZxValue page, int folio) {
  const double width = 595.276, height = 841.890;
  double left = folio % 2 ? 54 : 36, span = width - 90;
  cairo_set_source_rgb(draw, 1, 1, 1);
  cairo_paint(draw);
  cairo_surface_t *picture = image(resource(r, field(r, page, "picture")));
  double bottom = 72;
  if (picture) {
    double crop = fmax(0.01, fmin(1, number(r, page, "crop", 1)));
    double pw = cairo_image_surface_get_width(picture);
    double ph = cairo_image_surface_get_height(picture) * crop;
    double scale = fmin(span / pw, 530 / ph);
    double x = left + (span - pw * scale) / 2;
    bottom = 48 + ph * scale;
    draw_image(draw, picture, x, 48, pw * scale, ph * scale);
    cairo_surface_destroy(picture);
    ZxValue layers = field(r, page, "layers");
    if (layers.type == ZX_ARRAY) {
      for (size_t i = 0; i < layers.heap->length; i++) {
        ZxValue layer = layers.heap->items[i];
        picture = image(resource(r, field(r, layer, "picture")));
        if (!picture) {
          return 0;
        }
        draw_image(draw, picture, x + number(r, layer, "x", 0) * scale,
                   48 + number(r, layer, "y", 0) * scale,
                   number(r, layer, "width", 0) * scale,
                   number(r, layer, "height", 0) * scale);
        cairo_surface_destroy(picture);
      }
    }
  } else if (field(r, page, "picture").type != ZX_VOID) {
    return 0;
  }
  ZxValue value = field(r, page, "caption");
  char *text = value.type == ZX_STRING ? zx_to_utf8(r, value) : NULL;
  cairo_set_source_rgb(draw, 0.22, 0.19, 0.15);
  double size = 20;
  while (text && size >= 10 &&
         !caption(draw, text, left, bottom + 12, span, height - bottom - 90, size, 0)) {
    size--;
  }
  int ok = !text || (size >= 10 && caption(draw, text, left, bottom + 12, span,
                                           height - bottom - 90, size, 1));
  free(text);
  char number_text[24];
  snprintf(number_text, sizeof number_text, "%d", folio);
  cairo_set_font_size(draw, 10);
  cairo_move_to(draw, width / 2 - 4, height - 28);
  cairo_show_text(draw, number_text);
  cairo_show_page(draw);
  return ok && cairo_status(draw) == CAIRO_STATUS_SUCCESS;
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
  int file = mkstemps(path, 4);
  if (file < 0) {
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    return zx_utf8(r, "{\"error\":\"file\"}");
  }
  close(file);
  cairo_font_face_t *typeface = cairo_ft_font_face_create_for_ft_face(face, 0);
  cairo_surface_t *pdf = cairo_pdf_surface_create(path, 595.276, 841.890);
  cairo_t *draw = cairo_create(pdf);
  cairo_set_font_face(draw, typeface);
  ZxValue title = field(r, request, "title");
  char *name = title.type == ZX_STRING ? zx_to_utf8(r, title) : NULL;
  if (name) {
    cairo_pdf_surface_set_metadata(pdf, CAIRO_PDF_METADATA_TITLE, name);
  }
  free(name);
  int ok = 1, folio = 1;
  for (size_t i = 0; ok && i < pages.heap->length; i++) {
    ZxValue page = pages.heap->items[i];
    ZxValue right = field(r, page, "rightHand");
    if (right.type == ZX_BOOLEAN && right.number && folio % 2 == 0) {
      cairo_show_page(draw);
      folio++;
    }
    ok = render_page(r, draw, page, folio++);
  }
  cairo_destroy(draw);
  cairo_surface_finish(pdf);
  ok = ok && cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS;
  cairo_surface_destroy(pdf);
  cairo_font_face_destroy(typeface);
  FT_Done_Face(face);
  FT_Done_FreeType(library);
  if (!ok) {
    unlink(path);
    return zx_utf8(r, "{\"error\":\"render\"}");
  }
  ZxValue key = zx_utf8(r, "path"), value = zx_utf8(r, path);
  return zx_json_stringify(r, zx_object(r, &key, &value, 1));
#endif
}
