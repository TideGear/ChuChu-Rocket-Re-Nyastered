package com.renyastered.ccr;

import android.Manifest;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Environment;
import java.io.File;

// Where the game keeps its data: the CCRR folder at the top of the phone's storage, which file managers show and which outlives the app, or the app's own folder when that is not allowed.
final class Storage {
    private static final String FOLDER = "folder", PUBLIC = "public", PRIVATE = "private";

    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences("storage", Context.MODE_PRIVATE); }

    static File privateBase(Context c) {
        File base = c.getExternalFilesDir(null);
        return base != null ? base : c.getFilesDir();
    }

    static File publicBase(Context c) {   // test builds have a folder of their own
        return new File(Environment.getExternalStorageDirectory(), c.getPackageName().endsWith(".debug") ? "CCRR-test" : "CCRR");
    }

    static boolean allowed(Context c) {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return c.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    static boolean chosenPublic(Context c) { return PUBLIC.equals(prefs(c).getString(FOLDER, "")); }

    static void choose(Context c, boolean pub) { prefs(c).edit().putString(FOLDER, pub ? PUBLIC : PRIVATE).commit(); }

    // Not asked yet, or the permission for the chosen folder is gone.
    static boolean mustAsk(Context c) { return chosenPublic(c) ? !allowed(c) : !prefs(c).contains(FOLDER); }

    static File base(Context c) { return chosenPublic(c) && allowed(c) ? publicBase(c) : privateBase(c); }
}
