package com.renyastered.ccr;

import android.app.Activity;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import com.chaquo.python.PyObject;
import com.chaquo.python.Python;
import com.chaquo.python.android.AndroidPlatform;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class SetupActivity extends Activity {
    static final String AGAIN = "again";   // the game is already set up
    private static final int REQ_PICK_FILES = 1001;
    private static final int REQ_PICK_FOLDER = 1002;
    private TextView statusView;
    private Button folderButton;
    private Button pickButton;
    private Button laterButton;
    private LinearLayout buttons;
    private LinearLayout working;
    private ProgressBar bar;
    private TextView timeView;

    // What setup is doing, written by the import thread and shown by showWork() twice a second.
    private volatile boolean busy = false;
    private volatile String stepText = "";
    private volatile float stepDone = 0;
    private long startedAt;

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
        final boolean again = getIntent().getBooleanExtra(AGAIN, false);
        desc.setText(again ? "This version can use more of your original files, such as the iPhone version's screens and the extra puzzles. Select the folder with all of your ChuChu Rocket! files; it replaces what was set up before. Your progress and settings are kept."
            : "Select your folder of original ChuChu Rocket! files (e.g. Download/ChuChu_Originals), or select individual files (CUE/BIN ZIP, APK, IPA, GBA, VMS, dc_boot.bin).");
        desc.setTextColor(Color.parseColor("#CFD6FF"));
        desc.setTextSize(15);
        desc.setGravity(Gravity.CENTER);
        desc.setPadding(0, 24, 0, 32);
        root.addView(desc);

        buttons = new LinearLayout(this);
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

        laterButton = new Button(this);
        laterButton.setText("Not Now");
        laterButton.setOnClickListener(v -> {
            getSharedPreferences("setup", MODE_PRIVATE).edit().putInt("skipped", CcrActivity.SETUP_VERSION).commit();   // written before startGame() can end this process
            startGame();
        });
        laterButton.setVisibility(again ? View.VISIBLE : View.GONE);
        buttons.addView(laterButton);

        root.addView(buttons);

        statusView = new TextView(this);
        statusView.setText(again ? "To do this later, hold the app's icon and choose Add Game Files." : "Waiting for game files...");
        statusView.setTextColor(Color.WHITE);
        statusView.setTextSize(14);
        statusView.setGravity(Gravity.CENTER);
        statusView.setPadding(0, 28, 0, 0);
        root.addView(statusView);

        // Shown while setup works: a spinner, a bar with the percentage and the time so far.
        working = new LinearLayout(this);
        working.setOrientation(LinearLayout.VERTICAL);
        working.setGravity(Gravity.CENTER);
        working.setPadding(0, 24, 0, 0);
        ColorStateList yellow = ColorStateList.valueOf(Color.parseColor("#FFD84D"));
        float dp = getResources().getDisplayMetrics().density;
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setProgressTintList(yellow);
        working.addView(bar, new LinearLayout.LayoutParams((int) (420 * dp), (int) (20 * dp)));
        LinearLayout timeRow = new LinearLayout(this);
        timeRow.setGravity(Gravity.CENTER);
        timeRow.setPadding(0, (int) (16 * dp), 0, 0);
        // The Material wheel is a moving arc; the plain theme's is a shaded ring, which one tint colour turns into a solid circle that never seems to move.
        ProgressBar spinner = new ProgressBar(new ContextThemeWrapper(this, android.R.style.Theme_Material));
        spinner.setIndeterminateTintList(yellow);
        timeRow.addView(spinner, new LinearLayout.LayoutParams((int) (24 * dp), (int) (24 * dp)));
        timeView = new TextView(this);
        timeView.setTextColor(Color.parseColor("#CFD6FF"));
        timeView.setTextSize(14);
        timeView.setPadding((int) (12 * dp), 0, 0, 0);
        timeRow.addView(timeView);
        working.addView(timeRow);
        working.setVisibility(View.GONE);
        root.addView(working);

        setContentView(root);
    }

    private void startWork() {
        busy = true;
        stepDone = 0;
        startedAt = SystemClock.elapsedRealtime();
        buttons.setVisibility(View.GONE);
        working.setVisibility(View.VISIBLE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        showWork();
    }

    private void showWork() {
        if (!busy) return;
        long s = (SystemClock.elapsedRealtime() - startedAt) / 1000;
        statusView.setText(stepText);
        bar.setProgress((int) (stepDone * 1000));
        timeView.setText(String.format(Locale.US, "%d%%  ·  %d:%02d so far  ·  keep this screen open", (int) (stepDone * 100), s / 60, s % 60));
        bar.postDelayed(this::showWork, 500);
    }

    private void endWork(String message) {
        busy = false;
        working.setVisibility(View.GONE);
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        statusView.setText(message);
    }

    private void showPickers() {
        buttons.setVisibility(View.VISIBLE);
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

        stepText = "Copying " + uris.size() + " selected file(s)";
        startWork();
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

    private void startGame() {
        if (CcrActivity.started) {   // the game has run in this process and may still have the old files open: start it in a new process
            startActivity(Intent.makeRestartActivityTask(new ComponentName(this, CcrActivity.class)));
            Runtime.getRuntime().exit(0);
        }
        startActivity(new Intent(this, CcrActivity.class));
        finish();
    }

    private String linesStarting(File logFile, String prefix) {
        StringBuilder sb = new StringBuilder();
        try (BufferedReader br = new BufferedReader(new FileReader(logFile))) {
            String line;
            while ((line = br.readLine()) != null) {
                if (line.startsWith(prefix)) sb.append(sb.length() > 0 ? "\n" : "").append(line.substring(prefix.length()));
            }
        } catch (Throwable ignored) {}
        return sb.toString();
    }

    private static final float COPY_SHARE = 0.03f;   // the part of the bar for copying the files, before setup itself starts
    private static final Pattern STEP = Pattern.compile("(?m)^step (\\d\\.\\d+) (.+?) \\(\\d+:\\d\\d\\)$");

    // tools/extract_all.py adds a "step <0..1> <text> (<time>)" line to the log for each step and every few seconds in between. Reads only what was added since the last look.
    private void followSteps(File logFile) {
        long at = 0;
        byte[] buf = new byte[1 << 16];
        while (busy) {
            try (RandomAccessFile f = new RandomAccessFile(logFile, "r")) {
                f.seek(at);
                int n;
                while ((n = f.read(buf)) > 0) {
                    int end = n;
                    while (end > 0 && buf[end - 1] != '\n') end--;
                    if (end == 0) {   // no complete line yet
                        if (n < buf.length) break;
                        end = n;
                    }
                    Matcher m = STEP.matcher(new String(buf, 0, end, StandardCharsets.UTF_8));
                    while (m.find()) {
                        stepDone = COPY_SHARE + (1 - COPY_SHARE) * Float.parseFloat(m.group(1));
                        stepText = m.group(2);
                    }
                    at += end;
                    f.seek(at);
                }
            } catch (Throwable ignored) {}   // not written yet
            SystemClock.sleep(500);
        }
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
                stepText = "Copying " + name + " (" + (i + 1) + " of " + uris.size() + ")";
                stepDone = COPY_SHARE * i / uris.size();
                File outFile = new File(tmpDir, name);
                try (InputStream in = getContentResolver().openInputStream(uri);
                     FileOutputStream out = new FileOutputStream(outFile)) {
                    if (in != null) {
                        int n;
                        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                    }
                }
            }

            stepText = "Starting setup";
            stepDone = COPY_SHARE;
            logFile.delete();   // follow only this run's steps
            if (!Python.isStarted()) {
                Python.start(new AndroidPlatform(this));
            }
            Thread follower = new Thread(() -> followSteps(logFile));
            follower.start();

            Python py = Python.getInstance();
            PyObject mod = py.getModule("ccr_android_prepare");
            PyObject res = mod.callAttr("run", tmpDir.getAbsolutePath(), base.getAbsolutePath());
            int code = res.toInt();
            busy = false;
            deleteTree(tmpDir);

            if (code == 0 && CcrActivity.hasAssets(base)) {
                final String problems = linesStarting(logFile, "Input could not be used: ");
                runOnUiThread(() -> {
                    if (problems.isEmpty()) {
                        endWork("Setup is complete. Starting the game...");
                        startGame();
                        return;
                    }
                    endWork("Setup is complete, but some files could not be used:\n" + problems);
                    folderButton.setText("Start Game");
                    folderButton.setOnClickListener(v -> startGame());
                    pickButton.setVisibility(View.GONE);
                    laterButton.setVisibility(View.GONE);
                    showPickers();
                });
            } else {
                final String details = tailLog(logFile, 4);
                runOnUiThread(() -> {
                    endWork("Setup did not finish:\n" + (details.isEmpty() ? ("code " + code) : details));
                    showPickers();
                });
            }
        } catch (Throwable t) {
            busy = false;
            deleteTree(tmpDir);
            final String err = t.toString();
            runOnUiThread(() -> {
                endWork("Setup did not finish: " + err);
                showPickers();
            });
        }
    }
}
