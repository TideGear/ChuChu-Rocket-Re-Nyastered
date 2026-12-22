package com.renyastered.ccr;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import com.chaquo.python.PyObject;
import com.chaquo.python.Python;
import com.chaquo.python.android.AndroidPlatform;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

public class SetupActivity extends Activity {
    private static final int REQ_PICK_FILES = 1001;
    private TextView statusView;
    private Button pickButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setBackgroundColor(Color.parseColor("#101428"));
        root.setPadding(64, 48, 64, 48);

        TextView title = new TextView(this);
        title.setText("ChuChu Rocket! Re-Nyastered — Setup");
        title.setTextColor(Color.parseColor("#FFD84D"));
        title.setTextSize(22);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        TextView desc = new TextView(this);
        desc.setText("Select your own ChuChu Rocket! files (ZIP, APK, IPA, GBA, or Dreamcast CUE/GDI + BIN tracks).\nAssets will be extracted directly on your device.");
        desc.setTextColor(Color.parseColor("#CFD6FF"));
        desc.setTextSize(15);
        desc.setGravity(Gravity.CENTER);
        desc.setPadding(0, 24, 0, 32);
        root.addView(desc);

        pickButton = new Button(this);
        pickButton.setText("Select Original Game Files");
        pickButton.setOnClickListener(v -> openPicker());
        root.addView(pickButton);

        statusView = new TextView(this);
        statusView.setText("Waiting for game files...");
        statusView.setTextColor(Color.WHITE);
        statusView.setTextSize(14);
        statusView.setGravity(Gravity.CENTER);
        statusView.setPadding(0, 28, 0, 0);
        root.addView(statusView);

        setContentView(root);
    }

    private void openPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(intent, REQ_PICK_FILES);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_PICK_FILES || resultCode != RESULT_OK || data == null) {
            return;
        }
        List<Uri> uris = new ArrayList<>();
        ClipData clip = data.getClipData();
        if (clip != null) {
            for (int i = 0; i < clip.getItemCount(); i++) {
                uris.add(clip.getItemAt(i).getUri());
            }
        } else if (data.getData() != null) {
            uris.add(data.getData());
        }
        if (uris.isEmpty()) return;

        pickButton.setEnabled(false);
        statusView.setText("Copying selected files...");
        new Thread(() -> runImport(uris)).start();
    }

    private String queryFileName(Uri uri, int index) {
        try (Cursor c = getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                String n = c.getString(0);
                if (n != null && !n.isEmpty()) return new File(n).getName();
            }
        } catch (Throwable ignored) {}
        return "input_" + index + ".bin";
    }

    private void deleteTree(File f) {
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File child : children) deleteTree(child);
            }
        }
        f.delete();
    }

    private void runImport(List<Uri> uris) {
        File base = getExternalFilesDir(null);
        if (base == null) base = getFilesDir();
        File tmpDir = new File(base, "import_tmp");
        deleteTree(tmpDir);
        tmpDir.mkdirs();

        try {
            byte[] buf = new byte[65536];
            for (int i = 0; i < uris.size(); i++) {
                Uri uri = uris.get(i);
                String name = queryFileName(uri, i);
                final String msg = "Copying " + name + " (" + (i + 1) + "/" + uris.size() + ")...";
                runOnUiThread(() -> statusView.setText(msg));
                File outFile = new File(tmpDir, name);
                try (InputStream in = getContentResolver().openInputStream(uri);
                     FileOutputStream out = new FileOutputStream(outFile)) {
                    if (in != null) {
                        int n;
                        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                    }
                }
            }

            runOnUiThread(() -> statusView.setText("Extracting assets on device (this may take a few minutes)..."));
            if (!Python.isStarted()) {
                Python.start(new AndroidPlatform(this));
            }
            Python py = Python.getInstance();
            PyObject mod = py.getModule("ccr_android_prepare");
            PyObject res = mod.callAttr("run", tmpDir.getAbsolutePath(), base.getAbsolutePath());
            int code = res.toInt();
            deleteTree(tmpDir);

            if (code == 0 && CcrActivity.hasAssets(base)) {
                runOnUiThread(() -> {
                    statusView.setText("Extraction complete! Launching game...");
                    startActivity(new Intent(this, CcrActivity.class));
                    finish();
                });
            } else {
                File logFile = new File(base, "setup.log");
                runOnUiThread(() -> {
                    pickButton.setEnabled(true);
                    statusView.setText("Extraction failed (code " + code + "). Check " + logFile.getAbsolutePath());
                });
            }
        } catch (Throwable t) {
            deleteTree(tmpDir);
            final String err = t.toString();
            runOnUiThread(() -> {
                pickButton.setEnabled(true);
                statusView.setText("Import error: " + err);
            });
        }
    }
}
