// Files chosen by the player. Android gives the address of a document, and the rest of the app
// expects a path.
package xyz.catui.app;

import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

final class Chosen {
    private Chosen() {}

    static boolean needsPath(Intent data) { return data != null && data.getData() != null && "content".equals(data.getData().getScheme()); }

    // May copy the file, so don't call it on the main thread. An intent without data if it can't be read.
    static Intent withPath(Context context, Intent data) {
        final Uri uri = data.getData();
        File file = onStorage(context, uri);
        try {
            if (file == null) file = copy(context, uri);
        } catch (IOException | SecurityException e) {
            Log.e("catui", "not read: " + uri, e);
        }
        return file == null ? null : new Intent().setData(new Uri.Builder().path(file.getPath()).build());
    }

    private static File onStorage(Context context, Uri uri) {
        if (!DocumentsContract.isDocumentUri(context, uri)) return null;
        final String[] id = DocumentsContract.getDocumentId(uri).split(":", 2);
        if (id.length < 2) return null;
        File file = null;
        if (id[0].equals("raw")) file = new File(id[1]);
        else if ("com.android.externalstorage.documents".equals(uri.getAuthority()))
            file = new File(id[0].equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage", id[0]), id[1]);
        return file != null && file.isFile() && file.canRead() ? file : null;
    }

    private static File copy(Context context, Uri uri) throws IOException {
        String name = "file";
        try (Cursor found = context.getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (found != null && found.moveToFirst() && found.getString(0) != null) name = new File(found.getString(0)).getName();
        }
        final File folder = new File(context.getCacheDir(), "chosen");
        folder.mkdirs();
        final File[] old = folder.listFiles();
        if (old != null) for (File f : old) f.delete();
        final File to = new File(folder, name);
        try (InputStream in = context.getContentResolver().openInputStream(uri)) {
            if (in == null) return null;
            Files.copy(in, to.toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
        return to;
    }
}
