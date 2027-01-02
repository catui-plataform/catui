# Privacy policy

CATui has no ads, no telemetry and no automatic crash reports. Your games stay on your computer. So do your settings and saves, unless you use an account, which keeps them for your other devices.

Some features need the internet. This page explains what each one sends, who receives it and when.

## CATui features

### Parties

| | |
|---|---|
| **When** | Only while you are in a party |
| **What is sent** | Your profile name, cat or picture, experience and status; what you are playing; your messages; and, in a shared game, button presses and the state of the game |
| **Who receives it** | The CATui server, which passes it to the other members of the party |
| **What is kept** | Only that the party is open and what it is playing, until ten minutes after the last member leaves. While someone without an account is in it, its code is also on the list used to [count who is online](#how-many-people-are-online) |

### The grid

| | |
|---|---|
| **When** | While the party is in the grid mode, you have a game open and someone else is looking at the grid |
| **What is sent** | The picture of your game, without its sound. Not if you turned off "show the game" or your status is hidden |
| **Who receives it** | The other members of the party, directly. When a direct connection isn't possible, the CATui server passes them a photo about three times per second |
| **What is kept** | Nothing |

### Direct connections

| | |
|---|---|
| **When** | When a party game starts, or a game is opened in the grid |
| **What is sent** | Your IP address, so that the computers can connect directly to each other |
| **Who receives it** | The other members of the party, through the CATui server. Cloudflare (`stun.cloudflare.com`) is also contacted to find out your public address |

### Accounts and friends

| | |
|---|---|
| **When** | Only if you use an account |
| **What is sent** | Your account name, a proof derived from your password (never the password itself), your card (name, cat or picture, and experience), your profile page (its cover, phrase, colour and tiles, with the names and pictures of what you put on it), your friends, your messages and what you are playing |
| **Who receives it** | The CATui server. Your friends receive your card and, when they open it, your profile page |
| **What is kept** | Everything except your messages and what you are playing, for as long as the account exists. While you are connected, the internal number of your account is also on the list used to [count who is online](#how-many-people-are-online) |

### Your settings and your home, on all of your devices

| | |
|---|---|
| **When** | Only if you use an account, when you change something |
| **What is sent** | Your settings, including your iiDB key; your wallpaper; your home and profile page as you arranged them, with the names of the games on them; how long and when you last played each console game, on each device, with a random number for the device. An image from iiDB or LaunchBox is sent only as its address. Your own images are sent as small copies, without the name of the file. A GIF or a video of yours used as wallpaper is sent as a small copy without sound, of up to 20 seconds |
| **Who receives it** | Only the CATui server, which gives it to the devices where you sign in to your account. Your friends never receive it |
| **What is kept** | The last version, until you change it or delete the account |

Your games and folders are never sent. Another device downloads the images from iiDB and LaunchBox itself.

### How many people are online

The developer of CATui can see **how many people are online in total**. The count is only a number: it does not show who is online or what they are playing.

| | |
|---|---|
| **Who is counted** | Whoever is connected to the CATui server: with an account, while CATui is open, even if your status is hidden; without an account, only while in a party |
| **What is sent** | Nothing more than what is described above. CATui sends nothing just for this count |
| **Who sees it** | Only the developer of CATui, as two totals: people with an account and guests in a party. They can also see how many accounts exist |
| **What is kept** | A list of the accounts and parties connected at the moment, on the CATui server. You leave it when you disconnect. If the connection drops without warning, you may stay on it until a later count. There is no history of when you were online |

If you use CATui without an account and outside of a party, you are not counted.

### Cloud saves

| | |
|---|---|
| **When** | Only with an account. CATui checks them when it opens, before a game opens and after it closes. It is on by default: a notification tells you the first time a save is sent. You can turn it off in Settings > Saves, or for one game in its edit menu |
| **What is sent** | The save files of your console games, with the file name or the serial number of the game, when each one was saved and the system of the device (Android, Linux or Windows). Never the games. Quick saves and the saves of PC games are not sent |
| **Who receives it** | The CATui server. Only your account can download them |
| **What is kept** | The last version of each save and the one before it, up to 250 MB, until you delete your account. Turning it off sends nothing more, but doesn't delete what was sent |

### RetroAchievements

| | |
|---|---|
| **When** | Only after you connect your RetroAchievements account, in Settings > System > Integrations |
| **What is sent** | Your user name and, once, your password, which gives CATui a token to use from then on. The identification (a hash) of the game you open, what you earn in it, your scores in its leaderboards and, while you play, where you are in the game. Also the version of CATui, of the core and of your system. For the games in your library, only which consoles they are of |
| **Who receives it** | RetroAchievements (`retroachievements.org`), which shows it on your profile there. See its [terms](https://retroachievements.org/terms). Nothing of this goes through the CATui server, except for which notifications you want, which are part of [your settings](#your-settings-and-your-home-on-all-of-your-devices) |
| **What is kept** | On your computer: your user name, the token, a copy of the lists and pictures, and what you earned without a connection, until it can be sent. Never the password. If you open a PlayStation 2 game, the PCSX2 of CATui also gets the name and the token, and talks to RetroAchievements by itself. Disconnecting deletes the name, the token and your progress from all of it |

### The store

| | |
|---|---|
| **When** | When you open the store, or a page that needs something from it |
| **What is sent** | No personal information |
| **Who receives it** | GitHub and the projects whose files you download |

### Updates

| | |
|---|---|
| **When** | Shortly after CATui opens and then every 2 minutes, except during a game, to look for a new version. You can turn it off in Settings > System > Updates. A new version is downloaded only when you choose to |
| **What is sent** | No personal information |
| **Who receives it** | GitHub |

## Optional integrations

These are off until you turn them on.

### Signing in with Discord

| | |
|---|---|
| **When** | Only if you choose to sign in with Discord |
| **What is sent** | Confirmation of your identity. The CATui server reads your Discord ID and name |
| **Who receives it** | Discord and the CATui server |
| **What is kept** | Your Discord ID |

### Discord activity

| | |
|---|---|
| **When** | While Discord is open, or installed on a phone. It is on by default: the first-time setup asks, and nothing is sent before you answer. You can turn it off in Settings > System > Integrations > Discord |
| **What is sent** | That you are using CATui, the name of the game, its console, the address of its picture, when you started and, in a party, how many players are in it (never who they are or the party code) |
| **Who receives it** | The Discord app on your computer or phone |

### Game media

| Service | When | What is sent |
|---|---|---|
| [iiDB](https://iidb.iisu.network) | Only after you enter your key | The name, console and CRC32 of each game in your library or seen in the file manager, and your key |
| [LaunchBox Games Database](https://gamesdb.launchbox-app.com) | Only after you turn it on | The name and console of the same games |

### Steam

| | |
|---|---|
| **When** | Only after you turn it on in Settings > System > Integrations > Steam |
| **What is sent** | Nothing. CATui reads Steam's files on your computer: the installed games and their covers. When you ask to uninstall a game, CATui opens Steam, which does it. Games that need Steam are opened by it, so it knows you are playing, as always |

Once in your library, these games are like any other: their names are sent to the services of game media that you turned on, and to Discord while you play.

## IP addresses

As with any internet connection, each of these services can see your IP address.

The CATui server runs on Cloudflare and uses IP addresses to limit repeated attempts. For accounts, it keeps a marker for networks that entered a wrong password or that you signed in from. The marker does not reveal the address.

## Third-party policies

- [Cloudflare](https://www.cloudflare.com/privacypolicy/)
- [Discord](https://discord.com/privacy)
- [GitHub](https://docs.github.com/site-policy/privacy-policies/github-privacy-statement)

Emulators installed through CATui belong to other projects and follow their own policies.

## Deleting your account

Go to Settings > System > Delete account. This deletes the account and everything the server keeps about it.

## Contact

For questions, open an [issue](https://github.com/catui-plataform/catui/issues). Issues are public, so do not include private information.
