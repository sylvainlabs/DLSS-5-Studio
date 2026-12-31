# Play in DLSS 5 Studio

The extension sends the direct HTTP or HTTPS address of the HTML5 video you are watching to DLSS 5 Studio. It also works on a tab that shows a media address directly. Pages behind a login, DRM, blob addresses and streams that only exist inside the browser have to be played in the browser.

1. Open the extensions page in Chrome or Edge and turn on developer mode.
2. Choose "Load unpacked" and pick this folder.
3. Open the media address, click the extension button, then click the button that opens the address in DLSS 5 Studio.

While DLSS 5 Studio is running, the extension sends the address through `127.0.0.1:18765`. To start the app from the extension when it is closed, run `install-protocol.cmd` in this folder once: it registers `studio://play`. You can also paste an HTTP, HTTPS or RTSP address in the app itself, with "Open media URL".
