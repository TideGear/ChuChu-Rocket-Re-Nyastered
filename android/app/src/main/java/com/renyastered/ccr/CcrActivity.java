package com.renyastered.ccr;

import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.system.Os;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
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

    private boolean frameRateCallbackAdded = false;

    private static void requestSurface60Hz(SurfaceHolder holder) {
        Surface surface = holder.getSurface();
        if (Build.VERSION.SDK_INT >= 30 && surface != null && surface.isValid()) {
            surface.setFrameRate(60.0f, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
        }
    }

    // The game runs 60 ticks per second. Variable-refresh screens drop to 30 Hz or mix rates when a frame is late, so ask for a steady 60 Hz
    // (or 120 Hz, an exact multiple, when the screen has no 60 Hz mode).
    private void requestSteady60Hz() {
        Display display = getWindowManager().getDefaultDisplay();
        if (display != null) {
            Display.Mode active = display.getMode();
            Display.Mode best60 = null;
            Display.Mode best120 = null;
            for (Display.Mode m : display.getSupportedModes()) {
                if (m.getPhysicalWidth() != active.getPhysicalWidth() || m.getPhysicalHeight() != active.getPhysicalHeight()) {
                    continue;
                }
                if (Math.abs(m.getRefreshRate() - 60.0f) < 1.5f) {
                    best60 = m;
                } else if (Math.abs(m.getRefreshRate() - 120.0f) < 2.0f) {
                    best120 = m;
                }
            }
            Display.Mode chosen = best60 != null ? best60 : best120;
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            if (chosen != null && lp.preferredDisplayModeId != chosen.getModeId()) {
                lp.preferredDisplayModeId = chosen.getModeId();
                getWindow().setAttributes(lp);
            }
        }
        if (mSurface == null) {
            return;
        }
        SurfaceHolder holder = mSurface.getHolder();
        requestSurface60Hz(holder);
        if (!frameRateCallbackAdded) {   // the surface is recreated when the app returns from the background
            frameRateCallbackAdded = true;
            holder.addCallback(new SurfaceHolder.Callback() {
                @Override
                public void surfaceCreated(SurfaceHolder h) {
                    requestSurface60Hz(h);
                }

                @Override
                public void surfaceChanged(SurfaceHolder h, int format, int width, int height) {
                    requestSurface60Hz(h);
                }

                @Override
                public void surfaceDestroyed(SurfaceHolder h) {
                }
            });
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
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

    @Override
    protected void onResume() {
        super.onResume();
        requestSteady60Hz();
    }
}
