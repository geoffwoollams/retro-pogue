<p align="center"><img src=".github/retro-pogue.svg" width="128" alt=""></p>

<h1 align="center">retro-pogue</h1>

<p align="center"><i>Games of older consoles for Pogue.</i></p>

Runs games for the NES, SNES, Nintendo 64, Game Boy, Game Boy Color, Game Boy Advance, Mega Drive and Master System for
[Pogue](https://github.com/geoffwoollams/pogue). It has no menus, launcher or settings window: the game opens in a window of its own, with its
own name, and the program ends when the game does.

It is one program for 64-bit Linux (glibc 2.35 or later), on x86-64. It needs OpenGL 3.3, and Vulkan 1.1 for
Nintendo 64 games, both in software if need be. It needs no BIOS, except for games of the Famicom Disk System.
A few games can't be played, as their cartridges have a chip with a program of its own that isn't here: those with DSP-3, ST011 or ST018 on
the SNES, and with SVP on the Mega Drive.

## Using it

```
retro-pogue launch "My Game.sfc" --set screen=scanlines
```

It plays `.nes`, `.fds`, `.sfc`, `.smc`, `.z64`, `.n64`, `.v64`, `.gb`, `.gbc`, `.gba`, `.md`, `.gen`, `.bin` and `.sms` files, and a `.zip` or
`.7z` with one game in it. The other commands and options, the buttons and the keys are in
[Using it without Pogue](https://github.com/geoffwoollams/retro-pogue/wiki/Using-it-without-Pogue), and all the settings in
[Settings](https://github.com/geoffwoollams/retro-pogue/wiki/Settings).

The menu (save and load state, play together, volume, screenshot, quit) opens with View+B on a controller or Shift+Esc. F11 or Alt+Enter goes
in and out of full screen.

Games play together between computers, on a local network or over a VPN such as Tailscale. Handheld games have their link cable, for up to
four players: start the game on each computer and choose its link mode. For the other consoles, start the same game on each computer and
choose Play Together in the menu; each player then has a controller of the same console. All need the same version of retro-pogue, and a
firewall has to let UDP ports 47720 to 47735 through. More is in
[Playing together](https://github.com/geoffwoollams/retro-pogue/wiki/Playing-together).

Saves, states and `log.txt` live in `~/.local/share/pogue/runnerdata/retro-pogue/`. Nothing is ever written beside a game. When something goes wrong, see
[Troubleshooting](https://github.com/geoffwoollams/retro-pogue/wiki/Troubleshooting).

## Thanks

retro-pogue is built around the work of others: [mGBA](https://mgba.io) plays the games of the three Game Boys,
[MesenCE](https://github.com/nesdev-org/MesenCE) those of the NES, SNES and Master System, and [ares](https://ares-emu.net) those of the
Mega Drive and Nintendo 64, with [paraLLEl-RDP](https://github.com/Themaister/parallel-rdp) for the latter's pictures. The models of some
chips in SNES cartridges are from [bsnes](https://github.com/bsnes-emu/bsnes).

## Licences

retro-pogue's own work is under the GNU General Public License 3.0 or later ([LICENSE](LICENSE)). MesenCE and
bsnes, and so the program as a whole, are under version 3 or later too. A release has the licences of everything in it in `THIRD-PARTY`, and all the source beside it.

One term is added under section 7(b) of the GPL 3: the attribution **"Based on retro-pogue by Geoff Woollams,
https://github.com/geoffwoollams/retro-pogue"** must be kept in every copy, modified version and work based on it. [NOTICE](NOTICE)
says where. It is for retro-pogue's own work, not that of the others.

The source of all it is made from is in `upstream/`, as its authors have it but without parts that aren't needed, each under its own
licence. Our changes to it are in `patches/`.

There are no games and no BIOS in this repository or its releases. Nintendo 64, SNES, NES and Game Boy are trademarks of
Nintendo, and Mega Drive and Master System of Sega, which have no part in this project.
