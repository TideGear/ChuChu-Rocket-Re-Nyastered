// The words of the online screens. The Dreamcast look takes the English ones (the disc's own sentences where it has one); the Mobile look has all six languages of the mobile game, with its own
// words where it has them (Host, Computer, Weak, ...). Japanese is written in kana, the characters the exported font holds. '%' stands for a name or a number.
#pragma once
enum NetText {
    tHostGame, tBackToGame, tEnterAddress, tName, tExit, tUpdate, tCreateRoom, tMoreRooms, tJoinGame, tStartGame, tHostStarts, tRules, tPlayHere, tPlayerHere, tOpen, tRemovePlayer, tBack, tContinue, tDisconnect,
    tPlayer, tServer, tRooms, tMenu, tPeopleHere, tTeamBattle, tBattle,
    tRule0, tRuleStage, tRuleStages, tRuleTime, tRuleWins, tRuleSpeed, tRuleMice, tRuleArrows, tRuleRoulette, tRuleCats, tRuleSpeeds, tRuleComputers, tRuleNext, tRuleHandicap,
    tMinutes, tHigh, tNormal, tOn, tOff, tRandomStage, tNextStage, tLevel0, tLevel1, tLevel2, tLevel3, tLevel4, tRandomLevel = tLevel4,
    tHost, tGone, tYourAddress, tToInternet, tOnlyNetwork, tAskingRouter, tGbaNeeded, tLooking, tFound, tConnecting,
    tAskRoom, tAskNewPassword, tAskPassword, tAskName, tAskAddress, tSymbols, tCancel, tOk, tWaiting, tLineLost, tHasLeft, tIsBack,
    tNoAnswer, tLostConnection, tRoomFull, tWrongPassword, tServerFull, tTooManyHere, tBadVersion, tNoSuchRoom, tPlaying, tNeedsRom, tOtherBoards, tKicked, tNotReady, tTooManyRooms, tServerClosed, tBadAddress, tNoNetwork, tSeatTaken, tOutOfStep, tNotNow, tNoStages,
    NetTexts };
inline const char* const kNetText[NetTexts][6] = {
    {"Host a game", "Héberger une partie", "Ospita una partita", "Spiel hosten", "Crear una partida", "ゲームを ひらく"},
    {"Back to the game", "Retour à la partie", "Torna alla partita", "Zurück zum Spiel", "Volver a la partida", "ゲームに もどる"},
    {"Enter an address", "Saisir une adresse", "Inserisci un indirizzo", "Adresse eingeben", "Escribir una dirección", "アドレスを いれる"},
    {"Name", "Nom", "Nome", "Name", "Nombre", "なまえ"},
    {"Exit", "Quitter", "Esci", "Beenden", "Salir", "おわる"},
    {"Update", "Mise à jour", "Aggiorna", "Update", "Actualizar", "アップデート"},
    {"Create a room", "Créer un salon", "Crea una stanza", "Raum erstellen", "Crear una sala", "へやを つくる"},
    {"More rooms", "Autres salons", "Altre stanze", "Weitere Räume", "Más salas", "つぎの へや"},
    {"Join the game", "Rejoindre la partie", "Entra nella partita", "Mitspielen", "Unirse a la partida", "ゲームに はいる"},
    {"Start game", "Lancer la partie", "Inizia la partita", "Spiel starten", "Empezar la partida", "ゲーム スタート"},
    {"The host starts", "L'hôte lancera la partie", "L'host avvia la partita", "Der Host startet", "Empieza el anfitrión", "ホストを まっています"},
    {"Rules", "Règles", "Regole", "Regeln", "Reglas", "ルール"},
    {"Play here", "Jouer ici", "Gioca qui", "Hier spielen", "Jugar aquí", "ここで あそぶ"},
    {"Player % here", "Joueur % ici", "Giocatore % qui", "Spieler % hier", "Jugador % aquí", "プレイヤー%が ここで あそぶ"},
    {"Open", "Libre", "Libero", "Frei", "Libre", "あき"},
    {"Remove player", "Exclure le joueur", "Espelli il giocatore", "Spieler entfernen", "Expulsar al jugador", "プレイヤーを はずす"},
    {"Back", "Retour", "Indietro", "Zurück", "Volver", "もどる"},
    {"Continue", "Continuer", "Continua", "Weiter", "Continuar", "つづける"},
    {"Disconnect", "Déconnecter", "Disconnetti", "Verbindung trennen", "Desconectar", "せつぞくを きる"},
    {"Player", "Joueur", "Giocatore", "Spieler", "Jugador", "プレイヤー"},
    {"Server", "Serveur", "Server", "Server", "Servidor", "サーバー"},
    {"Rooms", "Salons", "Stanze", "Räume", "Salas", "へや"},
    {"Menu", "Menu", "Menu", "Menü", "Menú", "メニュー"},
    {"Players here", "Joueurs ici", "Giocatori qui", "Spieler hier", "Jugadores aquí", "ここの プレイヤー"},
    {"Team Battle", "Bataille en équipe", "Battaglia a squadre", "Teamkampf", "Batalla en equipo", "チームバトル"},
    {"4P Battle", "Bataille", "Battaglia", "Kampf", "Batalla", "バトル"},
    {"Game", "Jeu", "Gioco", "Spiel", "Juego", "ゲーム"},
    {"Stage", "Étape", "Fase", "Stage", "Fase", "ステージ"},
    {"Stages from", "Étapes de", "Fasi da", "Stages von", "Fases de", "ステージの もと"},
    {"Play time", "Temps", "Tempo", "Zeit", "Tiempo", "じかん"},
    {"Wins needed", "Victoires", "Vittorie", "Siege", "Victorias", "かちすう"},
    {"Game speed", "Vitesse", "Velocità", "Tempo", "Velocidad", "スピード"},
    {"? mice", "Souris ?", "Topi ?", "?-Mäuse", "Ratones ?", "？ネズミ"},
    {"Arrow reset", "Tourner ses flèches", "Gira le frecce", "Pfeile drehen", "Girar flechas", "やじるしを まわす"},
    {"GBA roulette", "Roulette GBA", "Roulette GBA", "GBA-Roulette", "Ruleta GBA", "GBAルーレット"},
    {"Cats", "Chats", "Gatti", "Katzen", "Gatos", "ネコ"},
    {"Speeds from", "Vitesses de", "Velocità da", "Tempo von", "Velocidad de", "スピードの もと"},
    {"Computers", "Ordinateurs", "Computer", "Computer", "Ordenadores", "コンピュータ"},
    {"Next stage", "Étape suivante", "Fase seguente", "Nächster Stage", "Fase siguiente", "つぎの ステージ"},
    {"Handicap %", "Handicap %", "Handicap %", "Handicap %", "Handicap %", "ハンデ %"},
    {"% min", "% min", "% min", "% Min.", "% min", "%ふん"},
    {"High", "Haut", "Alto", "Hoch", "Alto", "おおい"},
    {"Normal", "Normal", "Normale", "Normal", "Normal", "ふつう"},
    {"On", "Oui", "Sì", "Ein", "Sí", "オン"},
    {"Off", "Non", "No", "Aus", "No", "オフ"},
    {"Random", "Aléatoire", "Casuale", "Zufall", "Aleatorio", "ランダム"},
    {"Next", "Suivante", "Seguente", "Nächster", "Siguiente", "じゅんばん"},
    {"Weak", "Faible", "Debole", "Schwach", "Débil", "よわい"},
    {"Hates Cats", "Anti-chats", "Odia i gatti", "Hasst Katzen", "Odia gatos", "ネコぎらい"},
    {"Loves Mice", "Fan de souris", "Adora i topi", "Liebt Mäuse", "Adora ratones", "ネズミずき"},
    {"Tough", "Fort", "Duro", "Schwer", "Difícil", "つよい"},
    {"Random", "Aléatoire", "Casuale", "Zufall", "Aleatorio", "ランダム"},
    {"Host", "Hôte", "Host", "Host", "Anfitrión", "ホスト"},
    {"Disconnected", "Déconnecté", "Disconnesso", "Getrennt", "Desconectado", "せつぞくが きれた"},
    {"Your address:", "Votre adresse :", "Il tuo indirizzo:", "Deine Adresse:", "Tu dirección:", "あなたの アドレス"},
    {"Open to the internet", "Ouvert à Internet", "Aperto a Internet", "Aus dem Internet erreichbar", "Abierto a Internet", "インターネットから はいれます"},
    {"Only in your network", "Seulement dans votre réseau", "Solo nella tua rete", "Nur in deinem Netzwerk", "Solo en tu red", "おなじ ネットワークだけ"},
    {"Asking your router...", "Demande au routeur...", "Richiesta al router...", "Router wird gefragt...", "Consultando el router...", "ルーターに きいています"},
    {"GBA rules: every player\nneeds the GBA game.", "Règles GBA : chaque joueur\ndoit avoir le jeu GBA.", "Regole GBA: ogni giocatore\ndeve avere il gioco GBA.", "GBA-Regeln: Jeder Spieler\nbraucht das GBA-Spiel.", "Reglas GBA: cada jugador\nnecesita el juego de GBA.", "GBAの ルールです。\nみんなに GBAの ゲームが いります。"},
    {"Looking for games in\nyour network...", "Recherche de parties\ndans votre réseau...", "Ricerca di partite\nnella tua rete...", "Spiele in deinem\nNetzwerk suchen...", "Buscando partidas\nen tu red...", "ネットワークで ゲームを\nさがしています"},
    {"Games in your network: %", "Parties dans le réseau : %", "Partite nella rete: %", "Spiele im Netzwerk: %", "Partidas en tu red: %", "みつかった ゲーム： %"},
    {"Connecting to the server...\nThis may take some time.\nPlease wait...", "Connexion au serveur...\nVeuillez patienter...", "Connessione al server...\nAttendere...", "Verbindung wird hergestellt...\nBitte warten...", "Conectando al servidor...\nEspera...", "サーバーに せつぞくして います。\nしばらく おまちください。"},
    {"Enter room name.", "Nom du salon", "Nome della stanza", "Name des Raums", "Nombre de la sala", "へやの なまえを いれてください"},
    {"You can set a password for your room.", "Mot de passe du salon (facultatif)", "Password della stanza (facoltativa)", "Passwort für den Raum (freiwillig)", "Contraseña de la sala (opcional)", "パスワードを つけられます"},
    {"Enter password.", "Saisissez le mot de passe", "Inserisci la password", "Passwort eingeben", "Escribe la contraseña", "パスワードを いれてください"},
    {"Enter your name.", "Saisissez votre nom", "Inserisci il tuo nome", "Deinen Namen eingeben", "Escribe tu nombre", "なまえを いれてください"},
    {"Enter the address of the server.", "Saisissez l'adresse du serveur", "Inserisci l'indirizzo del server", "Adresse des Servers eingeben", "Escribe la dirección del servidor", "サーバーの アドレスを いれてください"},
    {"Symbols", "Symboles", "Simboli", "Zeichen", "Símbolos", "きごう"},
    {"Cancel", "Annuler", "Annulla", "Abbrechen", "Cancelar", "キャンセル"},
    {"OK", "OK", "OK", "OK", "OK", "OK"},
    {"Waiting for the other players.\nPlease wait...", "En attente des autres joueurs.\nVeuillez patienter...", "In attesa degli altri giocatori.\nAttendere...", "Warten auf die anderen Spieler.\nBitte warten...", "Esperando a los demás jugadores.\nEspera...", "ほかの プレイヤーを\nまっています"},
    {"The line has been disconnected.\nConnecting again...", "La connexion a été coupée.\nNouvelle tentative...", "Connessione interrotta.\nNuovo tentativo...", "Die Verbindung ist abgebrochen.\nNeuer Versuch...", "Se ha cortado la conexión.\nConectando de nuevo...", "せつぞくが きれました。\nもういちど せつぞくして います"},
    {"% has left. A computer plays on.", "% est parti. L'ordinateur continue.", "% è uscito. Continua il computer.", "% ist weg. Ein Computer spielt weiter.", "% ha salido. Sigue el ordenador.", "%が ぬけました。 コンピュータに かわります"},
    {"% is back.", "% est de retour.", "% è tornato.", "% ist zurück.", "% ha vuelto.", "%が もどりました"},
    {"There is no response from the server.\nThe server may be busy, or down for\nmaintenance. Please wait, and try again later.", "Le serveur ne répond pas.\nRéessayez plus tard.", "Il server non risponde.\nRiprova più tardi.", "Der Server antwortet nicht.\nBitte später noch einmal versuchen.", "El servidor no responde.\nInténtalo más tarde.", "サーバーから へんじが ありません。\nあとで もういちど ためしてください。"},
    {"The line has been disconnected.", "La connexion a été coupée.", "La connessione è stata interrotta.", "Die Verbindung wurde getrennt.", "Se ha cortado la conexión.", "せつぞくが きれました。"},
    {"Access denied, room is full.", "Ce salon est complet.", "La stanza è piena.", "Der Raum ist voll.", "La sala está llena.", "この へやは いっぱいです。"},
    {"Password error...", "Mot de passe incorrect.", "Password errata.", "Falsches Passwort.", "Contraseña incorrecta.", "パスワードが ちがいます。"},
    {"Access denied, server is full.", "Ce serveur est complet.", "Il server è pieno.", "Der Server ist voll.", "El servidor está lleno.", "この サーバーは いっぱいです。"},
    {"Too many players from your address\nare on this server.", "Trop de joueurs de votre adresse\nsont sur ce serveur.", "Troppi giocatori dal tuo indirizzo\nsu questo server.", "Zu viele Spieler von deiner Adresse\nsind auf diesem Server.", "Hay demasiados jugadores\nde tu dirección en el servidor.", "おなじ アドレスの プレイヤーが\nおおすぎます。"},
    {"The other side has a different version\nof the game. Please update both.", "Les versions du jeu sont différentes.\nMettez les deux à jour.", "Le versioni del gioco sono diverse.\nAggiornatele entrambe.", "Die Spielversionen sind verschieden.\nBitte beide aktualisieren.", "Las versiones del juego son distintas.\nActualiza las dos.", "ゲームの バージョンが ちがいます。\nアップデートして ください。"},
    {"This room no longer exists.", "Ce salon n'existe plus.", "Questa stanza non esiste più.", "Diesen Raum gibt es nicht mehr.", "Esta sala ya no existe.", "この へやは もう ありません。"},
    {"A game is being played there.\nPlease wait, and try again later.", "Une partie est en cours.\nRéessayez plus tard.", "È in corso una partita.\nRiprova più tardi.", "Dort läuft gerade ein Spiel.\nBitte später noch einmal versuchen.", "Hay una partida en curso.\nInténtalo más tarde.", "いま ゲームを しています。\nあとで もういちど ためしてください。"},
    {"This room uses rules or stages of the\nGame Boy Advance game.\nEvery player needs its files.", "Ce salon utilise le jeu Game Boy Advance.\nChaque joueur doit avoir ses fichiers.", "Questa stanza usa il gioco Game Boy Advance.\nOgni giocatore deve avere i suoi file.", "Dieser Raum nutzt das Game-Boy-Advance-Spiel.\nJeder Spieler braucht dessen Dateien.", "Esta sala usa el juego de Game Boy Advance.\nCada jugador necesita sus archivos.", "この へやは ゲームボーイアドバンスの\nゲームを つかいます。\nみんなに その ファイルが いります。"},
    {"The battle stages of your game files are\nnot the same as the host's.", "Vos étapes de bataille ne sont pas\nles mêmes que celles de l'hôte.", "I tuole fasi di battaglia non sono\nuguali a quelli dell'host.", "Deine Kampf-Stages sind nicht\ndie gleichen wie beim Host.", "Tus fases de batalla no son\niguales a las del anfitrión.", "ホストと バトルステージが\nちがいます。"},
    {"The host has removed you from the room.", "L'hôte vous a exclu du salon.", "L'host ti ha espulso dalla stanza.", "Der Host hat dich aus dem Raum entfernt.", "El anfitrión te ha expulsado de la sala.", "ホストに へやから はずされました。"},
    {"Not everyone is in the room yet.\nPlease wait.", "Tout le monde n'est pas encore là.\nVeuillez patienter.", "Non ci sono ancora tutti.\nAttendere.", "Es sind noch nicht alle im Raum.\nBitte warten.", "Aún no están todos en la sala.\nEspera.", "まだ みんなが そろって いません。\nおまちください。"},
    {"The server has no space for another room.", "Le serveur n'a plus de place\npour un autre salon.", "Il server non ha posto\nper un'altra stanza.", "Auf dem Server ist kein Platz\nfür einen weiteren Raum.", "El servidor no tiene sitio\npara otra sala.", "これいじょう へやを つくれません。"},
    {"The host has closed the game.", "L'hôte a fermé la partie.", "L'host ha chiuso la partita.", "Der Host hat das Spiel geschlossen.", "El anfitrión ha cerrado la partida.", "ホストが ゲームを とじました。"},
    {"This address was not found.\nPlease check it.", "Adresse introuvable.\nVérifiez-la.", "Indirizzo non trovato.\nControllalo.", "Diese Adresse wurde nicht gefunden.\nBitte prüfen.", "No se ha encontrado la dirección.\nCompruébala.", "アドレスが みつかりません。\nたしかめて ください。"},
    {"Unable to connect to the network.", "Connexion au réseau impossible.", "Impossibile connettersi alla rete.", "Keine Verbindung zum Netzwerk möglich.", "Imposible conectarse a la red.", "ネットワークに せつぞくできません。"},
    {"Another player was faster.", "Un autre joueur a été plus rapide.", "Un altro giocatore è stato più veloce.", "Ein anderer Spieler war schneller.", "Otro jugador ha sido más rápido.", "ほかの プレイヤーが さきでした。"},
    {"The players' games no longer matched.\nThe game was ended.", "Les parties ne correspondaient plus.\nLa partie est terminée.", "Le partite non coincidevano più.\nLa partita è finita.", "Die Spiele stimmten nicht mehr überein.\nDas Spiel wurde beendet.", "Las partidas ya no coincidían.\nLa partida ha terminado.", "ゲームの ないようが あわなくなり、\nおわりに しました。"},
    {"This is not possible now.", "Impossible pour le moment.", "Ora non è possibile.", "Das geht jetzt nicht.", "Ahora no es posible.", "いまは できません。"},
    {"Online play is not possible here:\nthe battle stages are missing.", "Jeu en ligne impossible :\nil manque les étapes de bataille.", "Gioco online impossibile:\nmancano le fasi di battaglia.", "Online-Spiel nicht möglich:\nDie Kampf-Stages fehlen.", "No se puede jugar online:\nfaltan las fases de batalla.", "バトルステージが ないので\nオンラインで あそべません。"},
};
// UTF-8 to what drawTitle() draws: Latin-1, and Shift-JIS for kana and full-width marks.
inline std::string netLetters(const char* s) {
    std::string out; const auto* p = reinterpret_cast<const unsigned char*>(s);
    while (*p) {
        unsigned c = *p++; if (c >= 0xe0) { c = (c & 15) << 12 | (unsigned)(p[0] & 63) << 6 | (unsigned)(p[1] & 63); p += 2; } else if (c >= 0xc0) { c = (c & 31) << 6 | (unsigned)(*p & 63); ++p; }
        unsigned j = 0; if (c >= 0x3041 && c <= 0x3093) j = 0x829f + c - 0x3041; else if (c >= 0x30a1 && c <= 0x30f6) { j = 0x8340 + c - 0x30a1; if (j >= 0x837f) ++j; }
        else if (c == 0x30fc) j = 0x815b; else if (c == 0x3001) j = 0x8141; else if (c == 0x3002) j = 0x8142; else if (c == 0xff1f) j = 0x8148; else if (c == 0xff1a) j = 0x8146;
        if (j) { out += (char)(j >> 8); out += (char)j; } else out += (char)c;
    }
    return out;
}
inline std::string netText(int lang, int id, const std::string& in = {}) {
    std::string t = netLetters(kNetText[id][lang < 0 || lang > 5 ? 0 : lang]); const size_t at = t.find('%'); if (at != std::string::npos) t.replace(at, 1, in); return t;
}
inline int netText(net::Code c) {
    using namespace net; switch (c) {
    case NoAnswer: return tNoAnswer; case LostConnection: return tLostConnection; case RoomFull: return tRoomFull; case WrongPassword: return tWrongPassword; case ServerFull: return tServerFull; case TooManyHere: return tTooManyHere; case BadVersion: return tBadVersion;
    case NoSuchRoom: return tNoSuchRoom; case Playing: return tPlaying; case NeedsRom: return tNeedsRom; case OtherBoards: return tOtherBoards; case Kicked: return tKicked; case NotReady: return tNotReady; case TooManyRooms: return tTooManyRooms; case ServerClosed: return tServerClosed;
    case BadAddress: return tBadAddress; case NoNetwork: return tNoNetwork; case SeatTaken: return tSeatTaken; case OutOfStep: return tOutOfStep; default: return tNotNow; }
}
