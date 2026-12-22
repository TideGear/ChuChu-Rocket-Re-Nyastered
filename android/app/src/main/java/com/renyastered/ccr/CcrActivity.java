package com.renyastered.ccr;

import android.os.Bundle;
import android.system.Os;
import java.io.File;
import org.libsdl.app.SDLActivity;

public class CcrActivity extends SDLActivity {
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
        File base = getExternalFilesDir(null);
        if (base == null) {
            base = getFilesDir();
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
