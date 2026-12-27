package com.ziran.modules;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.pdf.PdfDocument;
import android.graphics.pdf.PdfRenderer;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.print.PageRange;
import android.print.PrintAttributes;
import android.print.PrintDocumentAdapter;
import android.print.PrintDocumentInfo;
import android.print.PrintManager;
import android.provider.OpenableColumns;
import com.ziran.app.MainThread;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import org.json.JSONArray;
import org.json.JSONObject;

public final class Print {
    private final Context context;
    private final AtomicReference<Activity> window;
    public Print(Context context, AtomicReference<Activity> window) {
        this.context = context;
        this.window = window;
    }
    private File exportRoot() throws Exception {
        File root = new File(context.getCacheDir(), "ziran-print");
        if (!root.isDirectory() && !root.mkdirs())
            throw new IOException("export-directory");
        return root;
    }
    public synchronized String call(String input) {
        try {
            JSONObject q = new JSONObject(input);
            if ("collect".equals(q.optString("op")))
                return collect(q).toString();
            if ("open".equals(q.optString("op")))
                return open(q).toString();
            if ("table".equals(q.optString("op"))) {
                submit(q);
                return "{\"opened\":true}";
            }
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
        AtomicReference<Exception> failure = new AtomicReference<>();
        Runnable launch = () -> {
            try {
                activity.startActivity(intent);
            } catch (Exception error) {
                failure.set(error);
            }
        };
        if (!MainThread.run(launch, 10, TimeUnit.SECONDS))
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
    private static void writeTable(JSONObject plan, PageRange[] ranges,
        ParcelFileDescriptor dest, CancellationSignal cancel,
        PrintDocumentAdapter.WriteResultCallback result) {
        PdfDocument pdf = new PdfDocument();
        try (FileOutputStream out = new FileOutputStream(dest.getFileDescriptor())) {
            JSONArray pages = plan.getJSONArray("pages");
            Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            paint.setStrokeWidth(0.5f);
            ArrayList<PageRange> written = new ArrayList<>();
            for (int p = 0; p < pages.length(); p++) {
                if (cancel.isCanceled()) {
                    result.onWriteCancelled();
                    return;
                }
                boolean selected = false;
                for (PageRange range : ranges)
                    selected |= range.getStart() <= p && p <= range.getEnd();
                if (!selected)
                    continue;
                JSONArray boxes = pages.getJSONArray(p);
                PdfDocument.Page page = pdf.startPage(new PdfDocument.PageInfo.Builder(
                    plan.getInt("width"), plan.getInt("height"), p + 1).create());
                try {
                    Canvas canvas = page.getCanvas();
                    for (int i = 0; i < boxes.length(); i += 6) {
                        int x = boxes.getInt(i), y = boxes.getInt(i + 1);
                        int w = boxes.getInt(i + 2), h = boxes.getInt(i + 3);
                        if (i > 0) {
                            paint.setStyle(Paint.Style.STROKE);
                            paint.setColor(0xffaaaaaa);
                            canvas.drawRect(x, y, x + w, y + h, paint);
                        }
                        paint.setStyle(Paint.Style.FILL);
                        paint.setColor(0xff000000);
                        paint.setTextSize(boxes.getInt(i + 4));
                        canvas.save();
                        canvas.clipRect(x + 2, y, x + w - 2, y + h);
                        canvas.drawText(boxes.getString(i + 5), x + 3,
                            y + 2 - paint.ascent(), paint);
                        canvas.restore();
                    }
                } finally {
                    pdf.finishPage(page);
                }
                written.add(new PageRange(p, p));
            }
            pdf.writeTo(out);
            result.onWriteFinished(written.toArray(new PageRange[0]));
        } catch (Exception error) {
            result.onWriteFailed(error.getMessage());
        } finally {
            pdf.close();
        }
    }
    private JSONObject submit(JSONObject q) throws Exception {
        Activity activity = window.get();
        if (activity == null)
            throw new IllegalStateException("activity");
        final File file;
        final int count;
        if ("table".equals(q.optString("op"))) {
            file = null;
            count = q.getJSONArray("pages").length();
        } else {
            file = new File(q.getString("path"));
            if (!file.isAbsolute() || !file.getName().endsWith(".pdf"))
                throw new IllegalArgumentException("path");
            try (ParcelFileDescriptor fd =
                     ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
                PdfRenderer renderer = new PdfRenderer(fd)) {
                count = renderer.getPageCount();
            }
        }
        String title = q.optString("title", "Document");
        AtomicReference<Exception> failure = new AtomicReference<>();
        Runnable run = () -> {
            try {
                PrintManager manager =
                    (PrintManager) activity.getSystemService(Context.PRINT_SERVICE);
                if (manager == null)
                    throw new IllegalStateException("print-service");
                if (manager.print(title,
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
                            if (file == null) {
                                writeTable(q, ranges, dest, cancel, result);
                                return;
                            }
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
                        .build()) == null)
                    throw new IllegalStateException("print-dialog");
            } catch (Exception error) {
                failure.set(error);
            }
        };
        if (!MainThread.run(run, 10, TimeUnit.SECONDS))
            throw new IllegalStateException("print-timeout");
        if (failure.get() != null)
            throw failure.get();
        // Opening Android's print dialog is a preview, not physical submission.
        return new JSONObject().put("printed", true).put("preview", true);
    }
    public synchronized void close() {
    }
}
