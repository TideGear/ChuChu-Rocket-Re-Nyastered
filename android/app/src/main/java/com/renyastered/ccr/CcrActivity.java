package com.renyastered.ccr;

import android.content.Context;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.drawable.Icon;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.system.Os;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.WindowManager;
import java.io.File;
import java.io.RandomAccessFile;
import java.util.Collections;
import org.libsdl.app.SDLActivity;

public class CcrActivity extends SDLActivity {
    public static boolean hasAssets(File base) {
        return GameFiles.hasStages(new File(base, "assets"));
    }

    static final int SETUP_VERSION = 4;   // the number tools/extract_all.py writes to assets/setup_version.txt
    static boolean started = false;       // the game has run in this process, so new files need a new process

    private static int setupVersion(File base) {
        try (RandomAccessFile f = new RandomAccessFile(new File(base, "assets/setup_version.txt"), "r")) {
            return Integer.parseInt(f.readLine().trim());
        } catch (Exception e) {
            return 0;   // set up by a release that did not write it
        }
    }

    // After an update that can use more of the player's files: offer setup once. "Not Now" is remembered.
    private boolean offerSetup(File base) {
        return setupVersion(base) < SETUP_VERSION
            && getSharedPreferences("setup", Context.MODE_PRIVATE).getInt("skipped", 0) < SETUP_VERSION;
    }

    // Holding the app's icon shows "Add Game Files", which opens setup at any time.
    private void addSetupShortcut() {
        if (Build.VERSION.SDK_INT < 25) return;
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW, null, this, SetupActivity.class).putExtra(SetupActivity.AGAIN, true);
            ShortcutInfo shortcut = new ShortcutInfo.Builder(this, "setup")
                .setShortLabel("Add Game Files")
                .setIcon(Icon.createWithResource(this, R.mipmap.ic_launcher))
                .setIntent(intent)
                .build();
            getSystemService(ShortcutManager.class).setDynamicShortcuts(Collections.singletonList(shortcut));
        } catch (RuntimeException ignored) {   // a launcher or profile without shortcuts
        }
    }

    // Called by the game: the Add Game Files row in its settings, for home screens without an icon menu.
    public void openSetup() {
        runOnUiThread(() -> startActivity(new Intent(this, SetupActivity.class).putExtra(SetupActivity.AGAIN, true)));
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected String[] getArguments() {
        File base = Storage.base(this);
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
        File base = Storage.base(this);
        if (Storage.mustAsk(this) || !hasAssets(base) || offerSetup(base)) {
            startActivity(new Intent(this, SetupActivity.class).putExtra(SetupActivity.AGAIN, hasAssets(base)));
            finish();
            super.onCreate(savedInstanceState);
            return;
        }
        started = true;
        addSetupShortcut();
        Thread cleaner = new Thread(() -> {
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_LOWEST);
            FolderMove.deleteOld(base);
        }, "old files");
        cleaner.setDaemon(true);
        cleaner.start();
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
        try {   // without this lock many phones do not hear other devices look for a game on the same Wi-Fi
            if (wifi == null) {
                wifi = ((WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE)).createMulticastLock("ccr");
                wifi.setReferenceCounted(false);
            }
            wifi.acquire();
        } catch (RuntimeException ignored) {   // a device without Wi-Fi
        }
    }

    private WifiManager.MulticastLock wifi;

    @Override
    protected void onPause() {
        if (wifi != null && wifi.isHeld()) wifi.release();
        super.onPause();
    }
}
