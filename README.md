# GTA Shortcuts

A note with the buttons of all your GTA VI mods. **Hold L1**, and while the weapon wheel is open it stands on the left of the
screen, between the bars at the top and the ones at the bottom.

One ELF for a jailbroken PS5. It needs no other mod, no menu and no computer. GTA VI 01.002.001 and 01.003.001.

Tested on a PS5 with GTA VI 01.003.001 (PPSA38500, firmware 14.42), together with Leonida Enhanced, VIModLoader, GTA Replay,
Malice Menu and [GTA Sliders](https://github.com/BrianJr03/gta-sliders). Not yet tested by itself, on 01.002.001 or on other firmware. Make a manual save before you try it.

![The note, drawn on a computer](preview.png)

**[Download GTA Shortcuts](https://github.com/BrianJr03/gta-shortcuts/releases/latest)** (newest confirmed
version, see [all releases](https://github.com/BrianJr03/gta-shortcuts/releases))

## Use

1. Send `GTA Shortcuts.elf` with your payload manager, before or after you start the game and your other mods. It waits.
2. Load your save and play. When it says "Ready", hold L1.

"Ready" comes once no other mod has changed the game for 20 seconds, or 45 when Malice Menu is on your console. So it goes in
last, whatever the order you start things in.

It stays until the PS5 restarts, also when you close the game and open it again. To start it by itself, add it to your payload
manager's autoload. It is made to work beside other mods and menus: what they put in the game is still called.

A game that hides its code (firmware 14.40 and later, official copies) needs kstuff.

## Your own list

The first start makes `/data/mod-shortcuts/shortcuts.txt`. Edit it on the PS5 or over FTP. The note follows a few seconds
after you save, also while the game runs.

    Kerosene = R1 + D-pad left
      only with = kerosene

    My mod = L3 + Triangle
      Fly = R1 + Cross

`only with` shows a mod only when it is there: the start of a file or folder name in VIModLoader's `/data/GTAVI-MODS`, or a
whole path. The list already knows Kerosene, SuperGTA, VI Emotes, Homestead, Leonida, GTA Replay (Mission Replay), Malice and
OpenLeonidaMenu, with the buttons they come with. At the top of the file you can
set which buttons show the note, how high it stands, and its size.

### Buttons you changed in a mod

New in 1.4, not yet confirmed on a PS5. When you pick other buttons in one of these mods, the note shows them by itself a few
seconds after the mod has saved them:

| On the list | What it reads |
|---|---|
| GTA Replay (or Mission Replay), OpenLeonidaMenu | the buttons that open the menu |
| Kerosene | the buttons that open the menu |
| SuperGTA | the menu and the seven actions on the list |
| VI Emotes | the button of the wheel |

They count above what your list says, as long as the row has its name from the first list. Your file isn't changed. Give a row
another name to keep your own text. Leonida and Malice have fixed buttons, and Homestead's are not read: change that one in the
list if you use others. If a mod's menu opens with L1 and another button, the note goes away when you press that one.

### Web pages of your mods

New in 1.5, not yet confirmed on a PS5. Below the mods, the note shows the address of your PS5 and the port of each web page
that is running, so you can open it on a phone or computer in the same network, such as `http://192.168.1.20:9897`:

| Mod | Port |
|---|---|
| GTA Sliders | 9897 |
| GTA Replay | 9896 |
| ViceTuner | 6160, or the `web_port` in its `config.txt` |

A mod comes and goes about ten seconds after you start or stop it. The page of VIModLoader isn't there, because it only opens
in the browser of the PS5 itself. The line `ports = off` in your list leaves the whole part out.

## The menu of [GTA Sliders](https://github.com/BrianJr03/gta-sliders)

New in 1.2, and confirmed on a PS5. When GTA Sliders runs and "Menu in the game" is on, on its web page, **R1 and then D-pad
down** opens a menu with its presets and sliders. The same buttons or Circle close it. L2 and R2 move a slider while you hold them, Square puts it back
to 0%. The game doesn't get the D-pad, L1, R1, L2, R2 and the four buttons on the right while it is open, but other mods still
do, so don't open two menus at once. With GTA Sliders 6 the Preset row also has the presets you saved, and
"Save as new preset" saves the sliders as "My preset 1" and so on; name them on the web page. Without GTA Sliders, or with the
switch off, nothing changes. The menu itself changes
nothing in the game: it asks GTA Sliders, on port 9897 of the same PS5.

The note shows GTA Sliders only while that menu can be opened. It comes and goes about a second after you switch it on or off,
or start or stop GTA Sliders. A list of your own without it gets it on the note too, but your file isn't changed. To leave it
out, put the line `# /data/body-sliders/menu-on` in your list.

## When it doesn't show

`/data/mod-shortcuts/loader.log` says what happened. If a tap on L1 comes with R1, R3 or D-pad left already held, the note
stays away on purpose: those belong to other shortcuts.

If another mod goes in after it, the note stays away until that one has been in for as long as above, and then comes back.
That works once each time you open the game.

## How it works

It changes two addresses in the game's data, for drawing and the controller, and calls what was there before. It leaves the
one for scripts alone, as other mods want to know who is there. It only reads the buttons and draws, and never while another
mod draws. Only while the menu of GTA Sliders is open does it hide buttons from the game. It calls no script
functions, and doesn't touch your saves. Its code is in memory that the console counts as the payload's, not the game's.

If the game's code can be read, one call in it is changed for a moment to get in, as OpenLeonidaMenu does. Otherwise, or when
that doesn't work, kstuff does it.

## Versions

- **1.5.0**: shows the ports of the web pages of GTA Sliders, GTA Replay and ViceTuner. Not yet confirmed on a PS5.
- **1.4.0**: shows the buttons you set in GTA Replay, Kerosene, SuperGTA, VI Emotes and OpenLeonidaMenu. Not yet confirmed on a
  PS5.
- **1.3.0**: your own presets of GTA Sliders 6 in its menu. Confirmed on a PS5.
- **1.2.2**: the note follows GTA Sliders live. Before, the entry stayed when GTA Sliders was stopped.
- **1.2.1**: Body Sliders is now called GTA Sliders.
- **1.2.0**: the menu of GTA Sliders. A first list that you never changed gets a line for it.
- **1.1.1**: the new name. It was called Mod Shortcuts, and its folder on the PS5 still is, so that your list stays.
  A first list that you never changed gets the new names.
- **1.1.0**: made to be safe beside other mods. 1.0.0 had a place in the scripts, which makes Malice Menu and Mission Replay
  refuse to go in, and it could go in while another mod was still busy. Don't use 1.0.0 beside them.
- **1.0.0**: the first one.

## Build

clang 18, lld, Python 3 and [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) 0.50 with the `crt` folder from its
commit `ca939c8` (needed for firmware 14.23 and later).

    make PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
    make test

## Credits

Most of the loader, the addresses and the drawing code are from
[OpenLeonidaMenu](https://github.com/jamesst20/OpenLeonidaMenu) by James St-Pierre
([MIT](LICENSE-OpenLeonidaMenu)). The rest is [GPL-3.0 or later](LICENSE). Not connected to Rockstar Games or Sony.
