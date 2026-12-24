package com.renyastered.ccr;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;

// The data move of the Android app, run with a plain JDK: javac -d out android/app/src/main/java/com/renyastered/ccr/FolderMove.java android/FolderMoveTest.java && java -cp out com.renyastered.ccr.FolderMoveTest
public class FolderMoveTest {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); System.out.println("ok   " + what); }
    static void put(Path p, String s) throws Exception { Files.createDirectories(p.getParent()); Files.writeString(p, s); }
    public static void main(String[] args) throws Exception {
        Path top = Files.createTempDirectory("ccr_move"), from = top.resolve("app"), to = top.resolve("CCRR");
        try {
            put(from.resolve("assets/progress.bin"), "cleared"); put(from.resolve("assets/a/b/c.bin"), "x".repeat(700000)); put(from.resolve("saves/empty"), ""); put(from.resolve("import_tmp/junk"), "junk"); Files.createDirectories(from.resolve("assets/none"));
            float[] last = {0}; FolderMove.copy(from.toFile(), to.toFile(), d -> { check(d >= last[0] && d <= 1, "progress goes up"); last[0] = d; });
            check(Files.readString(to.resolve("assets/progress.bin")).equals("cleared") && Files.size(to.resolve("assets/a/b/c.bin")) == 700000 && Files.exists(to.resolve("saves/empty")) && Files.isDirectory(to.resolve("assets/none")), "everything arrives");
            check(!Files.exists(to.resolve("import_tmp")) && !Files.exists(to.resolve(".moving")) && Files.exists(to.resolve(".nomedia")), "no temporary files; the gallery stays out");
            check(Files.exists(from.resolve("assets/progress.bin")), "the old files stay until they are cleared");
            put(from.resolve("assets/progress.bin"), "newer"); FolderMove.copy(from.toFile(), to.toFile(), d -> {});
            check(Files.readString(to.resolve("assets/progress.bin")).equals("newer") && Files.readString(to.resolve("previous-1/assets/progress.bin")).equals("cleared"), "an earlier installation's data is kept beside the new");
            Path blocked = top.resolve("file"); Files.writeString(blocked, "not a folder"); boolean refused = false; try { FolderMove.copy(from.toFile(), blocked.toFile(), d -> {}); } catch (Exception e) { refused = true; }
            check(refused && Files.exists(from.resolve("assets/a/b/c.bin")), "a folder that cannot be made is an error and loses nothing");
            FolderMove.clear(from.toFile()); check(from.toFile().list().length == 0, "clear empties the old folder");
        } finally { FolderMove.deleteTree(top.toFile()); }
    }
}
