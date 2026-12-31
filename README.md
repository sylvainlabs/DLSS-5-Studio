# DLSS 5 Studio

DLSS 5 Studio takes the picture of your game while it runs, redraws it on the graphics card and puts the result on top. The game doesn't know about it, and you keep your controller in your hands.

![Home page of DLSS 5 Studio](docs/images/studio/home.jpg)

**[Download](https://github.com/sylvainlabs/DLSS-5-Studio/releases)** · [Report a problem](https://github.com/sylvainlabs/DLSS-5-Studio/issues) · [Support on Tipeee](https://fr.tipeee.com/sylvainlabs/)

It isn't only for PC games. You can give it a video file, a capture card, or just one window of your desktop.

## The picture

What changes most is the light and the skin. That part is called neural rendering, and it goes from barely visible to way too much, so start low. There's also upscaling, noise reduction, HDR, and frame generation if your game sits at 30 and you'd like 60 or more. There's a handle you can drag across the screen to see before and after, because after ten minutes you forget what the game looked like.

Too many settings? AI mode takes the scene you have on screen, tries a bunch of settings on it, throws out the ones that look the same and shows you what's left. You click the one you like and that's it. It can also start from a preset you already have, or make two of them, one for bright scenes and one for dark ones. If you'd rather do it by hand, there's a simple panel with three sliders and a pro one with everything in it.

## How the AI works

There are two parts, and they do different jobs.

**DLSS 5 is the AI that draws.** It only gets the picture of your game and paints it again on your graphics card, it has no idea what game it is. So it guesses. Sometimes a face changes a bit, or small text looks weird. Radeon cards use another version of the model.

**AI mode doesn't draw anything, it looks for good settings.** It isn't a neural network: it tries things and measures them.

1. You stop somewhere in your game and let go of the controller.
2. It takes a picture without any effect, then one for each setting it tries. More detail and the colours are still ok? It keeps the setting. If not it goes back.
3. After that it looks at your FPS, and when it's too heavy for your card it tries a smaller size.
4. You get a few looks and you click on the one you like.

If something big moved in the picture you'll have to do it again. Your old settings are saved first. Nothing leaves your PC, unless you plug your own AI assistant in the pro mode and ask it for ideas, then it gets the test pictures.

## Adaptive light

DLSS 5 brightens a lot. In a dark cellar your blacks turn grey and you don't want that.

The app looks at how bright your game is before the effect, from 0 to 100 %. Over 33 % it does nothing. Under that it calms the shadows down, and at 13 % it goes all the way. It takes a few seconds, so a flash won't mess up the picture. A lamp or a face in the light stays like it was, only the dark parts change. Your settings don't move.

It's on when you install the app. There are three sliders:

- **Shadow protection:** how strong it is, 70 % at first.
- **Brightness limit:** what counts as dark.
- **Transition time:** how fast it follows.

You can also give it two presets, one for bright scenes and one for dark ones, and it goes from one to the other by itself. It needs a window or screen capture to work.

## Stutters

The pro mode has a Smoothness tab. It says live whether it stutters, how often per minute and what causes it: the game, the graphics card being full, the screen or another program. After that the app tries one correction at a time, measures for 20 seconds and only keeps it if it's better. A game that loads its map will still have a small hitch, I can't change that.

Most of the time it's best to hold the game at 30 or 60 FPS. When the game doesn't have the option, you can do it in the frame generation tab. That goes through RivaTuner if it's open. Otherwise the app has its own limiter, which loads a small file into the game: never use it on an online game, an anti-cheat can ban you for it. If it finds one, it won't start.

## Your console or another PC

No capture card? Go through your network. On a PS5, turn on Remote Play and pair with the 8-digit code. On Xbox, open Microsoft's page and type the code the app shows you. For another PC, put Sunshine on it. A network cable helps a lot. Sony and Microsoft never planned for this, so it could break one day, and it's still experimental.

You type your password on Sony's or Microsoft's page, never in the app. The app only keeps what it needs to sign back in, encrypted for your Windows account, in `%LOCALAPPDATA%\DLSS 5 Studio`. That's outside the portable folder, so you can copy the folder or hand it to someone without giving away your account. Signing out wipes it from the PC. If malware is already running on your account though, no encryption will save you.

## In the app

When you pick a window you get a small preview, so you know what you're about to capture, and the HDR box ticks itself if the window needs it. Recording is one button in the player. The app has six themes, and three of them look like a console menu. It's translated into 12 languages, so tell me if yours reads badly.

## What you need

You need Windows 11 and an RTX card, 20 series or newer, with a driver that isn't two years old. It should work on Radeon RX 7000 and 9000 too, but I haven't tested that, so take it as experimental. Be careful with 4K: two layers plus frame generation will bring even a big card down. Frame generation also depends on your card, and the app only lists what yours can do.

## Install

1. Download the ZIP for your card, NVIDIA or AMD, from the [releases page](https://github.com/sylvainlabs/DLSS-5-Studio/releases).
2. Extract it to a new folder.
3. Run `DLSS 5 Studio.exe`.

There is no installer. Your settings stay in the folder, in `runtime_local`. To update, extract the new version next to it and copy your `runtime_local/user-data-2.0.0` into it.

## Before you play

If the game is in exclusive fullscreen, nothing can be drawn over it. Switch it to borderless. If you started the game as administrator, start the app the same way or it won't see it. Don't use it with an online game that has an anti-cheat before checking what they allow. And generated frames add a bit of lag, so leave them off when you play something competitive.

## Build it

C++20, Qt 6.8, Direct3D 12 and CMake. Start with [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md). The NVIDIA, AMD and Intel components are not in this repository.

## Licence

[GPL-3.0](LICENSE), with the extra permissions in [NOTICE.md](NOTICE.md). The PlayStation streaming app also falls under AGPL-3.0. The rest is listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Independent project, not made or approved by NVIDIA, Sony, Microsoft or Nintendo. DLSS and GeForce RTX are NVIDIA trademarks.

## Support

The app is free and stays free. If you want to help, there is a [Tipeee page](https://fr.tipeee.com/sylvainlabs/).

## Thanks

DLSS 5 Studio is built on [Veyra](https://github.com/Likely7/Veyra-NRVideo) by Likely7. Two frame pacing fixes come from [PushFPS](https://github.com/DosukaSOL/PushFPS). Thank you to both, and to the authors of every open source project used here.
