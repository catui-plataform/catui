// CATui as the home screen of the device, only if the player turns it on. The HOME entry of the
// manifest (activity-alias) stays disabled until then, so Android doesn't offer CATui as one.
package xyz.catui.app;

import android.app.Activity;
import android.app.role.RoleManager;
import android.content.ActivityNotFoundException;
import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.text.Collator;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class Launcher {
    static final String OPENED = "opened";  // Sent by our icon, not by the home button.
    private static final int ASK = 2;

    private final Activity activity;
    private final PackageManager packages;
    private final ComponentName home;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();

    // Implemented in platforms/android/launcher.cpp.
    private static native void changed(boolean on);
    private static native void homePressed();
    private static native void found(String[] ids, String[] names, String[] titles, String[] versions, String[] pictures);

    Launcher(Activity activity) {
        this.activity = activity;
        packages = activity.getPackageManager();
        home = new ComponentName(activity, activity.getPackageName() + ".Home");
    }

    // Also runs when the player returns from the system's question. If they chose another home
    // screen, there or in the system settings, stop offering CATui as one.
    void resumed() {
        final boolean on = isHome(activity);
        if (!on) offer(false);
        changed(on);
        if (on) worker.execute(this::list);
    }

    void received(Intent intent) {
        if (intent.hasCategory(Intent.CATEGORY_HOME) && !intent.hasExtra(OPENED)) homePressed();
    }

    void destroyed() { worker.shutdownNow(); }

    void turn(boolean on) {
        activity.runOnUiThread(() -> {
            offer(on);
            if (on) ask();
            else changed(false);
        });
    }

    boolean open(String id) {
        final Intent intent = new Intent(Intent.ACTION_MAIN).setComponent(ComponentName.unflattenFromString(id));
        return start(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED));
    }

    void openDetails(String id) {
        final String name = ComponentName.unflattenFromString(id).getPackageName();
        start(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", name, null)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    boolean installed(String id) {
        try {
            packages.getActivityInfo(ComponentName.unflattenFromString(id), 0);
            return true;
        } catch (PackageManager.NameNotFoundException e) {
            return false;
        }
    }

    // Opens a game in the app of an emulator. Since Android 13 the intent has to match a filter of
    // the app, so it only has what that emulator asks for (library/emulators).
    boolean play(String id, String action, String category, String extra, boolean fresh, String file) {
        final ComponentName emulator = ComponentName.unflattenFromString(id);
        final Uri game = GameFiles.uri(activity.getPackageName(), new File(file));
        activity.grantUriPermission(emulator.getPackageName(), game, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        final Intent intent = new Intent().setComponent(emulator).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
        if (!action.isEmpty()) intent.setAction(action);
        if (!category.isEmpty()) intent.addCategory(category);
        if (extra.isEmpty()) intent.setData(game);
        else intent.putExtra(extra, game.toString());
        if (fresh) intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        return start(intent);
    }

    // Opens the app itself, not one of its activities.
    boolean openApp(String id) {
        final String name = ComponentName.unflattenFromString(id).getPackageName();
        Intent intent = packages.getLaunchIntentForPackage(name);
        if (intent == null) intent = packages.getLeanbackLaunchIntentForPackage(name);
        return intent != null && start(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    private boolean start(Intent intent) {
        try {
            activity.startActivity(intent);
            return true;
        } catch (ActivityNotFoundException | SecurityException e) {
            Log.e("catui", "not opened: " + intent, e);
            return false;
        }
    }

    private void offer(boolean on) {
        final int state = on ? PackageManager.COMPONENT_ENABLED_STATE_ENABLED : PackageManager.COMPONENT_ENABLED_STATE_DISABLED;
        final int now = packages.getComponentEnabledSetting(home);
        // It is disabled by default in the manifest.
        if (now == state || (!on && now == PackageManager.COMPONENT_ENABLED_STATE_DEFAULT)) return;
        packages.setComponentEnabledSetting(home, state, PackageManager.DONT_KILL_APP);
    }

    private void ask() {
        if (Build.VERSION.SDK_INT >= 29) {
            final RoleManager roles = activity.getSystemService(RoleManager.class);
            if (roles != null && roles.isRoleAvailable(RoleManager.ROLE_HOME)) {
                activity.startActivityForResult(roles.createRequestRoleIntent(RoleManager.ROLE_HOME), ASK);
                return;
            }
        }
        // Without the settings page, going home makes the system ask which one to use.
        if (!start(new Intent(Settings.ACTION_HOME_SETTINGS))) start(new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME));
    }

    static boolean isHome(Activity activity) {
        final ResolveInfo it = activity.getPackageManager().resolveActivity(new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME), PackageManager.MATCH_DEFAULT_ONLY);
        return it != null && it.activityInfo.packageName.equals(activity.getPackageName());
    }

    private static final class App {
        String id, name, title, version, picture;
    }

    private void list() {
        final File folder = new File(activity.getCacheDir(), "apps");
        folder.mkdirs();
        final Set<String> seen = new HashSet<>(), pictures = new HashSet<>();
        seen.add(activity.getPackageName());
        final List<App> apps = new ArrayList<>();
        // The TV entry of an app goes first, since it may have a different one for phones.
        for (String category : new String[] {Intent.CATEGORY_LEANBACK_LAUNCHER, Intent.CATEGORY_LAUNCHER}) {
            for (ResolveInfo one : packages.queryIntentActivities(new Intent(Intent.ACTION_MAIN).addCategory(category), 0)) {
                final ActivityInfo info = one.activityInfo;
                if (!seen.add(info.packageName)) continue;
                final App app = new App();
                app.id = new ComponentName(info.packageName, info.name).flattenToString();
                app.name = one.loadLabel(packages).toString();
                app.title = englishName(one, app.name);
                final PackageInfo about;
                try {
                    about = packages.getPackageInfo(info.packageName, 0);
                } catch (PackageManager.NameNotFoundException e) {
                    continue;  // Uninstalled just now.
                }
                app.version = about.versionName == null ? "" : about.versionName;
                final File picture = picture(folder, one, about.lastUpdateTime);
                app.picture = picture == null ? "" : picture.getPath();
                if (picture != null) pictures.add(picture.getName());
                apps.add(app);
            }
        }
        final File[] old = folder.listFiles();
        if (old != null) for (File f : old) if (!pictures.contains(f.getName())) f.delete();
        final Collator order = Collator.getInstance();
        apps.sort((a, b) -> order.compare(a.name, b.name));
        final int n = apps.size();
        final String[] ids = new String[n], names = new String[n], titles = new String[n], versions = new String[n], files = new String[n];
        for (int i = 0; i < n; ++i) {
            ids[i] = apps.get(i).id;
            names[i] = apps.get(i).name;
            titles[i] = apps.get(i).title;
            versions[i] = apps.get(i).version;
            files[i] = apps.get(i).picture;
        }
        found(ids, names, titles, versions, files);
    }

    private String englishName(ResolveInfo app, String otherwise) {
        final ActivityInfo info = app.activityInfo;
        final int label = app.labelRes != 0 ? app.labelRes : info.labelRes != 0 ? info.labelRes : info.applicationInfo.labelRes;
        if (label == 0) return otherwise;
        final Configuration english = new Configuration(activity.getResources().getConfiguration());
        english.setLocale(Locale.ENGLISH);
        try {
            return activity.createPackageContext(info.packageName, 0).createConfigurationContext(english).getString(label);
        } catch (PackageManager.NameNotFoundException | Resources.NotFoundException e) {
            return otherwise;
        }
    }

    // Kept as a file for the image loader of the screens. Named after the version of the app, so an
    // update replaces it.
    private File picture(File folder, ResolveInfo app, long version) {
        final File partial = new File(folder, "partial");
        try {
            final File file = new File(folder, app.activityInfo.packageName + "-" + version + ".png");
            if (file.exists()) return file;
            final Drawable banner = app.activityInfo.loadBanner(packages), from = banner != null ? banner : app.loadIcon(packages);
            final Bitmap image = Bitmap.createBitmap(banner != null ? 320 : 192, banner != null ? 180 : 192, Bitmap.Config.ARGB_8888);
            from.setBounds(0, 0, image.getWidth(), image.getHeight());
            from.draw(new Canvas(image));
            try (OutputStream out = new FileOutputStream(partial)) {
                image.compress(Bitmap.CompressFormat.PNG, 100, out);
            }
            image.recycle();
            return partial.renameTo(file) ? file : null;
        } catch (IOException e) {
            Log.e("catui", "no picture of " + app.activityInfo.packageName, e);
            return null;
        }
    }
}
