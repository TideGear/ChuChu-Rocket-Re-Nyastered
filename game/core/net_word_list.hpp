// Offensive words that names may not use (net_words.hpp). Written by tools/make_word_list.py.
// From "List of Dirty, Naughty, Obscene, and Otherwise Bad Words" (github.com/LDNOOBW), CC BY 4.0
// (creativecommons.org/licenses/by/4.0), changed: shortened to what fits in a name, ordinary words left out, some added.
#pragma once
namespace ccr { namespace net {
inline const char* const kBadWords[] = {
    "2g1c", "2girls1cup", "acrotomophilia", "anal", "anale", "analritter", "anilingus", "anus", "apeshit", "arrusa", "arruso", "arsch", "arschficker", "arschlecker",
    "arschloch", "arsehole", "ass", "asshole", "assmunch", "autoerotic", "bagascia", "bagassa", "baiser", "baldracca", "ballgag", "balllicking", "ballsack", "ballsucking",
    "bangbros", "bastard", "bastardo", "bbw", "bdsm", "beaner", "beaners", "beastiality", "beaverlips", "bestiality", "bigbreasts", "bigtits", "bimbos", "bitch", "bitches",
    "blackcock", "blowjob", "blowyourload", "blumpkin", "bocchinara", "bocchino", "bollera", "bollocks", "boner", "boob", "boobs", "branlage", "branler", "branlette",
    "branleur", "branleuse", "bucaiolo", "bukkake", "bulldyke", "bullshit", "bumsen", "bunghole", "busone", "buttcheeks", "butthole", "cabron", "cagare", "cagata", "camgirl",
    "camslut", "camwhore", "carpetmuncher", "cazzata", "cazzimma", "cazzo", "cazzone", "chiasse", "chiavare", "chiavata", "chier", "chink", "chiottes", "chupapollas",
    "cialis", "clit", "clito", "clitoris", "clusterfuck", "cock", "cocks", "coglione", "coglioni", "connard", "connasse", "coon", "coons", "coprolagnia", "coprophilia",
    "couilles", "cramouille", "cul", "culattina", "culattone", "culo", "cum", "cumming", "cumshot", "cumshots", "cunnilingus", "cunt", "cunts", "darkie", "daterape",
    "deepthroat", "dendrophilia", "dick", "dickhead", "dicks", "dildo", "ditalino", "doggiestyle", "doggystyle", "dogstyle", "dominatrix", "doubledong", "dryhump",
    "eatmyass", "ejaculation", "emmerdant", "emmerder", "emmerdeur", "emmerdeuse", "encule", "enculer", "enculeur", "enculeurs", "erotic", "erotism", "fag", "faggot",
    "faggots", "fags", "fck", "felch", "fellatio", "feltch", "femalesquirting", "femdom", "fica", "fick", "ficken", "figa", "figone", "filledepute", "filsdepute",
    "fingerbang", "fisting", "flittchen", "follador", "follar", "footfetish", "footjob", "fottere", "fottersi", "fotze", "foutre", "fracicone", "fregna", "frocio", "froscio",
    "frotting", "fuck", "fuckin", "fucking", "fucktards", "fudgepacker", "fuk", "fuq", "futanari", "gangbang", "gaysex", "genitals", "giantcock", "gilipichis", "gilipollas",
    "goatcx", "goatse", "gokkun", "gook", "goregasm", "gouine", "grogniasse", "groupsex", "gspot", "hacerunapaja", "haciendoelamor", "handjob", "heilhitler", "hentai",
    "hijadeputa", "hijaputa", "hijodeputa", "hijoputa", "hitler", "homoerotic", "honkey", "howtomurder", "hure", "hurensohn", "incazzarsi", "incest", "incoglionirsi",
    "jackoff", "jailbait", "jerkoff", "jigaboo", "jiggaboo", "jiggerboo", "jilipollas", "jizz", "kackbratze", "kacke", "kacken", "kackwurst", "kanake", "kapullo", "kike",
    "killyourself", "kinkster", "kkk", "kys", "lameculos", "leccaculo", "livesex", "lolita", "malesquirting", "marica", "maricon", "mariconazo", "masturbate", "masturbating",
    "masturbation", "merda", "merdata", "merde", "merdeuse", "merdeux", "merdoso", "mierda", "mignotta", "milf", "minchia", "minchione", "morgenlatte", "motherfucker",
    "muffdiver", "muffdiving", "nambla", "nazi", "nazis", "neger", "neonazi", "nerchia", "nigga", "niggas", "nigger", "niggers", "nignog", "nimphomania", "nippel", "nipple",
    "nipples", "niquetamere", "niquetarace", "nsfw", "nsfwimages", "ntm", "nudity", "nutte", "nutten", "nympho", "nymphomania", "omorashi", "onanieren", "orgasm", "orgasmus",
    "orgy", "paedophile", "paki", "pedobear", "pedophile", "pegging", "pendejo", "penis", "phonesex", "pieceofshit", "pikey", "pimmel", "pinnolone", "pirla", "pisciare",
    "piscio", "pissen", "pissing", "pisspig", "polesmoker", "polla", "pollas", "ponyplay", "poontang", "poopchute", "porcamadonna", "porcaputtana", "porn", "porno",
    "pornography", "pouffiasse", "poussecrotte", "pthc", "pubes", "punany", "puppami", "pussies", "pussy", "puta", "putain", "pute", "puttana", "queaf", "queef", "raghead",
    "ragingboner", "rape", "raping", "rapist", "recchione", "rectum", "retard", "retards", "rimjob", "rimming", "rincoglionire", "rompiballe", "rompipalle", "salaud",
    "salope", "sborra", "sborrata", "sborrone", "sbrodolata", "scheisser", "schlampe", "schlong", "schwanzlutscher", "schwuchtel", "scopare", "scopata", "scorreggiare",
    "semen", "sex", "sexcam", "sexo", "sexooral", "shavedbeaver", "shavedpussy", "shemale", "shit", "shitblimp", "shithead", "shitty", "siegheil", "slanteye", "slinguare",
    "slinguata", "slut", "sluts", "smandrappata", "smut", "sodomize", "sodomy", "soplagaitas", "soplapollas", "spastic", "spic", "splooge", "spompinare", "spooge",
    "spreadlegs", "stfu", "sticchio", "strapon", "stronza", "stronzata", "stronzo", "succhiami", "suck", "sucks", "sverginare", "swastika", "tapette", "teabagging",
    "testadicazzo", "tetasgrandes", "tette", "threesome", "throating", "thumbzilla", "tit", "tits", "tittchen", "titten", "titties", "titty", "towelhead", "tranny",
    "travesti", "tribadism", "troia", "troncher", "trouducul", "tubgirl", "twat", "twink", "upskirt", "urethraplay", "urophilia", "vaffanculo", "vagina", "vetealamierda",
    "viagra", "vibrator", "vollpfosten", "vorarephilia", "voyeurweb", "vulva", "wank", "wetback", "whitepower", "whore", "whores", "wichse", "wichsen", "wichser", "worldsex",
    "wtf", "xxx", "yaoi", "yiffy", "zoccola", "zoophilia", nullptr};
inline const char* const kBadAnywhere[] = {
    "fuck", "nigger", "nigga", "faggot", "motherfuck", nullptr};
inline const char* const kBadInside[] = {
    "asshole", "arsehole", "bitch", "blowjob", "bullshit", "pedophil", "paedophil", "pornhub", "whore", "hurensohn", "arschloch", "schwuchtel", "vaffanculo", "puttana",
    "gilipollas", "hijoputa", "hijodeputa", "connard", "enculeur", "filsdepute", "jigaboo", "gangbang", "cumshot", "dildo", "rapist", nullptr};
inline const char* const kFineWords[] = {
    "therapist", "therapists", nullptr};
} } // namespace ccr::net
