package com.renyastered.ccr;

import java.io.File;

// What makes a data folder playable: at least one set of boards.
final class GameFiles {
    static boolean hasStages(File assets) {
        return new File(assets, "battle_stages.bin").isFile()
            || new File(assets, "dreamcast_puzzles.bin").isFile()
            || new File(assets, "mobile_puzzles.bin").isFile();
    }
}
