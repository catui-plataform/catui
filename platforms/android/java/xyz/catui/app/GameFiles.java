// Lets the app of an emulator read a game. It only gets the file it was given permission for
// (Launcher.play), so the player doesn't have to give it access to the games folder.
package xyz.catui.app;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;

import java.io.File;
import java.io.FileNotFoundException;

public final class GameFiles extends ContentProvider {
    // The filters of the emulators ask for this type.
    private static final String TYPE = "application/octet-stream";

    static Uri uri(String owner, File file) { return new Uri.Builder().scheme("content").authority(owner + ".games").path(file.getPath()).build(); }

    @Override
    public boolean onCreate() { return true; }

    @Override
    public String getType(Uri uri) { return TYPE; }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!mode.equals("r")) throw new FileNotFoundException("read only: " + uri);
        return ParcelFileDescriptor.open(new File(uri.getPath()), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    // Emulators identify the format by the extension of the name.
    @Override
    public Cursor query(Uri uri, String[] columns, String where, String[] with, String order) {
        final File file = new File(uri.getPath());
        final String[] asked = columns != null ? columns : new String[] {Document.COLUMN_DISPLAY_NAME, Document.COLUMN_SIZE};
        final Object[] row = new Object[asked.length];
        for (int i = 0; i < asked.length; ++i) {
            switch (asked[i]) {
                case Document.COLUMN_DISPLAY_NAME: row[i] = file.getName(); break;
                case Document.COLUMN_SIZE: row[i] = file.length(); break;
                case Document.COLUMN_LAST_MODIFIED: row[i] = file.lastModified(); break;
                case Document.COLUMN_DOCUMENT_ID: row[i] = file.getPath(); break;
                case Document.COLUMN_MIME_TYPE: row[i] = TYPE; break;
                default: break;
            }
        }
        final MatrixCursor found = new MatrixCursor(asked, 1);
        if (file.isFile()) found.addRow(row);
        return found;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) { return null; }

    @Override
    public int update(Uri uri, ContentValues values, String where, String[] with) { return 0; }

    @Override
    public int delete(Uri uri, String where, String[] with) { return 0; }
}
