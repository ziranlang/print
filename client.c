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

zx_value print_table(zx_value transport, zx_value title, zx_value lines,
                     zx_value preview) {
  zx_value no = zxv_boolean(0);
  if (!zxv_is_string(title) || zxv_length(title) < 1 || zxv_length(title) > 200 ||
      !zxv_is_array(lines) ||
      (!zxv_equal(preview, no) && !zxv_equal(preview, zxv_boolean(1)))) {
    return no;
  }
  double rows = zxv_length(lines);
  if (rows < 1 || rows > 100000) {
    return no;
  }
  double columns = 0;
  double units = 0;
  for (int i = 0; i < rows; i++) {
    zx_value row = zxv_get(lines, zxv_number(i));
    if (!zxv_is_array(row)) {
      return no;
    }
    if (!i) {
      columns = zxv_length(row);
    }
    if (columns < 1 || rows * columns > 100000 || zxv_length(row) != columns) {
      return no;
    }
    for (int j = 0; j < columns; j++) {
      zx_value cell = zxv_get(row, zxv_number(j));
      if (!zxv_is_string(cell)) {
        return no;
      }
      units += zxv_length(cell);
      if (units > 1000000) {
        return no;
      }
    }
  }
  zx_value body = print_request("table");
  zxv_set(body, zxv_string("title"), title);
  zxv_set(body, zxv_string("lines"), lines);
  zxv_set(body, zxv_string("preview"), preview);
  zx_value reply = send_request(transport, body);
  if (!zxv_is_string(reply)) {
    return no;
  }
  zx_value result = parse_reply(reply);
  return zxv_boolean(!zxv_equal(result, zxv_null()) &&
                     zxv_equal(zxv_typeof(result), zxv_string("object")) &&
                     zxv_equal(zxv_get(result, zxv_string("opened")), zxv_boolean(1)));
}
