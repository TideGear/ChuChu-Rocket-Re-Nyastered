#define main ccrApplicationMain
#include "../app/main.cpp"
#undef main

static void check(bool passed, const char* name) {
    if (!passed) { fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
    printf("passed: %s\n", name);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: challenge_controller_test <assets>\n");
        return 2;
    }
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    check(SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) == 0, "SDL controller and audio initialization");
    int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
        SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    check(device >= 0, "virtual controller attachment");
    SDL_Joystick* stick = SDL_JoystickOpen(device);
    check(stick != nullptr, "virtual joystick open");
    App app;
    app.headless = true;
    app.root = argv[1];
    app.loadSoundFiles();
    gApp = &app;
    SDL_AudioSpec audio{};
    audio.freq = 44100;
    audio.format = AUDIO_S16SYS;
    audio.channels = 2;
    audio.samples = 1024;
    audio.callback = App::audioCb;
    audio.userdata = &app;
    app.adev = SDL_OpenAudioDevice(nullptr, 0, &audio, nullptr, 0);
    check(app.adev != 0, "dummy audio device for roulette voice routing");
    app.rouletteVoice[0] = {101, 102, 103, 104};
    app.rouletteVoiceJapanese[0] = {201, 202, 203, 204};
    app.sfx.resize(128);
    app.sfx[10] = {301, 302, 303, 304};
    app.playBattleSfx(117);
    check(app.voices.size() == 1 && app.voices.back().d == &app.rouletteVoice[0] &&
          app.voices.back().slot == 5,
          "Battle roulette outcome cue uses localized roulette clip and reserved slot 5");
    app.voices.clear();
    app.lang = 5;
    app.playBattleSfx(117);
    check(app.voices.size() == 1 && app.voices.back().d == &app.rouletteVoiceJapanese[0] &&
          app.voices.back().slot == 6,
          "Japanese Battle roulette outcome selects its localized voice clip");
    app.voices.clear();
    app.lang = 0;
    app.playBattleSfx(10);
    check(app.voices.size() == 1 && app.voices.back().d == &app.sfx[10] &&
          app.voices.back().slot == 0,
          "ordinary Battle roulette sound stays in the standard SFX slots");
    app.voices.clear();
    if (std::filesystem::exists(app.root + "/dreamcast")) {   // a mobile-only cache has no Dreamcast cues
    check(!app.sfx[117].empty() && !app.sfxJapanese[117].empty(),
          "Dreamcast image supplies English and Japanese roulette voice cue WAVs");
    app.rouletteVoice[0].clear();
    app.rouletteVoiceJapanese[0].clear();
    app.nextRouletteSlot = 0;
    app.playBattleSfx(117);
    check(app.voices.size() == 1 && app.voices.back().d == &app.sfx[117] &&
          app.voices.back().slot == 5,
          "Dreamcast-only English roulette cue falls back to its extracted cue WAV");
    app.voices.clear();
    app.lang = 5;
    app.nextRouletteSlot = 0;
    app.playBattleSfx(117);
    check(app.voices.size() == 1 && app.voices.back().d == &app.sfxJapanese[117] &&
          app.voices.back().slot == 5,
          "Dreamcast-only Japanese roulette cue falls back to its localized extracted cue WAV");
    app.voices.clear();
    app.lang = 0;
    app.nextRouletteSlot = 0;
    {
        ChallengeMode roulette;
        check(roulette.load(app.root, 24), "final Challenge roulette-audio load");
        roulette.bgame.phase = ChallengeGame::Play;
        roulette.tick(app);   // installs the production BattleGame sound hook
        roulette.bgame.game.sfx(117);
        check(app.voices.size() == 1 && app.voices.back().d == &app.sfx[117] &&
              app.voices.back().slot == 5,
              "final Challenge BattleGame hook routes Dreamcast-only roulette cue through its dedicated voice slot");
        app.voices.clear();
    }
    }
    {
        ChallengeMode challenge;
        check(challenge.load(app.root, 0), "normal Challenge load");
        check(challenge.controller != nullptr, "existing controller opened on entry");
        // Prefer the virtual pad attached by this test when the host also has
        // a physical controller. Challenge intentionally adopts the first pad.
        SDL_GameControllerClose(challenge.controller);
        challenge.controller = SDL_GameControllerOpen(device);
        check(challenge.controller != nullptr, "virtual controller opened for regression");
        std::vector<int> cues;
        challenge.sfx = [&](int id) { cues.push_back(id); };
        auto button = [&](int id) {
            SDL_Event event{};
            event.type = SDL_CONTROLLERBUTTONDOWN;
            event.cbutton.which = SDL_JoystickInstanceID(
                SDL_GameControllerGetJoystick(challenge.controller));
            event.cbutton.button = static_cast<Uint8>(id);
            challenge.event(app, event);
        };
        button(SDL_CONTROLLER_BUTTON_A);
        check(challenge.phase() == ChallengeGame::Countdown && cues.empty(),
              "controller skip enters Challenge countdown before its task pass");
        challenge.tick(app);
        check(cues == std::vector<int>{16}, "Challenge intro transition requests original cue 16");
        for (int i = 0; i < 34; ++i) challenge.tick(app);
        check(cues == std::vector<int>{16}, "Challenge ready cue waits until countdown frame 36");
        challenge.tick(app);
        check(cues == (std::vector<int>{16, 17}), "Challenge countdown frame 36 requests cue 17");
        for (int i = 0; i < 36; ++i) challenge.tick(app);
        check(cues == (std::vector<int>{16, 17, 18}), "Challenge countdown frame 72 requests cue 18");
        for (int i = 0; i < 36; ++i) challenge.tick(app);
        check(challenge.phase() == ChallengeGame::Play && cues == (std::vector<int>{16, 17, 18, 19}),
              "Challenge countdown frame 108 requests cue 19 before gameplay");
        float initialX = challenge.padAim.x;
        SDL_JoystickSetVirtualButton(stick, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 1);
        SDL_JoystickUpdate();
        for (int i = 0; i < 10; ++i) challenge.tick(app);
        check(challenge.padAim.x > initialX, "held D-pad moves cursor");
        SDL_JoystickSetVirtualButton(stick, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 0);
        SDL_JoystickUpdate();
        SDL_JoystickSetVirtualAxis(stick, SDL_CONTROLLER_AXIS_LEFTX, -32768);
        SDL_JoystickUpdate();
        float analogBefore = challenge.padAim.x;
        challenge.tick(app);
        check(challenge.padAim.x < analogBefore, "analog stick moves cursor");
        SDL_JoystickSetVirtualAxis(stick, SDL_CONTROLLER_AXIS_LEFTX, 0);
        SDL_JoystickUpdate();
        button(SDL_CONTROLLER_BUTTON_START);
        check(challenge.paused, "Start pauses");
        button(SDL_CONTROLLER_BUTTON_Y);

        int before = challenge.game.playTick;
        challenge.tick(app);
        check(challenge.game.playTick == before, "pause freezes simulation");
        check(challenge.game.sim.arrows.empty(), "pause blocks arrow placement");
        button(SDL_CONTROLLER_BUTTON_START);
        check(!challenge.paused, "Start resumes");
        button(SDL_CONTROLLER_BUTTON_Y);
        challenge.tick(app);
        challenge.tick(app);
        check(!challenge.game.sim.arrows.empty(), "face button places an arrow");
        const auto instance = SDL_JoystickInstanceID(
            SDL_GameControllerGetJoystick(challenge.controller));
        SDL_JoystickClose(stick);
        SDL_JoystickDetachVirtual(device);
        SDL_Event removed{};
        removed.type = SDL_CONTROLLERDEVICEREMOVED;
        removed.cdevice.which = instance;
        challenge.event(app, removed);
        check(challenge.controller == nullptr, "disconnect releases controller");
        device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
            SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        check(device >= 0, "replacement controller attachment");
        SDL_Event added{};
        added.type = SDL_CONTROLLERDEVICEADDED;
        added.cdevice.which = device;
        challenge.event(app, added);
        check(challenge.controller != nullptr, "reconnect opens controller");

        cues.clear();
        challenge.begin(24);
        check(challenge.battle && challenge.bgame.type == 5, "final Challenge loads its Dreamcast Battle engine");
        challenge.bgame.phase = ChallengeGame::Play;
        for (int seconds = 5; seconds >= 0; --seconds) {
            challenge.bgame.game.clock = challenge.bgame.game.roundFrames - seconds * 60 - 1;
            challenge.tick(app);
        }
        check(cues == (std::vector<int>{14, 15, 16, 17, 18, 19}) &&
              challenge.phase() == ChallengeGame::Play,
              "final Challenge routes Battle's 5-to-0-second countdown cues through its sound hook");
        challenge.tick(app);
        check(cues == (std::vector<int>{14, 15, 16, 17, 18, 19, 27}) &&
              challenge.phase() == ChallengeGame::Failure,
              "final Challenge dispatches its failure cue after the timed-out battle");
    }
    {
        ChallengeMode puzzle;
        check(puzzle.load(app.root, 0), "puzzle Challenge countdown load");
        std::vector<int> cues;
        puzzle.sfx = [&](int id) { cues.push_back(id); };
        puzzle.game.phase = ChallengeGame::Play;
        for (int seconds = 5; seconds >= 0; --seconds) {
            puzzle.game.playTick = ChallengeGame::kLimitTicks - seconds * 60 - 1;
            puzzle.tick(app);
        }
        check(cues == (std::vector<int>{14, 15, 16, 17, 18, 19}) &&
              puzzle.phase() == ChallengeGame::Play,
              "puzzle Challenge routes 5-to-0-second play-clock cues at exact boundaries");
        puzzle.tick(app);
        check(cues == (std::vector<int>{14, 15, 16, 17, 18, 19, 27}) &&
              puzzle.phase() == ChallengeGame::Failure && puzzle.failureFocusAge == 0,
              "puzzle Challenge timeout failure has no entity-target focus ring");
    }
    {
        ChallengeMode mouseFailure;
        check(mouseFailure.load(app.root, 0), "mouse Challenge failure-focus load");
        mouseFailure.game.sim.lastKilledMouse = 0;
        mouseFailure.game.sim.lastCatInRocket = 1;
        check(mouseFailure.failureFocusTarget() == 0,
              "mouse Challenge failure prioritizes the killed-mouse target");
        mouseFailure.game.sim.lastKilledMouse = -1;
        check(mouseFailure.failureFocusTarget() == 1,
              "mouse Challenge failure falls back to the cat-in-rocket target");
    }
    {
        ChallengeMode catClear;
        check(catClear.load(app.root, 2), "cat-eats Challenge audio load");
        std::vector<int> cues;
        catClear.sfx = [&](int id) { cues.push_back(id); };
        catClear.game.phase = ChallengeGame::Play;
        catClear.game.target = 1;
        catClear.game.sim.killedByCat = 1;
        catClear.saved_ = true;
        catClear.tick(app);
        check(cues.empty() && catClear.phase() == ChallengeGame::Play,
              "cat-eats Challenge waits through its detected success tick");
        catClear.tick(app);
        check(catClear.phase() == ChallengeGame::Result && cues == std::vector<int>({27, 28}),
              "cat-eats Challenge direct Result uses the original result cue pair");
    }
    {
        ChallengeMode catHole;
        check(catHole.load(app.root, 2), "cat-eats Challenge failure audio load");
        std::vector<int> cues;
        catHole.sfx = [&](int id) { cues.push_back(id); };
        catHole.game.phase = ChallengeGame::Play;
        int fallenCat = -1, fallenMouse = -1;
        for (size_t i = 0; i < catHole.game.sim.ents.size(); ++i) {
            if (!catHole.game.sim.ents[i].mouse && fallenCat < 0) fallenCat = (int)i;
            if (catHole.game.sim.ents[i].mouse && fallenMouse < 0) fallenMouse = (int)i;
        }
        check(fallenCat >= 0 && fallenMouse >= 0, "cat-eats Challenge board has cat and mouse failure targets");
        catHole.game.sim.ents[fallenCat].alive = false;
        catHole.game.sim.ents[fallenCat].catHoleFallTick = 0;
        catHole.game.sim.ents[fallenMouse].alive = false;
        catHole.game.sim.ents[fallenMouse].catHoleFallTick = 0;
        catHole.game.sim.lastKilledMouse = fallenMouse;
        catHole.game.sim.killedByHole = 1;
        catHole.tick(app);
        check(cues.empty() && catHole.phase() == ChallengeGame::Play,
              "cat-eats Challenge waits through its detected failure tick");
        catHole.tick(app);
        check(catHole.phase() == ChallengeGame::Failure && cues == std::vector<int>{27},
              "cat-eats Challenge hole failure uses only the original failure cue");
        check(catHole.failureFocusTarget() == fallenCat && catHole.failureFocusAge == 1,
              "cat-eats Challenge hole failure prefers cat-hole target before mouse-hole target");
        catHole.game.sim.ents[fallenCat].catHoleFallTick = -1;
        check(catHole.failureFocusTarget() == fallenMouse,
              "cat-eats Challenge hole failure falls back to the mouse-hole target");
        catHole.tick(app);
        check(catHole.failureFocusAge == 2 && catHole.game.sim.ents[fallenCat].rocketCounter < 1.0f,
              "Challenge focus-ring age and falling-cat animation advance during failure");
    }
    {
        ChallengeMode generator;
        check(generator.load(app.root, 3), "generator Challenge countdown load");
        std::vector<int> cues;
        generator.sfx = [&](int id) { cues.push_back(id); };
        check(generator.battle && generator.bgame.type == 3, "generator Challenge uses BattleGame");
        generator.bgame.phase = ChallengeGame::Play;
        for (int seconds = 5; seconds >= 0; --seconds) {
            generator.bgame.playTick = ChallengeGame::kLimitTicks - seconds * 60 - 1;
            generator.tick(app);
        }
        check(cues == (std::vector<int>{14, 15, 16, 17, 18, 19}),
              "Battle-backed 30-second Challenge routes play-clock cues at exact boundaries");
    }
    {
        ChallengeMode battleArrow;
        check(battleArrow.load(app.root, 3), "Battle-backed Challenge arrow-audio load");
        std::vector<int> cues;
        battleArrow.sfx = [&](int id) { cues.push_back(id); };
        check(battleArrow.battle && battleArrow.bgame.type == 3, "arrow-audio case uses the Battle engine");
        battleArrow.bgame.phase = ChallengeGame::Play;
        battleArrow.tick(app);   // installs BattleGame's normal Challenge sound hook
        cues.clear();
        const FieldLayout field{};
        int openX = -1, openY = -1;
        for (int y = 0; y < kRows && openX < 0; ++y)
            for (int x = 0; x < kCols; ++x)
                if (battleArrow.bgame.game.sim.fieldCollision(x, y) == 0) { openX = x; openY = y; break; }
        check(openX >= 0, "arrow-audio case finds an open board cell");
        battleArrow.aim = {field.x(openX + 0.5f), field.y(openY + 0.5f), true, field};
        battleArrow.place(app, 0);
        check(cues == std::vector<int>{1}, "accepted Battle-backed Challenge arrow requests cue 1 exactly once");
        cues.clear();
        const auto rocket = battleArrow.bgame.game.sim.rocketPos[0];
        battleArrow.aim = {field.x(rocket[0] + 0.5f), field.y(rocket[1] + 0.5f), true, field};
        battleArrow.place(app, 0);
        check(cues == std::vector<int>{0x13}, "rejected Battle-backed Challenge arrow requests cue 19 exactly once");
    }
    {
        ChallengeMode timed;
        check(timed.load(app.root, 0), "timed Challenge load");
        std::vector<int> cues;
        timed.sfx = [&](int id) { cues.push_back(id); };
        for (int i = 0; i < 119; ++i) timed.tick(app);
        check(timed.music() == -2 && cues.empty(), "Challenge delays its music and intro cue before their original ticks");
        timed.tick(app);
        check(timed.music() == 8 && cues.empty(), "Challenge starts song 8 on task tick 120");
        for (int i = 120; i < ChallengeGame::kIntroFrames - 1; ++i) timed.tick(app);
        check(timed.phase() == ChallengeGame::Intro && cues.empty(), "timed Challenge intro remains active through frame 361");
        timed.tick(app);
        check(timed.phase() == ChallengeGame::Countdown && cues == std::vector<int>{16},
              "timed intro expiry enters countdown and requests cue 16 once at frame 362");
    }
    SDL_JoystickDetachVirtual(device);
    SDL_CloseAudioDevice(app.adev);
    app.adev = 0;
    SDL_Quit();
}
