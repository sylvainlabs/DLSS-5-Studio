<p align="center">
  <img src="docs/images/studio/hero.jpg" alt="DLSS 5 Studio: your game keeps running, DLSS 5 redraws the picture while you play" width="100%">
</p>

<h3 align="center">
  <a href="https://github.com/sylvainlabs/DLSS-5-Studio/releases/latest">Download</a> &nbsp;·&nbsp;
  <a href="#new-compared-with-veyra">What's new</a> &nbsp;·&nbsp;
  <a href="#install">Install</a> &nbsp;·&nbsp;
  <a href="https://github.com/sylvainlabs/DLSS-5-Studio/issues">Report a problem</a> &nbsp;·&nbsp;
  <a href="https://fr.tipeee.com/sylvainlabs/">Tipeee</a>
</h3>

DLSS 5 Studio takes the picture of your game while it runs, redraws it on the graphics card and puts the result on top. The game doesn't know about it, and you keep your controller in your hands. It also takes a video file, a capture card, a console or just one window of your desktop.

<p align="center">
  <img src="docs/images/studio/before-after.jpg" alt="The same frame of a game without and with DLSS 5 Studio" width="100%">
  <br><sub>Same frame, three NR layers. Resident Evil Requiem, © Capcom.</sub>
</p>

What changes most is the light and the skin. It goes from barely visible to way too much, so start low.

## New compared with Veyra

DLSS 5 Studio starts from [Veyra](https://github.com/Likely7/Veyra-NRVideo) 2.2.7. Here is what was added.

<table>
  <tr>
    <td width="50%" valign="top"><img src="docs/images/studio/window-preview.jpg" alt="Preview of the chosen window"><br><b>Window preview</b><br>You see the window before you capture it. If it needs HDR, the box ticks itself.</td>
    <td width="50%" valign="top"><img src="docs/images/studio/game-mode.jpg" alt="Game mode with the keys to leave it"><br><b>Game mode</b><br>The new picture covers the game and you keep playing with your controller or keyboard. The mouse works too when the picture has the size of the game window. The keys to get out show up for three seconds.</td>
  </tr>
  <tr>
    <td valign="top"><img src="docs/images/studio/borderless.jpg" alt="Borderless window option"><br><b>Borderless window</b><br>It takes the title bar and borders off the game for you, and puts them back when you stop.</td>
    <td valign="top"><img src="docs/images/studio/simple-mode.jpg" alt="Quick adjustments of the simple mode"><br><b>Simple mode</b><br>A style, three sliders and an eco switch. The pro mode still has everything in it.</td>
  </tr>
  <tr>
    <td valign="top"><img src="docs/images/studio/input-lag.jpg" alt="Added lag, green, yellow or red"><br><b>Lag on screen</b><br>The lag the app adds is written next to the gauges, live. Green is fine, yellow you may feel, red is too much.</td>
    <td valign="top"><img src="docs/images/studio/fps-limit.jpg" alt="Limit the FPS of the game"><br><b>FPS limit for the game</b><br>Hold a game at 30 or 60 even when it has no option for it. Not for online games, see <a href="#before-you-play">Before you play</a>.</td>
  </tr>
</table>

### Six themes

<img src="docs/images/studio/themes.jpg" alt="The six themes of DLSS 5 Studio" width="100%">

Three of them look like a console menu. You can change at any time in the settings.

### All of it in one table

| | Veyra 2.2.7 | DLSS 5 Studio |
|---|:---:|:---:|
| DLSS 5, upscaling, HDR, frame generation | Yes | Yes |
| Video files, capture cards, PS5, Xbox and PC streaming | Yes | Yes |
| Window or screen capture | Yes | Yes, with a **preview** and **HDR detection** |
| Automatic setup | Frame generation | Frame generation and **the look of the picture** |
| Themes | 3 | **6**, with console style home pages |
| Game mode, played through the app | | **New** |
| Borderless window | | **New** |
| Adaptive light for dark scenes | | **New** |
| One preset for bright scenes, one for dark ones | | **New** |
| Simple mode | | **New** |
| Eco mode | | **New** |
| Live stutter report, with a test that recommends settings | | **New** |
| FPS limit for the game | | **New** |
| Added lag, live and in colour | | **New** |

There are fixes too, mostly for frame pacing and HDR colours in window capture.

## How the AI works

There are two parts, and they do different jobs.

**DLSS 5 is the AI that draws.** It only gets the picture of your game and paints it again on your graphics card, it has no idea what game it is. So it guesses. Sometimes a face changes a bit, or small text looks weird. Radeon cards use another version of the model.

**AI mode doesn't draw anything, it looks for good settings.** It isn't a neural network: it tries things and measures them.

<img src="docs/images/studio/ai-mode.jpg" alt="AI mode: tick a look, it tests settings, scores them, you pick" width="100%">

<details>
<summary><b>The steps, one by one</b></summary>

1. You stop somewhere in your game and let go of the controller.
2. It takes a picture without any effect, then one for each setting it tries. More detail and the colours are still ok? It keeps the setting. If not it goes back.
3. After that it looks at your FPS, and when it's too heavy for your card it tries a smaller size.
4. You get a few looks and you click on the one you like.

If something big moved in the picture you'll have to do it again. Your old settings are saved first.

</details>

Nothing leaves your PC, unless you plug your own AI assistant in the pro mode and ask it for ideas, then it gets the test pictures.

## Adaptive light

DLSS 5 brightens a lot. In a dark cellar your blacks turn grey and you don't want that. The app looks at how bright your game is before the effect, and calms the shadows down when the scene is dark.

<img src="docs/images/studio/adaptive-light.jpg" alt="Adaptive light: full protection under 13 % brightness, none over 33 %" width="100%">

A lamp or a face in the light stays like it was, only the dark parts change. It takes a few seconds, so a flash won't mess up the picture. Your settings don't move.

<details>
<summary><b>The three sliders and the two presets</b></summary>

- **Shadow protection:** how strong it is, 70 % at first.
- **Brightness limit:** what counts as dark.
- **Transition time:** how fast it follows.

You can also give it two presets, one for bright scenes and one for dark ones, and it goes from one to the other by itself. It needs a window or screen capture to work.

</details>

## Stutters

The pro mode has a Smoothness tab. It says live whether it stutters, how often per minute and what causes it: the game, the graphics card being full, the screen or another program. Press **Start test** and keep playing: the app tries one setting at a time for about 20 seconds, puts everything back, then shows what helped. Nothing changes until you press **Apply**. For steady motion, limit the game itself (RivaTuner or the built-in limiter) and leave the capture limit on **Follow**. A game that loads its map will still have a small hitch, I can't change that.

## Your console or another PC

No capture card? Go through your network. A cable helps a lot.

| | What you do |
|---|---|
| **PS5** | Turn on Remote Play and pair with the 8-digit code |
| **Xbox** | Open Microsoft's page and type the code the app shows you |
| **Another PC** | Put Sunshine on it |

<details>
<summary><b>Where your sign-in is kept</b></summary>

You type your password on Sony's or Microsoft's page, never in the app. The app only keeps what it needs to sign back in, encrypted for your Windows account, in `%LOCALAPPDATA%\DLSS 5 Studio`. That's outside the portable folder, so you can copy the folder or hand it to someone without giving away your account. Signing out wipes it from the PC. If malware is already running on your account though, no encryption will save you.

Sony and Microsoft never planned for this, so it could break one day.

</details>

## Install

| Your card | What it takes | File |
|---|---|---|
| **NVIDIA** | RTX 20 series or newer, recent driver | [NVIDIA ZIP](https://github.com/sylvainlabs/DLSS-5-Studio/releases/latest) |
| **AMD** | Radeon RX 7000 or 9000, recent driver | [AMD ZIP](https://github.com/sylvainlabs/DLSS-5-Studio/releases/latest) |

1. Download the ZIP for your card. You need Windows 11.
2. Extract it to a new folder.
3. Run `DLSS 5 Studio.exe`.

There is no installer. Be careful with 4K: two layers plus frame generation will bring even a big card down.

<details>
<summary><b>Updating</b></summary>

From 1.0.1 on, the app updates itself: when a new version is out, click **Update now** in the message at the top. Your settings and presets stay. From 1.0.0, close the app and extract the new ZIP over your folder, one last time.

</details>

## Before you play

> [!WARNING]
> Don't use it with an online game that has an anti-cheat before checking what they allow. The FPS limiter built in the app loads a small file into the game: never use it online, an anti-cheat can ban you for it. If it finds one, it won't start. With RivaTuner open, the app uses that instead.

- If the game is in exclusive fullscreen, nothing can be drawn over it. Switch it to borderless.
- If you started the game as administrator, start the app the same way or it won't see it.
- Generated frames add a bit of lag, so leave them off when you play something competitive.

## Build it

C++20, Qt 6.8, Direct3D 12 and CMake. Start with [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md). The NVIDIA, AMD and Intel components are not in this repository.

## Support

The app is free and stays free. If you want to help, there is a [Tipeee page](https://fr.tipeee.com/sylvainlabs/). It's translated into 12 languages, so tell me if yours reads badly.

## Thanks

DLSS 5 Studio is built on [Veyra](https://github.com/Likely7/Veyra-NRVideo) by Likely7. Two frame pacing fixes come from [PushFPS](https://github.com/DosukaSOL/PushFPS). Thank you to both, and to the authors of every open source project used here.

## Licence

[GPL-3.0](LICENSE), with the extra permissions in [NOTICE.md](NOTICE.md). The PlayStation streaming app also falls under AGPL-3.0. The rest is listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Independent project, not made or approved by NVIDIA, Sony, Microsoft, Nintendo or Capcom. DLSS and GeForce RTX are NVIDIA trademarks. The game pictures on this page belong to Capcom and only show what the app does.
