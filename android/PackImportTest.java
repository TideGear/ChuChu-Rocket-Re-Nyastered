package com.renyastered.ccr;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

// The pack import of the Android app, run with a plain JDK. One argument: a pack made by `ccr --pack`, to install as well.
// javac -d out android/app/src/main/java/com/renyastered/ccr/{FolderMove,GameFiles,PackImport}.java android/PackImportTest.java && java -cp out com.renyastered.ccr.PackImportTest [pack]
public class PackImportTest {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); System.out.println("ok   " + what); }
    static void put(Path p, String s) throws Exception { Files.createDirectories(p.getParent()); Files.writeString(p, s); }

    static byte[] pack(int version, long files, long bytes, String... entries) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(out)) {
            zip.putNextEntry(new ZipEntry("pack.json")); zip.write(("{\"ccrpack\": " + version + ", \"files\": " + files + ", \"bytes\": " + bytes + "}\n").getBytes(StandardCharsets.UTF_8));
            for (int i = 0; i < entries.length; i += 2) { zip.putNextEntry(new ZipEntry(entries[i])); zip.write(entries[i + 1].getBytes(StandardCharsets.UTF_8)); }
        }
        return out.toByteArray();
    }

    static Path base;
    static String install(byte[] pack) { return install(new ByteArrayInputStream(pack)); }
    static String install(InputStream in) { try { PackImport.install(in, base.toFile(), d -> { if (!(d >= 0 && d <= 1)) throw new AssertionError("progress " + d); }); return null; } catch (Exception e) { return e.getMessage() == null ? e.toString() : e.getMessage(); } }
    static boolean untouched() throws Exception { try (var all = Files.list(base)) { return all.noneMatch(p -> p.getFileName().toString().startsWith("prepare-")) && Files.readString(base.resolve("assets/battle_stages.bin")).equals("boards"); } }

    public static void main(String[] args) throws Exception {
        Path top = Files.createTempDirectory("ccr_pack"); base = top.resolve("CCRR");
        try {
            byte[] good = pack(1, 2, 9, "assets/battle_stages.bin", "boards", "assets/a/b.bin", "abc");
            check(install(good) == null && untouched() && Files.readString(base.resolve("assets/a/b.bin")).equals("abc"), "a pack arrives on an empty device");
            put(base.resolve("assets/progress.bin"), "mine"); put(base.resolve("assets/puzzle_edit/x/1.vms"), "drawn"); put(base.resolve("assets/stale.bin"), "old");
            check(install(good) == null && Files.readString(base.resolve("assets/progress.bin")).equals("mine") && Files.readString(base.resolve("assets/puzzle_edit/x/1.vms")).equals("drawn") && !Files.exists(base.resolve("assets/stale.bin")), "again: saves stay, old data goes");
            for (String bad : new String[]{"assets/../../evil", "../evil", "evil", "/evil", "assets//evil", "assets/", "assets/a\\..\\evil", "assets/C:evil", "assets/.nomedia", "assets/progress.bin", "assets/Progress.BIN", "assets/imports/x", "assets/a/B.bin"})
                check(install(pack(1, 3, 9, "assets/battle_stages.bin", "new", "assets/a/b.bin", "abc", bad, "abc")) != null && untouched() && !Files.exists(top.resolve("evil")) && !Files.exists(base.resolve("evil")), "refused: " + bad);
            check(install(pack(1, 3, 9, "assets/battle_stages.bin", "new")) != null && untouched(), "a missing file is noticed");
            check(install(pack(1, 1, 2, "assets/battle_stages.bin", "new")) != null && untouched(), "more data than announced is refused");
            check(install(pack(1, 1, 3, "assets/x.bin", "new")) != null && untouched(), "a pack without boards is refused");
            check(install(pack(1, 1, 900000000000L, "assets/battle_stages.bin", "new")).contains("free space") && untouched(), "not enough space is said beforehand");
            check(install(pack(2, 1, 3, "assets/battle_stages.bin", "new")).contains("newer version") && untouched(), "a later kind of pack asks for an update");
            check(install("not a zip at all".getBytes()) != null && untouched(), "another file is refused");
            for (int cut = 1; cut < 3; ++cut) { byte[] part = java.util.Arrays.copyOf(good, good.length * cut / 5); check(install(part) != null && untouched(), "a cut pack is refused (" + cut + ")"); }
            StringBuilder text = new StringBuilder(); java.util.Random r = new java.util.Random(1); for (int i = 0; i < 40000; ++i) text.append((char) (32 + r.nextInt(90)));   // a changed byte inside the data: only the checksum can tell
            byte[] flipped = pack(1, 1, 40000, "assets/battle_stages.bin", text.toString()); check(install(flipped.clone()) == null, "a longer pack"); install(good); flipped[flipped.length / 2] ^= 4; String said = install(flipped); check(said != null && said.contains("damaged") && untouched(), "a damaged pack is refused: " + said);
            check(PackImport.isPack(new ByteArrayInputStream(good)) && !PackImport.isPack(new ByteArrayInputStream("PK".getBytes())), "a pack is recognised");
            Path left = base.resolve("prepare-" + "a".repeat(32)), saves = base.resolve("prepare-" + "b".repeat(32)); put(left.resolve("assets/x"), "x"); put(saves.resolve("previous-assets/progress.bin"), "x"); install(good);
            check(!Files.exists(left) && Files.exists(saves), "an interrupted setup is cleared away, one with saves is not");
            if (args.length > 0) {
                FolderMove.deleteTree(saves.toFile()); long t = System.nanoTime(); String problem = install(new FileInputStream(args[0])); check(problem == null, "the computer's pack is installed: " + problem);
                if (args.length > 1) { File to = new File(args[1]); check(base.resolve("assets").toFile().renameTo(to), "kept in " + to + ", " + (System.nanoTime() - t) / 1000000 + " ms"); }
            }
        } finally { FolderMove.deleteTree(top.toFile()); }
    }
}
