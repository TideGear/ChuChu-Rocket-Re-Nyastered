package com.renyastered.ccr;

import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.system.Os;
import android.view.WindowManager;
import java.io.File;
import org.libsdl.app.SDLActivity;

public class CcrActivity extends SDLActivity {
    public static boolean hasAssets(File base) {
        File assetsDir = new File(base, "assets");
        return new File(assetsDir, "battle_stages.bin").isFile()
            || new File(assetsDir, "dreamcast_puzzles.bin").isFile()
            || new File(assetsDir, "mobile_puzzles.bin").isFile();
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected String[] getArguments() {
        File base = getExternalFilesDir(null);
        if (base == null) {
            base = getFilesDir();
        }
        File assetsDir = new File(base, "assets");
        assetsDir.mkdirs();
        return new String[] { assetsDir.getAbsolutePath() };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }
        File base = getExternalFilesDir(null);
        if (base == null) {
            base = getFilesDir();
        }
        if (!hasAssets(base)) {
            startActivity(new Intent(this, SetupActivity.class));
            finish();
            super.onCreate(savedInstanceState);
            return;
        }
        File saveDir = new File(base, "saves");
        saveDir.mkdirs();
        try {
            Os.setenv("CCR_ASSETS", new File(base, "assets").getAbsolutePath(), true);
            Os.setenv("HOME", base.getAbsolutePath(), true);
        } catch (Throwable ignored) {
        }
        super.onCreate(savedInstanceState);
    }
}
