package com.renyastered.ccr;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

// Moves the game's data from one folder to another: copies everything into a temporary folder, reads every copy back and compares it, and only then puts it in place. The old files stay until the
// caller has recorded the new folder and calls clear(). Interrupted at any point, the old folder is still complete.
final class FolderMove {
    interface Progress { void at(float done); }
    private static final String PARTIAL = ".moving";
    private static final String OLD = "old-[0-9a-f]{32}";   // what a finished setup replaced

    private static void list(File dir, String path, List<String> files, List<String> dirs) throws IOException {
        File[] children = dir.listFiles();
        if (children == null) throw new IOException("Cannot read " + dir);
        for (File f : children) {
            String p = path.isEmpty() ? f.getName() : path + "/" + f.getName();
            if (p.equals("import_tmp") || p.equals(PARTIAL) || p.matches(OLD)) continue;
            if (f.isDirectory()) { dirs.add(p); list(f, p, files, dirs); } else files.add(p);
        }
    }

    static void deleteTree(File f) {
        File[] children = f.isDirectory() ? f.listFiles() : null;
        if (children != null) for (File c : children) deleteTree(c);
        f.delete();
    }

    // Deleting tens of thousands of files takes minutes on a slow tablet, so the game does it while it runs. If it is closed first, the next start goes on.
    static void deleteOld(File base) {
        File[] all = base.listFiles();
        if (all != null) for (File f : all) if (f.getName().matches(OLD) && f.isDirectory()) deleteTree(f);
    }

    private static byte[] digest(File f, byte[] buf) throws Exception {
        MessageDigest d = MessageDigest.getInstance("SHA-256");
        try (FileInputStream in = new FileInputStream(f)) { int n; while ((n = in.read(buf)) > 0) d.update(buf, 0, n); }
        return d.digest();
    }

    static void copy(File from, File to, Progress progress) throws Exception {
        List<String> files = new ArrayList<>(), dirs = new ArrayList<>();
        list(from, "", files, dirs);
        long total = 0, done = 0;
        for (String p : files) total += new File(from, p).length();
        if (!to.isDirectory() && !to.mkdirs()) throw new IOException("Cannot make the folder " + to);
        if (to.getUsableSpace() < total + (64L << 20)) throw new IOException("Not enough free space: " + (total >> 20) + " MB are needed");
        File partial = new File(to, PARTIAL);
        deleteTree(partial);
        if (!partial.mkdirs()) throw new IOException("Cannot write to " + to);
        new File(to, ".nomedia").createNewFile();   // keeps the game's pictures and music out of the gallery
        for (String p : dirs) if (!new File(partial, p).mkdirs() && !new File(partial, p).isDirectory()) throw new IOException("Cannot make the folder " + p);
        byte[] buf = new byte[1 << 18];
        for (String p : files) {
            File a = new File(from, p), b = new File(partial, p);
            MessageDigest d = MessageDigest.getInstance("SHA-256");
            try (FileInputStream in = new FileInputStream(a); FileOutputStream out = new FileOutputStream(b)) {
                int n;
                while ((n = in.read(buf)) > 0) { d.update(buf, 0, n); out.write(buf, 0, n); done += n; if (total > 0) progress.at((float) done / total); }
                out.getFD().sync();
            }
            if (!Arrays.equals(d.digest(), digest(b, buf))) throw new IOException("The copy of " + p + " is not the same");
            b.setLastModified(a.lastModified());
        }
        File[] fresh = partial.listFiles();
        if (fresh == null) throw new IOException("Cannot read " + partial);
        File kept = null;
        for (File f : fresh) {   // what an earlier installation left there is kept beside it
            File at = new File(to, f.getName());
            if (!at.exists()) continue;
            if (kept == null) { int n = 1; do kept = new File(to, "previous-" + n++); while (kept.exists()); if (!kept.mkdirs()) throw new IOException("Cannot write to " + to); }
            if (!at.renameTo(new File(kept, f.getName()))) throw new IOException("Cannot replace " + at);
        }
        for (File f : fresh) if (!f.renameTo(new File(to, f.getName()))) throw new IOException("Cannot put " + f.getName() + " in place");
        partial.delete();
    }

    static void clear(File from) {
        File[] children = from.listFiles();
        if (children != null) for (File f : children) deleteTree(f);
    }
}
