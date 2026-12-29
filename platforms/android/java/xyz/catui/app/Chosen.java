// Files and folders chosen by the player. Android gives the address of a document, and the rest of the app
// expects a path.
package xyz.catui.app;

import android.app.Activity;
import android.content.ActivityNotFoundException;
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
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

final class Chosen {
    static final int FOLDER = 0x0f01;  // Far from the request codes of SDL, which count up.

    private Chosen() {}

    // Implemented in platforms/android/folders.cpp.
    private static native void folder(boolean chosen, byte[] path);

    static boolean askFolder(Activity activity) {
        try {
            activity.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE).putExtra(Intent.EXTRA_LOCAL_ONLY, true), FOLDER);
            return true;
        } catch (ActivityNotFoundException e) {
            Log.e("catui", "no folder picker", e);
            return false;
        }
    }

    static void folderPicked(Intent data) {
        final Uri tree = data == null ? null : data.getData();
        final File found = tree == null ? null : at(tree, DocumentsContract.getTreeDocumentId(tree));
        final boolean usable = found != null && found.isDirectory() && found.canRead();
        if (tree != null && !usable) Log.e("catui", "not a folder that can be read: " + tree);
        folder(tree != null, usable ? found.getPath().getBytes(StandardCharsets.UTF_8) : null);
    }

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
        final File file = at(uri, DocumentsContract.getDocumentId(uri));
        return file != null && file.isFile() && file.canRead() ? file : null;
    }

    // Documents are named like "primary:CATui/roms", with the storage first.
    private static File at(Uri uri, String document) {
        final String[] id = document.split(":", 2);
        if (id.length < 2) return null;
        if (id[0].equals("raw")) return new File(id[1]);
        if (!"com.android.externalstorage.documents".equals(uri.getAuthority())) return null;
        return new File(id[0].equals("primary") ? Environment.getExternalStorageDirectory() : new File("/storage", id[0]), id[1]);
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
