package com.renyastered.ccr;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import com.chaquo.python.PyObject;
import com.chaquo.python.Python;
import com.chaquo.python.android.AndroidPlatform;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

public class SetupActivity extends Activity {
    private static final int REQ_PICK_FILES = 1001;
    private static final int REQ_PICK_FOLDER = 1002;
    private TextView statusView;
    private Button folderButton;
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
        desc.setText("Select your folder of original ChuChu Rocket! files (e.g. Download/ChuChu_Originals), or select individual files (CUE/BIN ZIP, APK, IPA, GBA, VMS, dc_boot.bin).");
        desc.setTextColor(Color.parseColor("#CFD6FF"));
        desc.setTextSize(15);
        desc.setGravity(Gravity.CENTER);
        desc.setPadding(0, 24, 0, 32);
        root.addView(desc);

        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        buttons.setGravity(Gravity.CENTER);

        folderButton = new Button(this);
        folderButton.setText("Select Game Folder");
        folderButton.setOnClickListener(v -> openFolderPicker());
        buttons.addView(folderButton);

        pickButton = new Button(this);
        pickButton.setText("Select Files");
        pickButton.setOnClickListener(v -> openPicker());
        buttons.addView(pickButton);

        root.addView(buttons);

        statusView = new TextView(this);
        statusView.setText("Waiting for game files...");
        statusView.setTextColor(Color.WHITE);
        statusView.setTextSize(14);
        statusView.setGravity(Gravity.CENTER);
        statusView.setPadding(0, 28, 0, 0);
        root.addView(statusView);

        setContentView(root);
    }

    private void openFolderPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        startActivityForResult(intent, REQ_PICK_FOLDER);
    }

    private void openPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(intent, REQ_PICK_FILES);
    }

    private void collectTreeFiles(Uri treeUri, String docId, List<Uri> outUris, List<String> outNames) {
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, docId);
        try (Cursor c = getContentResolver().query(childrenUri, new String[]{
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE
        }, null, null, null)) {
            if (c == null) return;
            while (c.moveToNext()) {
                String childId = c.getString(0);
                String name = c.getString(1);
                String mime = c.getString(2);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    collectTreeFiles(treeUri, childId, outUris, outNames);
                } else {
                    outUris.add(DocumentsContract.buildDocumentUriUsingTree(treeUri, childId));
                    outNames.add(name != null ? new File(name).getName() : ("file_" + outUris.size()));
                }
            }
        } catch (Throwable ignored) {}
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null) return;

        final List<Uri> uris = new ArrayList<>();
        final List<String> names = new ArrayList<>();
        if (requestCode == REQ_PICK_FOLDER && data.getData() != null) {
            Uri treeUri = data.getData();
            String rootId = DocumentsContract.getTreeDocumentId(treeUri);
            collectTreeFiles(treeUri, rootId, uris, names);
        } else if (requestCode == REQ_PICK_FILES) {
            ClipData clip = data.getClipData();
            if (clip != null) {
                for (int i = 0; i < clip.getItemCount(); i++) {
                    Uri u = clip.getItemAt(i).getUri();
                    uris.add(u);
                    names.add(queryFileName(u, i));
                }
            } else if (data.getData() != null) {
                Uri u = data.getData();
                uris.add(u);
                names.add(queryFileName(u, 0));
            }
        }
        if (uris.isEmpty()) return;

        folderButton.setEnabled(false);
        pickButton.setEnabled(false);
        statusView.setText("Copying " + uris.size() + " selected file(s)...");
        new Thread(() -> runImport(uris, names)).start();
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

    private String tailLog(File logFile, int maxLines) {
        if (!logFile.isFile()) return "";
        List<String> lines = new ArrayList<>();
        try (BufferedReader br = new BufferedReader(new FileReader(logFile))) {
            String line;
            while ((line = br.readLine()) != null) {
                String t = line.trim();
                if (!t.isEmpty()) lines.add(t);
            }
        } catch (Throwable ignored) {}
        if (lines.isEmpty()) return "";
        int start = Math.max(0, lines.size() - maxLines);
        StringBuilder sb = new StringBuilder();
        for (int i = start; i < lines.size(); i++) {
            if (sb.length() > 0) sb.append('\n');
            sb.append(lines.get(i));
        }
        return sb.toString();
    }

    private void runImport(List<Uri> uris, List<String> names) {
        File base = getExternalFilesDir(null);
        if (base == null) base = getFilesDir();
        File tmpDir = new File(base, "import_tmp");
        File logFile = new File(base, "setup.log");
        deleteTree(tmpDir);
        tmpDir.mkdirs();

        try {
            byte[] buf = new byte[65536];
            for (int i = 0; i < uris.size(); i++) {
                Uri uri = uris.get(i);
                String name = names.get(i);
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

            runOnUiThread(() -> statusView.setText("Extracting assets on device (this can take 2-4 minutes)..."));
            if (!Python.isStarted()) {
                Python.start(new AndroidPlatform(this));
            }

            AtomicBoolean running = new AtomicBoolean(true);
            Thread poller = new Thread(() -> {
                while (running.get()) {
                    try { Thread.sleep(750); } catch (InterruptedException ignored) {}
                    if (!running.get()) break;
                    String tail = tailLog(logFile, 2);
                    if (!tail.isEmpty()) {
                        runOnUiThread(() -> statusView.setText("Extracting assets on device...\n" + tail));
                    }
                }
            });
            poller.start();

            Python py = Python.getInstance();
            PyObject mod = py.getModule("ccr_android_prepare");
            PyObject res = mod.callAttr("run", tmpDir.getAbsolutePath(), base.getAbsolutePath());
            int code = res.toInt();
            running.set(false);
            deleteTree(tmpDir);

            if (code == 0 && CcrActivity.hasAssets(base)) {
                runOnUiThread(() -> {
                    statusView.setText("Extraction complete! Launching game...");
                    startActivity(new Intent(this, CcrActivity.class));
                    finish();
                });
            } else {
                final String details = tailLog(logFile, 4);
                runOnUiThread(() -> {
                    folderButton.setEnabled(true);
                    pickButton.setEnabled(true);
                    statusView.setText("Extraction failed:\n" + (details.isEmpty() ? ("code " + code) : details));
                });
            }
        } catch (Throwable t) {
            deleteTree(tmpDir);
            final String err = t.toString();
            runOnUiThread(() -> {
                folderButton.setEnabled(true);
                pickButton.setEnabled(true);
                statusView.setText("Import error: " + err);
            });
        }
    }
}
