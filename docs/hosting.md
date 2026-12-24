# Hosting online games

There are two ways to host: from inside the game, for one room with your friends, or with the small server program `ccr-server`, which can hold many rooms and stay on day and night.

## From inside the game

1. Open **Network** (Dreamcast look), or **Battle** and then **Host** (Mobile look).
2. Choose **Host a game** and give it a name. A password is optional.
3. Your friends join:
   - **On the same Wi-Fi:** your game appears in their list by itself.
   - **Over the internet:** they choose **Enter an address** and type the address shown in your room.

The room tells you whether people from outside can reach you:

| The room says | Meaning |
| --- | --- |
| Open to the internet | Your router opened the port. Give your friends the address shown. |
| Asking your router... | Wait a few seconds. |
| Only in your network | Your router did not open the port. Open it by hand (below), or use a server. |

The game closes for everyone when the host leaves. For a game that must outlast any one player, use `ccr-server`.

## With ccr-server

`ccr-server` runs on Windows, Linux and macOS. It needs no game files and no graphics, and comes in the same download as the game.

    ccr-server --name "Friday rockets"

Players choose **Enter an address** and type the computer's address, for example `203.0.113.7` or `play.example.org`. Add the port only if you changed it: `play.example.org:20000`. Stop the server with Ctrl+C.

| Option | What it does | Without it |
| --- | --- | --- |
| `--port N` | UDP port | 19784 |
| `--name TEXT` | name shown to players | ChuChu Rocket! |
| `--max-rooms N` | rooms at the same time | 32 |
| `--max-players N` | connected devices | 128 |
| `--per-address N` | devices from one internet address | 8 |
| `--open-port` | asks your router to open the port (UPnP or NAT-PMP) | off |
| `--local-only` | only this computer can connect, for trying it out | off |
| `--data FOLDER` | keeps bans and players' reports in this folder | bans end with the server, and nobody can report |
| `--words FILE` | more words that names may not use, one on each line | the built-in list only |
| `--hide-addresses` | players never see each other's addresses | off |
| `--tell COMMAND` | with `--data`: gives a command to the server running with that folder | |
| `--quiet` | writes no log lines | off |
| `--run-seconds N` | stops by itself | runs until stopped |

Up to three people can play on one device, so a device is not the same as a player.

## Keeping a server friendly

**Names.** There is no chat, so the names of players and rooms are all that strangers can write. A name with an offensive word becomes "Player" or "ChuChu Rocket!". Tricks such as `sh1t` or `s h i t` are caught too, but no list finds everything. Add your own words with `--words`.

**Reports.** With `--data`, players can choose someone they met and report them for a bad name, for spoiling the game or for something else. Reports are written to `reports.txt` in that folder.

**Commands.** Type them while the server runs:

| Command | What it does |
| --- | --- |
| `players` | who is here and who was, with their numbers |
| `rooms` | the open rooms |
| `reports` | what players reported since the server started |
| `kick NUMBER` | removes a player, who can come back |
| `ban NUMBER [DAYS] [REASON]` | keeps a player out; for good without `DAYS` |
| `bans`, `unban NUMBER` | who is banned; lets someone in again |
| `closeroom NUMBER` | closes a room |
| `quit` | stops the server |

If the server runs in the background, use `--tell` from another window:

    ccr-server --data /var/lib/ccr-server --tell "ban 12 7 bad name"

**What a ban can do.** Players have no accounts. A ban holds a player by a secret their game made up, and for the first 30 days also by their internet address. Someone who erases the game's data and gets a new address can come back. Other people in the same home share the address, so they are kept out for those 30 days too.

`bans.txt` holds addresses in a coded form. Keep the folder private.

**In your own game.** The host can choose a player in the room and remove them or keep them out. Every player can also **block** someone: that person cannot join games you host, you do not see their name, and you get a warning before you enter a room they are in. **Players met** lists the people of your last rooms.

## Opening the port

The game uses one **UDP** port, **19784**. If the router does not open it by itself:

1. On the router's page, forward UDP port 19784 to the computer that hosts.
2. Allow the game or `ccr-server` in that computer's firewall, for UDP.

If your internet provider shares one address between several homes, a forwarded port cannot work. The server says so when you use `--open-port`. Host on a rented server instead, or let a friend host.

## Keeping it running on Linux

Save this as `/etc/systemd/system/ccr-server.service`, with the path where you put the program:

    [Unit]
    Description=ChuChu Rocket! Re-Nyastered server
    After=network-online.target
    Wants=network-online.target

    [Service]
    ExecStart=/opt/ccr/ccr-server --name "Friday rockets" --data /var/lib/ccr-server
    StateDirectory=ccr-server
    Restart=on-failure
    DynamicUser=yes
    ProtectSystem=strict
    ProtectHome=yes
    NoNewPrivileges=yes

    [Install]
    WantedBy=multi-user.target

Then run `sudo systemctl enable --now ccr-server`. Read its log with `journalctl -u ccr-server`, and give it commands with `sudo /opt/ccr/ccr-server --data /var/lib/ccr-server --tell "players"`.

## Good to know

- **Versions:** everyone needs a matching version of the game and the server. If they differ, the game says so.
- **Game Boy Advance rules:** a room that uses GBA rules or stages is only for players who have the GBA game's files. The room says so.
- **Passwords:** the password itself is never sent, only a proof that the player knows it. Matches are not encrypted. After six wrong tries, each further guess has to wait five seconds.
- **Addresses:** moves also go directly between players to keep the delay short, so the players in a room can see each other's internet addresses. To prevent that, a player can set **My address** to **Hidden**, or the server can use `--hide-addresses`: moves then go only through the server and take a little longer. The server, or the player who hosts, always sees the addresses.
- **Dropping out:** a computer takes over for a player whose line fails. They can come back with **Back to the game**.
- **Credit:** the list of offensive words is based on the [List of Dirty, Naughty, Obscene, and Otherwise Bad Words](https://github.com/LDNOOBW/List-of-Dirty-Naughty-Obscene-and-Otherwise-Bad-Words), used under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), with words left out and added.
