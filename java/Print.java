package com.ziran.modules;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.pdf.PdfDocument;
import android.graphics.pdf.PdfRenderer;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.print.PageRange;
import android.print.PrintAttributes;
import android.print.PrintDocumentAdapter;
import android.print.PrintDocumentInfo;
import android.print.PrintManager;
import android.provider.OpenableColumns;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import org.json.JSONArray;
import org.json.JSONObject;

/** Android device painter. Geometry follows print/book.c, in sheet millimetres. */
public final class Print {
    private final Context context;
    private final AtomicReference<Activity> window;
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private byte[] fontBytes, preview;
    private ByteBuffer sfnt;
    private int cmap;
    private final ArrayList<byte[]> images = new ArrayList<>();
    private final ArrayList<String> imageFormats = new ArrayList<>();
    private long imageBytes;
    private File fontFile;

    public Print(Context context, AtomicReference<Activity> window) {
        this.context = context;
        this.window = window;
    }
    public synchronized void clearImages() {
        images.clear();
        imageFormats.clear();
        imageBytes = 0;
    }
    private static int graySize(byte[] bytes, int offset) {
        if (bytes.length < 8)
            throw new IllegalArgumentException("image-gray");
        return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).getInt(offset);
    }
    public synchronized long setImage(byte[] bytes, String mime) {
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        boolean gray = "image/x-ziran-gray".equals(mime);
        if (gray) {
            options.outWidth = graySize(bytes, 0);
            options.outHeight = graySize(bytes, 4);
        } else {
            BitmapFactory.decodeByteArray(bytes, 0, bytes.length, options);
        }
        long pixels = (long) options.outWidth * options.outHeight;
        if (options.outWidth <= 0 || options.outHeight <= 0
            || pixels > 16L * 1024 * 1024
            || bytes.length > 128L * 1024 * 1024 - imageBytes)
            throw new IllegalArgumentException("image-dimensions");
        if (gray && pixels + 8 != bytes.length)
            throw new IllegalArgumentException("image-gray");
        // Retain encoded bytes, decoding one illustration at a time while painting.
        images.add(bytes);
        imageFormats.add(mime);
        imageBytes += bytes.length;
        return ((long) options.outWidth << 32) | (options.outHeight & 0xffffffffL);
    }
    private int u16(int at) {
        return sfnt.getShort(at) & 65535;
    }
    private long u32(int at) {
        return sfnt.getInt(at) & 0xffffffffL;
    }
    private int offset(long at) {
        if (at < 0 || at >= sfnt.capacity())
            throw new IllegalArgumentException("font-offset");
        return (int) at;
    }
    public synchronized void setFont(byte[] bytes) throws Exception {
        // Read the supplied font's own cmap: Paint.hasGlyph also searches Android
        // system fonts and therefore cannot enforce the no-substitution contract.
        cmap = 0;
        sfnt = ByteBuffer.wrap(bytes).order(ByteOrder.BIG_ENDIAN);
        int tables = u16(4);
        for (int i = 0; i < tables; i++) {
            int record = 12 + i * 16;
            if (sfnt.getInt(record) != 0x636d6170)
                continue;
            int base = offset(u32(record + 8));
            int entries = u16(base + 2);
            for (int j = 0; j < entries; j++) {
                int entry = base + 4 + j * 8;
                int platform = u16(entry), encoding = u16(entry + 2);
                if (platform != 0
                    && !(platform == 3 && (encoding == 1 || encoding == 10)))
                    continue;
                int sub = offset(base + u32(entry + 4));
                int format = u16(sub);
                if (format == 12 || (format == 4 && cmap == 0))
                    cmap = sub;
            }
        }
        if (cmap == 0)
            throw new IllegalArgumentException("font-cmap");
        File next = File.createTempFile("ziran-font-", ".ttf", context.getCacheDir());
        try (FileOutputStream out = new FileOutputStream(next)) {
            out.write(bytes);
        }
        try {
            ink.setTypeface(Typeface.createFromFile(next));
        } catch (RuntimeException error) {
            next.delete();
            throw error;
        }
        if (fontFile != null)
            fontFile.delete();
        fontFile = next;
        fontBytes = bytes;
    }
    private boolean glyph(int code) {
        if (u16(cmap) == 12) {
            long groups = u32(cmap + 12);
            if (groups > fontBytes.length / 12)
                throw new IllegalArgumentException("font-cmap");
            for (int i = 0; i < groups; i++) {
                int at = cmap + 16 + i * 12;
                if (code >= u32(at) && code <= u32(at + 4))
                    return u32(at + 8) + code - u32(at) != 0;
            }
        } else if (code <= 65535) {
            int count = u16(cmap + 6) / 2;
            int ends = cmap + 14, starts = ends + count * 2 + 2;
            int deltas = starts + count * 2, offsets = deltas + count * 2;
            for (int i = 0; i < count; i++) {
                if (code < u16(starts + i * 2) || code > u16(ends + i * 2))
                    continue;
                int offset = u16(offsets + i * 2);
                int value = offset == 0
                    ? code
                    : u16(offsets + i * 2 + offset + 2 * (code - u16(starts + i * 2)));
                return value != 0 && ((value + u16(deltas + i * 2)) & 65535) != 0;
            }
        }
        return false;
    }
    private void text(Canvas c, String text, float x, float baseline, float width,
        float size, boolean centered) {
        if (text.isEmpty())
            return;
        for (int at = 0; at < text.length();) {
            int code = text.codePointAt(at);
            if (!glyph(code))
                throw new IllegalArgumentException("font-glyph");
            at += Character.charCount(code);
        }
        ink.setStyle(Paint.Style.FILL);
        ink.setColor(Color.rgb(51, 51, 51));
        ink.setTextSize(size);
        int end = text.length();
        while (end > 0 && ink.measureText(text, 0, end) > width)
            end = text.offsetByCodePoints(end, -1);
        if (centered && end != text.length())
            throw new IllegalArgumentException("heading-width");
        c.drawText(text, 0, end,
            centered ? x + (width - ink.measureText(text, 0, end)) / 2 : x, baseline,
            ink);
    }
    private static float number(JSONObject o, String key, double initial) {
        double value = o.optDouble(key, initial);
        if (Double.isNaN(value) || Double.isInfinite(value))
            throw new IllegalArgumentException(key);
        return (float) value;
    }
    public synchronized double measure(String text, double size) {
        ink.setTextSize((float) size);
        return ink.measureText(text);
    }
    private void ruleOps(Canvas c, JSONArray ops) throws Exception {
        Path path = new Path();
        Matrix matrix = new Matrix();
        ArrayDeque<Matrix> matrices = new ArrayDeque<>();
        ArrayDeque<Paint> paints = new ArrayDeque<>();
        boolean newSubPath = false;
        for (int i = 0; i < ops.length(); i++) {
            JSONArray cmd = ops.getJSONArray(i);
            int op = cmd.getInt(0);
            float a = (float) cmd.getDouble(1), b = (float) cmd.getDouble(2),
                  d = (float) cmd.getDouble(3), e = (float) cmd.getDouble(4),
                  f = (float) cmd.getDouble(5);
            switch (op) {
                case 0:
                    c.save();
                    matrices.push(new Matrix(matrix));
                    paints.push(new Paint(ink));
                    break;
                case 1:
                    c.restore();
                    matrix = matrices.pop();
                    ink.set(paints.pop());
                    break;
                case 2: {
                    Path clip = new Path();
                    clip.addRect(a, b, a + d, b + e, Path.Direction.CW);
                    clip.transform(matrix);
                    c.clipPath(clip);
                    break;
                }
                case 3:
                    ink.setColor(Color.rgb(
                        Math.round(a * 255), Math.round(b * 255), Math.round(d * 255)));
                    break;
                case 4:
                    ink.setStrokeWidth(a);
                    break;
                case 5:
                case 6: {
                    float[] point = {a, b};
                    matrix.mapPoints(point);
                    if (op == 5)
                        path.moveTo(point[0], point[1]);
                    else
                        path.lineTo(point[0], point[1]);
                    break;
                }
                case 7: {
                    if (cmd.length() == 8) {
                        Matrix inverse = new Matrix();
                        if (!matrix.invert(inverse))
                            throw new IllegalArgumentException("art-matrix");
                        path.transform(inverse);
                        path.arcTo(new RectF(a - d, b - d, a + d, b + d),
                            (float) Math.toDegrees(e), (float) Math.toDegrees(f - e),
                            newSubPath);
                        path.transform(matrix);
                        newSubPath = false;
                        break;
                    }
                    Path arc = new Path();
                    arc.addArc(new RectF(a - d, b - d, a + d, b + d),
                        (float) Math.toDegrees(e), (float) Math.toDegrees(f - e));
                    arc.transform(matrix);
                    path.addPath(arc);
                    break;
                }
                case 8:
                    path.close();
                    break;
                case 9:
                case 10:
                    ink.setStyle(op == 9 ? Paint.Style.FILL : Paint.Style.STROKE);
                    c.drawPath(path, ink);
                    path.reset();
                    break;
                case 11:
                    matrix.preTranslate(a, b);
                    break;
                case 12:
                    matrix.preScale(a, b);
                    break;
                case 13: {
                    String value = cmd.getString(6);
                    for (int at = 0; at < value.length();) {
                        int code = value.codePointAt(at);
                        if (!glyph(code))
                            throw new IllegalArgumentException("font-glyph");
                        at += Character.charCount(code);
                    }
                    c.save();
                    c.concat(matrix);
                    ink.setStyle(Paint.Style.FILL);
                    ink.setTextSize(d);
                    c.drawText(value, a, b, ink);
                    c.restore();
                    break;
                }
                case 14: {
                    int id = Math.round(f);
                    byte[] bytes = images.get(id);
                    Bitmap image;
                    if ("image/x-ziran-gray".equals(imageFormats.get(id))) {
                        int w = graySize(bytes, 0), h = graySize(bytes, 4);
                        int[] pixels = new int[w * h];
                        for (int n = 0; n < pixels.length; n++) {
                            int v = bytes[8 + n] & 255;
                            pixels[n] = Color.rgb(v, v, v);
                        }
                        image =
                            Bitmap.createBitmap(pixels, w, h, Bitmap.Config.ARGB_8888);
                    } else {
                        image = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
                    }
                    if (image == null)
                        throw new IllegalArgumentException("image-decode");
                    c.save();
                    try {
                        c.concat(matrix);
                        c.clipRect(a, b, a + d, b + e);
                        // Crop the uniformly scaled source, preserving its aspect.
                        float scale = d / image.getWidth();
                        Paint bitmapInk = new Paint(Paint.FILTER_BITMAP_FLAG);
                        c.drawBitmap(image, null,
                            new RectF(a, b, a + d, b + image.getHeight() * scale),
                            bitmapInk);
                    } finally {
                        c.restore();
                        image.recycle();
                    }
                    break;
                }
                case 15: {
                    float[] points = {a, b, d, e, f, (float) cmd.getDouble(7)};
                    matrix.mapPoints(points);
                    path.cubicTo(points[0], points[1], points[2], points[3], points[4],
                        points[5]);
                    break;
                }
                case 16:
                    ink.setColor(Color.argb(Math.round(e * 255), Math.round(a * 255),
                        Math.round(b * 255), Math.round(d * 255)));
                    break;
                case 17:
                    matrix.preRotate((float) Math.toDegrees(a));
                    break;
                case 18:
                    newSubPath = true;
                    break;
                default:
                    throw new IllegalArgumentException("rule-op");
            }
        }
        if (!matrices.isEmpty())
            throw new IllegalArgumentException("rule-stack");
    }
    private void leaf(Canvas c, JSONObject page, float width, float height, int folio)
        throws Exception {
        if (page.optBoolean("blank"))
            return;
        JSONArray rules = page.optJSONArray("rules");
        if (rules != null) {
            ruleOps(c, page.getJSONArray("__ruleOps"));
            if (!page.optBoolean("hideFolio") && !page.optBoolean("cover"))
                text(c, Integer.toString(page.optInt("folio", folio)), 0, height - 8,
                    width, 3, true);
        } else {
            c.save();
            c.scale(25.4f / 72, 25.4f / 72);
            ruleOps(c, page.getJSONArray("__artOps"));
            c.restore();
        }
    }
    private File exportRoot() throws Exception {
        File root = new File(context.getCacheDir(), "ziran-print");
        if (!root.isDirectory() && !root.mkdirs())
            throw new IOException("export-directory");
        return root;
    }
    private JSONObject book(JSONObject q) throws Exception {
        if (fontBytes == null || !q.has("font"))
            throw new IllegalArgumentException("font");
        JSONArray pages = q.getJSONArray("pages");
        if (pages.length() == 0 || pages.length() > 2048)
            throw new IllegalArgumentException("pages");
        JSONObject layout = q.optJSONObject("layout");
        if (layout == null)
            layout = new JSONObject();
        boolean small = "A5".equals(layout.optString("paper"));
        boolean booklet = small && layout.optBoolean("booklet"),
                landscape = booklet || layout.optBoolean("landscape");
        boolean snap = q.optBoolean("preview");
        int slots = booklet ? 2 : 1;
        if (pages.length() % slots != 0 || (snap && pages.length() != slots))
            throw new IllegalArgumentException("pages");
        float shortEdge = small && !booklet ? 148.5f : 210,
              longEdge = small && !booklet ? 210 : 297;
        float sw = landscape ? longEdge : shortEdge,
              sh = landscape ? shortEdge : longEdge;
        int turns = (int) (Math.abs(number(layout, "turns", 0)) % 4);
        float outW = turns % 2 == 0 ? sw : sh, outH = turns % 2 == 0 ? sh : sw;
        PdfDocument doc = snap ? null : new PdfDocument();
        File output = null;
        Bitmap bitmap = null;
        try {
            if (!snap)
                output = File.createTempFile("ziran-book-", ".pdf", exportRoot());
            int folio = 1;
            for (int at = 0; at < pages.length(); at += slots) {
                PdfDocument.Page pdfPage = null;
                Canvas c;
                if (snap) {
                    float scale = 1024 / Math.max(outW, outH);
                    bitmap = Bitmap.createBitmap((int) Math.ceil(outW * scale),
                        (int) Math.ceil(outH * scale), Bitmap.Config.ARGB_8888);
                    c = new Canvas(bitmap);
                    c.scale(scale, scale);
                } else {
                    pdfPage = doc.startPage(new PdfDocument.PageInfo
                            .Builder(Math.round(outW * 72 / 25.4f),
                                Math.round(outH * 72 / 25.4f), at / slots + 1)
                            .create());
                    c = pdfPage.getCanvas();
                    c.scale(72 / 25.4f, 72 / 25.4f);
                }
                try {
                    String paper = layout.optString("previewPaperColor", "#FFFFFF");
                    if (snap && !paper.matches("#[0-9a-fA-F]{6}"))
                        throw new IllegalArgumentException("preview-paper-color");
                    c.drawColor(snap ? Color.parseColor(paper) : Color.WHITE);
                    c.save();
                    for (int n = 0; n < turns; n++) {
                        c.translate((turns - n) % 2 != 0 ? sh : sw, 0);
                        c.rotate(90);
                    }
                    for (int j = 0; j < slots; j++) {
                        c.save();
                        c.translate(j * sw / slots, 0);
                        c.clipRect(0, 0, sw / slots, sh);
                        leaf(c, pages.getJSONObject(at + j), sw / slots, sh, folio++);
                        c.restore();
                    }
                    if (booklet) {
                        ink.setColor(Color.GRAY);
                        ink.setStrokeWidth(.2f);
                        c.drawLine(sw / 2, 0, sw / 2, sh, ink);
                        if (layout.optBoolean("staples"))
                            for (int n = 1; n <= 3; n += 2) {
                                c.drawLine(sw / 2 - 1.8f, sh * n / 4, sw / 2 + 1.8f,
                                    sh * n / 4, ink);
                                c.drawLine(sw / 2, sh * n / 4 - 2.1f, sw / 2,
                                    sh * n / 4 + 2.1f, ink);
                            }
                    }
                    c.restore();
                } finally {
                    if (pdfPage != null)
                        doc.finishPage(pdfPage);
                }
            }
            if (snap) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, out))
                    throw new IllegalStateException("preview");
                preview = out.toByteArray();
                return new JSONObject().put("previewReady", true);
            }
            try (FileOutputStream out = new FileOutputStream(output)) {
                doc.writeTo(out);
            }
            return new JSONObject().put("path", output.getAbsolutePath());
        } catch (Exception error) {
            if (output != null)
                output.delete();
            throw error;
        } finally {
            clearImages();
            if (doc != null)
                doc.close();
            if (bitmap != null)
                bitmap.recycle();
        }
    }
    public synchronized byte[] takePreview() {
        byte[] result = preview;
        preview = null;
        return result;
    }
    public synchronized String call(String input) {
        try {
            JSONObject q = new JSONObject(input);
            if ("book".equals(q.optString("op")))
                return book(q).toString();
            if ("collect".equals(q.optString("op")))
                return collect(q).toString();
            if ("open".equals(q.optString("op")))
                return open(q).toString();
            if ("print".equals(q.optString("op")))
                return submit(q).toString();
            return "{\"error\":\"request\"}";
        } catch (Exception error) {
            return new JSONObjectError(error.getMessage()).text;
        }
    }
    private static final class JSONObjectError {
        final String text;
        JSONObjectError(String error) {
            String result = "{\"error\":\"render\"}";
            try {
                result = new JSONObject()
                             .put("error", error == null ? "render" : error)
                             .toString();
            } catch (Exception ignored) {
            }
            text = result;
        }
    }
    private static void pdfFile(File file) throws Exception {
        if (!file.isAbsolute() || !file.getName().endsWith(".pdf"))
            throw new IOException("pdf-path");
        try (FileInputStream in = new FileInputStream(file)) {
            byte[] head = new byte[5];
            if (in.read(head) != 5 || head[0] != '%' || head[1] != 'P' || head[2] != 'D'
                || head[3] != 'F' || head[4] != '-')
                throw new IOException("pdf-format");
        }
    }
    private JSONObject collect(JSONObject q) throws Exception {
        JSONArray files = q.getJSONArray("files");
        if (files.length() == 0 || files.length() > 2048)
            throw new IOException("files");
        File directory = File.createTempFile("ziran-export-", "", exportRoot());
        if (!directory.delete() || !directory.mkdir())
            throw new IOException("export-directory");
        java.util.ArrayList<File> created = new java.util.ArrayList<>();
        created.add(directory);
        try {
            for (int i = 0; i < files.length(); i++) {
                JSONObject item = files.getJSONObject(i);
                String name = item.getString("name");
                if (!name.matches("[A-Za-z0-9_-]+(?:/[A-Za-z0-9_-]+)*\\.pdf"))
                    throw new IOException("file-name");
                File source = new File(item.getString("path"));
                pdfFile(source);
                File target = new File(directory, name);
                File parent = target.getParentFile();
                if (!parent.isDirectory()) {
                    java.util.ArrayList<File> parents = new java.util.ArrayList<>();
                    for (File at = parent; !at.equals(directory) && !at.isDirectory();
                        at = at.getParentFile())
                        parents.add(at);
                    for (int j = parents.size() - 1; j >= 0; j--) {
                        File at = parents.get(j);
                        if (!at.mkdir())
                            throw new IOException("export-directory");
                        created.add(at);
                    }
                }
                if (!target.createNewFile())
                    throw new IOException("duplicate-name");
                created.add(target);
                try (FileInputStream in = new FileInputStream(source);
                    FileOutputStream out = new FileOutputStream(target)) {
                    byte[] bytes = new byte[32768];
                    int n;
                    while ((n = in.read(bytes)) != -1)
                        out.write(bytes, 0, n);
                }
            }
            return new JSONObject().put("path", directory.getAbsolutePath());
        } catch (Exception error) {
            for (int i = created.size() - 1; i >= 0; i--)
                created.get(i).delete();
            throw error;
        }
    }
    private JSONObject open(JSONObject q) throws Exception {
        Activity activity = window.get();
        if (activity == null)
            throw new IOException("window");
        File file = new File(q.getString("path")).getCanonicalFile();
        pdfFile(file);
        File root = exportRoot().getCanonicalFile();
        if (!file.getPath().startsWith(root.getPath() + File.separator))
            throw new IOException("export-path");
        String authority = context.getPackageName() + ".ziran.print";
        if (context.getPackageManager().resolveContentProvider(authority, 0) == null)
            throw new IOException("print-content-provider");
        String relative = file.getPath().substring(root.getPath().length() + 1);
        Uri uri = new Uri.Builder()
                      .scheme("content")
                      .authority(authority)
                      .appendPath("pdf")
                      .appendPath(relative)
                      .build();
        Intent intent = new Intent(Intent.ACTION_VIEW)
                            .setDataAndType(uri, "application/pdf")
                            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        intent.setClipData(ClipData.newRawUri("PDF", uri));
        CountDownLatch done = new CountDownLatch(1);
        AtomicReference<Exception> failure = new AtomicReference<>();
        Runnable launch = () -> {
            try {
                activity.startActivity(intent);
            } catch (Exception error) {
                failure.set(error);
            } finally {
                done.countDown();
            }
        };
        if (Looper.myLooper() == Looper.getMainLooper())
            launch.run();
        else
            new Handler(Looper.getMainLooper()).post(launch);
        if (!done.await(10, TimeUnit.SECONDS))
            throw new IOException("open-timeout");
        if (failure.get() != null)
            throw failure.get();
        return new JSONObject().put("opened", true);
    }
    /**
     * Register this provider with authority <application package>.ziran.print,
     * exported=false and grantUriPermissions=true in the host manifest.
     */
    public static final class PdfProvider extends ContentProvider {
        public boolean onCreate() {
            return true;
        }
        private File file(Uri uri) throws java.io.FileNotFoundException {
            try {
                java.util.List<String> parts = uri.getPathSegments();
                if (parts.size() != 2 || !parts.get(0).equals("pdf"))
                    throw new IOException("uri");
                File root = new File(getContext().getCacheDir(), "ziran-print")
                                .getCanonicalFile();
                File file = new File(root, parts.get(1)).getCanonicalFile();
                if (!file.getPath().startsWith(root.getPath() + File.separator))
                    throw new IOException("path");
                pdfFile(file);
                return file;
            } catch (Exception error) {
                throw new java.io.FileNotFoundException("pdf");
            }
        }
        public String getType(Uri uri) {
            return "application/pdf";
        }
        public ParcelFileDescriptor openFile(Uri uri, String mode)
            throws java.io.FileNotFoundException {
            if (!mode.equals("r"))
                throw new java.io.FileNotFoundException("read-only");
            return ParcelFileDescriptor.open(
                file(uri), ParcelFileDescriptor.MODE_READ_ONLY);
        }
        public Cursor query(Uri uri, String[] projection, String selection,
            String[] args, String order) {
            try {
                File file = file(uri);
                String[] columns = projection == null
                    ? new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}
                    : projection;
                MatrixCursor cursor = new MatrixCursor(columns, 1);
                Object[] values = new Object[columns.length];
                for (int i = 0; i < columns.length; i++)
                    if (columns[i].equals(OpenableColumns.DISPLAY_NAME))
                        values[i] = file.getName();
                    else if (columns[i].equals(OpenableColumns.SIZE))
                        values[i] = file.length();
                cursor.addRow(values);
                return cursor;
            } catch (Exception error) {
                return null;
            }
        }
        public Uri insert(Uri uri, ContentValues values) {
            throw new UnsupportedOperationException();
        }
        public int update(Uri uri, ContentValues values, String where, String[] args) {
            throw new UnsupportedOperationException();
        }
        public int delete(Uri uri, String where, String[] args) {
            throw new UnsupportedOperationException();
        }
    }
    private JSONObject submit(JSONObject q) throws Exception {
        Activity activity = window.get();
        File file = new File(q.getString("path"));
        if (activity == null || !file.isAbsolute() || !file.getName().endsWith(".pdf"))
            throw new IllegalArgumentException("path");
        final int count;
        try (ParcelFileDescriptor fd =
                 ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
            PdfRenderer renderer = new PdfRenderer(fd)) {
            count = renderer.getPageCount();
        }
        String title = q.optString("title", "Document");
        CountDownLatch ready = new CountDownLatch(1);
        AtomicReference<Exception> failure = new AtomicReference<>();
        Runnable run = () -> {
            try {
                PrintManager manager =
                    (PrintManager) activity.getSystemService(Context.PRINT_SERVICE);
                if (manager == null)
                    throw new IllegalStateException("print-service");
                manager.print(title,
                    new PrintDocumentAdapter() {
                        public void onLayout(PrintAttributes old, PrintAttributes next,
                            CancellationSignal cancel, LayoutResultCallback result,
                            Bundle extras) {
                            if (cancel.isCanceled()) {
                                result.onLayoutCancelled();
                                return;
                            }
                            result.onLayoutFinished(
                                new PrintDocumentInfo.Builder(title)
                                    .setContentType(
                                        PrintDocumentInfo.CONTENT_TYPE_DOCUMENT)
                                    .setPageCount(count)
                                    .build(),
                                true);
                        }
                        public void onWrite(PageRange[] ranges,
                            ParcelFileDescriptor dest, CancellationSignal cancel,
                            WriteResultCallback result) {
                            boolean all = false;
                            for (PageRange range : ranges) {
                                if (range.getStart() == 0
                                    && range.getEnd() >= count - 1)
                                    all = true;
                            }
                            if (!all) {
                                result.onWriteFailed(
                                    "Select all pages for this exported PDF");
                                return;
                            }
                            try (FileInputStream in = new FileInputStream(file);
                                FileOutputStream out =
                                    new FileOutputStream(dest.getFileDescriptor())) {
                                byte[] buffer = new byte[32768];
                                int n;
                                while ((n = in.read(buffer)) != -1) {
                                    if (cancel.isCanceled()) {
                                        result.onWriteCancelled();
                                        return;
                                    }
                                    out.write(buffer, 0, n);
                                }
                                result.onWriteFinished(
                                    new PageRange[] {PageRange.ALL_PAGES});
                            } catch (Exception error) {
                                result.onWriteFailed(error.getMessage());
                            }
                        }
                    },
                    new PrintAttributes.Builder()
                        .setMinMargins(PrintAttributes.Margins.NO_MARGINS)
                        .build());
            } catch (Exception error) {
                failure.set(error);
            } finally {
                ready.countDown();
            }
        };
        if (Looper.myLooper() == Looper.getMainLooper())
            run.run();
        else
            new Handler(Looper.getMainLooper()).post(run);
        if (!ready.await(10, TimeUnit.SECONDS))
            throw new IllegalStateException("print-timeout");
        if (failure.get() != null)
            throw failure.get();
        // Opening Android's print dialog is a preview, not physical submission.
        return new JSONObject().put("printed", true).put("preview", true);
    }
    public synchronized void close() {
        clearImages();
        if (fontFile != null)
            fontFile.delete();
        fontFile = null;
        fontBytes = null;
        sfnt = null;
        preview = null;
    }
}
