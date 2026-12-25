package com.renyastered.ccr;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.UUID;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;

// Puts the game data of a pack (game/setup/pack.hpp, made on a computer or another device) in place of what is there, and keeps this device's saves and settings, as tools/prepare.py does.
// Everything is unpacked and checked beside the old data first; whatever goes wrong before the end, the old data stays.
final class PackImport {
    static final String SUFFIX = ".ccrpack";
    static final List<String> SAVE_FILES = Arrays.asList("progress.bin", "extra_clears.bin", "challenge.bin", "challenge_gba.bin", "options.bin", "online.txt", "settings.ini", "controls.ini", "gba_char_slot0.bin", "gba_char_slot1.bin", "gba_char_slot2.bin", "gba_char_slot3.bin", "gba_char_slot4.bin", "gba_char_slot5.bin", "gba_char_slot6.bin", "gba_char_slot7.bin");
    static final List<String> SAVE_FOLDERS = Arrays.asList("imports", "puzzle_edit", "gba_stages", "logs");
    private static final Pattern NUMBERS = Pattern.compile("\\{\"ccrpack\": (\\d{1,4}), \"files\": (\\d{1,6}), \"bytes\": (\\d{1,12})\\}\\s*");

    private static long[] header(ZipInputStream zip) throws IOException {   // files, bytes; null: not a pack
        ZipEntry first = zip.getNextEntry();
        if (first == null || !first.getName().equals("pack.json")) return null;
        ByteArrayOutputStream text = new ByteArrayOutputStream();
        byte[] buf = new byte[400];
        int n;
        while (text.size() < 1000 && (n = zip.read(buf)) > 0) text.write(buf, 0, n);
        Matcher m = NUMBERS.matcher(new String(text.toByteArray(), StandardCharsets.UTF_8));
        if (!m.matches()) return null;
        if (!m.group(1).equals("1")) throw new IOException("This pack was made by a newer version of the game. Update the app first.");
        return new long[]{Long.parseLong(m.group(2)), Long.parseLong(m.group(3))};
    }

    static boolean isPack(InputStream in) {
        try (ZipInputStream zip = new ZipInputStream(in)) { return header(zip) != null; }
        catch (IOException | RuntimeException e) { return false; }
    }

    // The path below assets/, or an error: a pack may come from anywhere, so it can only name files inside that folder.
    static String inside(String name) throws IOException {
        if (!name.startsWith("assets/") || name.length() > 300) throw new IOException("The pack holds a file that does not belong in it");
        String path = name.substring(7);
        for (String part : path.split("/", -1))
            if (part.isEmpty() || part.startsWith(".") || part.endsWith(".") || part.endsWith(" ") || !part.matches("[^\\\\:*?\"<>|\\x00-\\x1f]+")) throw new IOException("The pack holds a file that does not belong in it");
        return path;
    }

    private static boolean isSave(String path) {
        String p = path.toLowerCase(Locale.ROOT);
        return SAVE_FILES.contains(p) || SAVE_FOLDERS.contains(p.contains("/") ? p.substring(0, p.indexOf('/')) : p);
    }

    private static void copyTree(File from, File to) throws IOException {
        if (from.isDirectory()) {
            if (!to.isDirectory() && !to.mkdirs()) throw new IOException("Cannot make the folder " + to);
            File[] children = from.listFiles();
            if (children == null) throw new IOException("Cannot read " + from);
            for (File f : children) copyTree(f, new File(to, f.getName()));
            return;
        }
        byte[] buf = new byte[65536];
        try (FileInputStream in = new FileInputStream(from); FileOutputStream out = new FileOutputStream(to)) {
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            out.getFD().sync();
        }
    }

    // An interrupted setup leaves its folder. One with previous-assets may hold the only saves, so it stays.
    private static void removeLeftovers(File base) {
        File[] all = base.listFiles();
        if (all != null) for (File f : all) if (f.getName().matches("prepare-[0-9a-f]{32}") && f.isDirectory() && !new File(f, "previous-assets").exists()) FolderMove.deleteTree(f);
    }

    static void install(InputStream in, File base, FolderMove.Progress progress) throws IOException {
        if (!base.isDirectory() && !base.mkdirs()) throw new IOException("Cannot make the folder " + base);
        removeLeftovers(base);
        File staging = new File(base, "prepare-" + UUID.randomUUID().toString().replace("-", ""));
        File fresh = new File(staging, "assets"), assets = new File(base, "assets"), old = new File(staging, "previous-assets");
        boolean published = false;
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(in, 1 << 18))) {
            long[] expected = header(zip);
            if (expected == null) throw new IOException("This is not a game data pack");
            if (base.getUsableSpace() < expected[1] + (64L << 20)) throw new IOException("Not enough free space: " + (expected[1] >> 20) + " MB are needed");
            if (!fresh.mkdirs()) throw new IOException("Cannot write to " + base);
            Set<String> seen = new HashSet<>();
            byte[] buf = new byte[1 << 17];
            long bytes = 0;
            for (ZipEntry e; (e = zip.getNextEntry()) != null; ) {
                String path = inside(e.getName());
                if (isSave(path) || !seen.add(path.toLowerCase(Locale.ROOT)) || seen.size() > expected[0]) throw new IOException("The pack holds a file that does not belong in it");
                File out = new File(fresh, path), folder = out.getParentFile();
                if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("Cannot make the folder " + folder);
                try (FileOutputStream file = new FileOutputStream(out)) {
                    int n;
                    while ((n = zip.read(buf)) > 0) {   // the ZIP reader compares each file's checksum at its end
                        bytes += n;
                        if (bytes > expected[1]) throw new IOException("The pack is damaged");
                        file.write(buf, 0, n);
                        progress.at((float) bytes / expected[1]);
                    }
                }
            }
            if (seen.size() != expected[0] || bytes != expected[1]) throw new IOException("The pack is not complete. Copy it to this device again.");
            if (!GameFiles.hasStages(fresh)) throw new IOException("The pack holds no game data");
            for (String name : SAVE_FILES) if (new File(assets, name).isFile()) copyTree(new File(assets, name), new File(fresh, name));
            for (String name : SAVE_FOLDERS) if (new File(assets, name).isDirectory()) copyTree(new File(assets, name), new File(fresh, name));
            boolean had = assets.exists();
            if (had && !assets.renameTo(old)) throw new IOException("Cannot replace " + assets);
            published = fresh.renameTo(assets);
            if (!published) {
                if (had) old.renameTo(assets);
                throw new IOException("Cannot put the new data in place");
            }
        } catch (ZipException | EOFException | IllegalArgumentException e) {   // a wrong checksum, a cut file, a name that is not UTF-8
            throw new IOException("The pack is damaged. Copy it to this device again.");
        } finally {
            boolean later = published && old.exists() && staging.renameTo(new File(base, staging.getName().replace("prepare-", "old-")));   // FolderMove.deleteOld
            if (!later && (published || !old.exists())) FolderMove.deleteTree(staging);
        }
    }
}
