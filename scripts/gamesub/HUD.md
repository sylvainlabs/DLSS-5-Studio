# GameSub subtitle and HUD display package

This package draws radio, podcast, NPC and police-band subtitles and the passive HUD with Qt Quick/QML. It is installed in `GameSub/ui/`. The player only keeps the transparent window, the picture geometry and the `VideoHudHost.qml` entry point; the package uses the Qt runtime that ships with the player. The backend source `GameSub/app/gamesub/` can be added when packaging.

It needs a DLSS 5 Studio build that contains the HUD entry point. Line-by-line song lyrics also need the `gameSubMusic` snapshot bridge in the host. The package contains no recognition runtime, no fingerprints and no subtitle database.

## Install and update

Quit the player completely, then put `GameSub/ui/` from the ZIP in the DLSS 5 Studio folder. To update, rename the old `ui` folder first, so you can go back, and copy the new one. Open the player again and turn GameSub on. Turning GameSub off unloads the display; moving `ui` away disables the extra display and does not affect playback.

Backend updates go in `GameSub/app/`, resource updates in `resources.json` or its databases. A display update only replaces `ui`. QML and Python changes need a restart of the player: reloading the resource list does not reload code.

## Build the package

See `package_hud.py --help`. The HUD interface version and its fields are defined by the QML files in this folder and by the tests in `scripts/gamesub/tests`.
