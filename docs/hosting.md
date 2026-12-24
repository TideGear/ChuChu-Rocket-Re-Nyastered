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
| `--quiet` | writes no log lines | off |
| `--run-seconds N` | stops by itself | runs until stopped |

Up to three people can play on one device, so a device is not the same as a player.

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
    ExecStart=/opt/ccr/ccr-server --name "Friday rockets"
    Restart=on-failure
    DynamicUser=yes
    ProtectSystem=strict
    ProtectHome=yes
    NoNewPrivileges=yes

    [Install]
    WantedBy=multi-user.target

Then run `sudo systemctl enable --now ccr-server`. Read its log with `journalctl -u ccr-server`.

## Good to know

- **Versions:** everyone needs a matching version of the game and the server. If they differ, the game says so.
- **Game Boy Advance rules:** a room that uses GBA rules or stages is only for players who have the GBA game's files. The room says so.
- **Passwords:** the password itself is never sent, only a proof that the player knows it. Matches are not encrypted.
- **Addresses:** moves also go directly between players to keep the delay short, so the players in a room can see each other's internet addresses. Play with people you trust, or set a password.
- **Dropping out:** a computer takes over for a player whose line fails. They can come back with **Back to the game**.
