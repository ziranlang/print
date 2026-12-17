#include <ziran_value.h>

static zx_value print_request(const char *op) {
  zx_value body = zxv_object();
  zxv_set(body, zxv_string("op"), zxv_string(op));
  return body;
}

static zx_value send_request(zx_value transport, zx_value body) {
  return zxv_call1(transport, zxv_json_stringify(body));
}

static zx_value parse_reply(zx_value reply) {
  return zxv_get(zxv_json_parse_safe(reply), zxv_string("value"));
}

zx_value print_collect(zx_value transport, zx_value files, zx_value title) {
  zx_value body = print_request("collect");
  zxv_set(body, zxv_string("files"), files);
  zxv_set(body, zxv_string("title"), title);
  return zxv_get(parse_reply(send_request(transport, body)), zxv_string("path"));
}

zx_value print_open(zx_value transport, zx_value path) {
  zx_value body = print_request("open");
  zxv_set(body, zxv_string("path"), path);
  return zxv_boolean(zxv_equal(
      zxv_get(parse_reply(send_request(transport, body)), zxv_string("opened")),
      zxv_boolean(1)));
}

zx_value print_pdf_result(zx_value transport, zx_value path, zx_value title,
                          zx_value layout) {
  zx_value body = print_request("print");
  zxv_set(body, zxv_string("layout"), layout);
  zxv_set(body, zxv_string("path"), path);
  zxv_set(body, zxv_string("title"), title);
  zx_value reply = send_request(transport, body);
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  zx_value result = parse_reply(reply);
  if (zxv_equal(result, zxv_null()) ||
      !zxv_equal(zxv_typeof(result), zxv_string("object"))) {
    return zxv_undefined();
  }
  zx_value yes = zxv_boolean(1);
  if (!zxv_equal(zxv_get(result, zxv_string("printed")), yes)) {
    return zxv_undefined();
  }
  return zxv_equal(zxv_get(result, zxv_string("preview")), yes)
             ? zxv_string("preview")
             : zxv_string("submitted");
}

zx_value print_pdf(zx_value transport, zx_value path, zx_value title) {
  return zxv_boolean(
      zxv_is_string(print_pdf_result(transport, path, title, zxv_undefined())));
}

zx_value print_export_book(zx_value transport, zx_value pages, zx_value title,
                           zx_value font, zx_value layout, zx_value preview) {
  zx_value body = print_request("book");
  zxv_set(body, zxv_string("layout"), layout);
  zxv_set(body, zxv_string("preview"), preview);
  zxv_set(body, zxv_string("pages"), pages);
  zxv_set(body, zxv_string("title"), title);
  zxv_set(body, zxv_string("font"), font);
  zx_value reply = send_request(transport, body);
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  return zxv_get(parse_reply(reply),
                 zxv_string(zxv_equal(preview, zxv_boolean(1)) ? "image" : "path"));
}
