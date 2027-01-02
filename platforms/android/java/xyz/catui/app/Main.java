// Android activity, based on SDL's. Sets up what the rest of the app expects: folders (passed as
// environment variables, see core/platform.cpp), assets as regular files, and the games folder.
package xyz.catui.app;

import android.Manifest;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothProfile;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.graphics.PixelFormat;
import android.net.ConnectivityManager;
import android.net.NetworkCapabilities;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.VibrationEffect;
import android.os.SystemClock;
import android.os.Vibrator;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.WindowManager;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

import org.libsdl.app.SDLActivity;

public class Main extends SDLActivity {
    private File assets;
    private static boolean alive;
    private Launcher launcher;
    private DiscordLink discord;
    private static final long HIDDEN = Long.MAX_VALUE;
    private long shown = HIDDEN;  // When it came to the front.

    @Override
    protected void onCreate(Bundle state) {
        launcher = new Launcher(this);
        discord = new DiscordLink(getApplicationContext());
        // For the player CATui is still open (App::resume): Android ended the process, or the first
        // press of the home button opens the other entry of the manifest, and SDL ends this one.
        final File again = new File(getCacheDir(), "again");
        if (again.delete() || state != null) set("CATUI_RESUMES", "1");
        if (alive) keep(again);
        alive = true;
        assets = new File(getFilesDir(), "assets");
        final File games = new File(Environment.getExternalStorageDirectory(), "CATui");
        set("CATUI_ASSETS", assets.getPath());
        set("HOME", games.getPath());
        // Use separate folders for tests.
        final String test = developing() ? getIntent().getStringExtra("test") : null;
        final File mine = test != null ? new File(getCacheDir(), new File(test).getName()) : getFilesDir();
        set("XDG_CONFIG_HOME", new File(mine, "config").getPath());
        set("XDG_DATA_HOME", new File(mine, "data").getPath());
        set("TMPDIR", getCacheDir().getPath());
        // Variables for that test, like the server of a party.
        final String given = test != null ? getIntent().getStringExtra("env") : null;
        for (String one : given != null ? given.split(" ") : new String[0])
            if (one.indexOf('=') > 0) set(one.substring(0, one.indexOf('=')), one.substring(one.indexOf('=') + 1));
        set("LANG", Locale.getDefault().getLanguage());
        if (checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED) new File(games, "roms").mkdirs();
        else requestPermissions(new String[] {Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE}, 1);
        super.onCreate(state);
        // So a game can be seen through the window, from the layer under it (session/underlay).
        if (Build.VERSION.SDK_INT >= 29 && Build.SUPPORTED_64_BIT_ABIS.length > 0 && mSurface != null) mSurface.getHolder().setFormat(PixelFormat.TRANSLUCENT);
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] asked, int[] given) {
        if (request != 1) super.onRequestPermissionsResult(request, asked, given);
        else if (given.length > 0 && given[0] == PackageManager.PERMISSION_GRANTED) new File(System.getenv("HOME"), "roms").mkdirs();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request == Chosen.FOLDER) {
            Chosen.folderPicked(result == RESULT_OK ? data : null);
            return;
        }
        if (!Chosen.needsPath(data)) {
            super.onActivityResult(request, result, data);
            return;
        }
        new Thread(() -> {
            final Intent file = Chosen.withPath(this, data);
            runOnUiThread(() -> super.onActivityResult(request, result, file));
        }).start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        launcher.resumed();
        asked = false;  // The surface is another one.
    }

    @Override
    protected void onStart() {
        super.onStart();
        shown = SystemClock.uptimeMillis();
    }

    @Override
    protected void onStop() {
        super.onStop();
        shown = HIDDEN;
        discord.close();  // Nothing is being played. It opens again when the player comes back.
    }

    // The home button also brings CATui back from another app, sometimes with two intents. Only a
    // press while CATui is in front is for its screens.
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (SystemClock.uptimeMillis() - shown > 1000) launcher.received(intent);
    }

    // SDL only ignores it once the app has started, and closing the home screen restarts it.
    @Override
    public void onBackPressed() {}

    // Called from platforms/android/folders.cpp.
    boolean chooseFolder() { return Chosen.askFolder(this); }

    // Called from platforms/android/discord_link.cpp.
    DiscordLink discord() { return discord; }

    // Called from platforms/android/launcher.cpp.
    Launcher launcher() { return launcher; }

    private volatile boolean fastest, asked;

    // Called from platforms/android/screen_rate.cpp.
    float screenRate(boolean fast) {
        final Display display = getWindowManager().getDefaultDisplay();
        if (fast != fastest || !asked) {
            fastest = fast;
            asked = true;
            Display.Mode best = display.getMode();
            for (Display.Mode m : display.getSupportedModes())
                if (m.getPhysicalWidth() == best.getPhysicalWidth() && m.getPhysicalHeight() == best.getPhysicalHeight() && m.getRefreshRate() > best.getRefreshRate()) best = m;
            final int mode = fast ? best.getModeId() : 0;  // 0: the one of the system
            final float rate = fast ? best.getRefreshRate() : 0;
            runOnUiThread(() -> {
                final WindowManager.LayoutParams about = getWindow().getAttributes();
                about.preferredDisplayModeId = mode;
                getWindow().setAttributes(about);
                // Some systems (MIUI) ignore the window and look at what is drawn.
                final Surface surface = mSurface != null ? mSurface.getHolder().getSurface() : null;
                if (surface == null || !surface.isValid()) asked = false;
                else if (Build.VERSION.SDK_INT >= 30) surface.setFrameRate(rate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            });
        }
        return display.getRefreshRate();
    }

    // Called from platforms/android/haptics.cpp. level: 0 to 2.
    boolean vibrates() {
        final Vibrator vibrator = getSystemService(Vibrator.class);
        return vibrator != null && vibrator.hasVibrator();
    }

    void vibrate(int level) {
        final int[] effects = {VibrationEffect.EFFECT_TICK, VibrationEffect.EFFECT_CLICK, VibrationEffect.EFFECT_HEAVY_CLICK};
        final VibrationEffect effect = Build.VERSION.SDK_INT >= 29 ? VibrationEffect.createPredefined(effects[level])
                : VibrationEffect.createOneShot(10 + 8 * level, VibrationEffect.DEFAULT_AMPLITUDE);
        getSystemService(Vibrator.class).vibrate(effect);
    }

    // called from platforms/android/device_status.cpp
    // in dBm, 0 if disconnected, 1 without an adapter or with a cable
    int wifiSignal() {
        if (!getPackageManager().hasSystemFeature(PackageManager.FEATURE_WIFI)) return 1;
        final ConnectivityManager networks = getSystemService(ConnectivityManager.class);
        final NetworkCapabilities now = networks.getNetworkCapabilities(networks.getActiveNetwork());
        if (now == null) return 0;
        if (now.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) return 1;
        if (!now.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) return 0;
        return Math.min(-1, getApplicationContext().getSystemService(WifiManager.class).getConnectionInfo().getRssi());
    }

    // 0 off, 1 on, 2 connected
    int bluetooth() {
        final BluetoothAdapter adapter = BluetoothAdapter.getDefaultAdapter();
        if (adapter == null || !adapter.isEnabled()) return 0;
        try {
            final int controllers = 4;  // BluetoothProfile.HID_HOST, hidden in the SDK
            for (int profile : new int[] {BluetoothProfile.A2DP, BluetoothProfile.HEADSET, controllers})
                if (adapter.getProfileConnectionState(profile) == BluetoothProfile.STATE_CONNECTED) return 2;
        } catch (SecurityException e) {
            // the player can deny it since Android 12
        }
        return 1;
    }

    @Override
    protected String[] getLibraries() { return new String[] {"SDL3", "main"}; }

    // Command line arguments, for development: am start -n xyz.catui.app/.Main --esa args
    // window,out.png,...
    @Override
    protected String[] getArguments() {
        final String[] args = developing() ? getIntent().getStringArrayExtra("args") : null;
        return args != null ? args : new String[0];
    }

    @Override
    protected void main() {
        try {
            unpack();
        } catch (IOException | PackageManager.NameNotFoundException e) {
            Log.e("catui", "the assets were not opened", e);
        }
        super.main();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        launcher.destroyed();
        // Static state isn't reset when the activity is opened again, so end the process.
        System.exit(0);
    }

    private boolean developing() { return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0; }

    private static void set(String name, String value) {
        try {
            Os.setenv(name, value, true);
        } catch (ErrnoException e) {
            Log.e("catui", name, e);
        }
    }

    // Extracts the assets once per install, since they have to be mapped, listed and passed to
    // other processes.
    private void unpack() throws IOException, PackageManager.NameNotFoundException {
        final File mark = new File(getFilesDir(), "assets.of");
        final byte[] now = Long.toString(getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime).getBytes(StandardCharsets.UTF_8);
        if (mark.exists() && java.util.Arrays.equals(Files.readAllBytes(mark.toPath()), now)) return;
        clear(assets);
        try (InputStream in = getAssets().open("assets.zip"); ZipInputStream zip = new ZipInputStream(in)) {
            final byte[] part = new byte[1 << 16];
            for (ZipEntry e; (e = zip.getNextEntry()) != null;) {
                final File to = new File(assets, e.getName());
                if (e.isDirectory()) continue;
                to.getParentFile().mkdirs();
                try (OutputStream out = new BufferedOutputStream(new FileOutputStream(to), 1 << 16)) {
                    for (int n; (n = zip.read(part)) > 0;) out.write(part, 0, n);
                }
            }
        }
        Files.write(mark.toPath(), now);
    }

    private static void keep(File mark) {
        try {
            mark.createNewFile();
        } catch (IOException e) {
            Log.e("catui", "not kept", e);
        }
    }

    private static void clear(File folder) {
        final File[] all = folder.listFiles();
        if (all != null) for (File f : all) clear(f);
        folder.delete();
    }
}
