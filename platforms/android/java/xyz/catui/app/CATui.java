// What the icon of CATui opens. As the home screen, CATui runs as another entry of the manifest
// (.Home), and SDL only supports one activity: opening both would restart the app. So this goes to
// the one in use.
package xyz.catui.app;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

public class CATui extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        final Intent to = Launcher.isHome(this) ? new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_HOME).setPackage(getPackageName()).putExtra(Launcher.OPENED, true)
                : new Intent(this, Main.class);
        startActivity(to.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        finish();
    }
}
