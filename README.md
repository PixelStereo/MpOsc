<p align="center"><img src="assets/MpOsc.png" alt="MpOsc" width="112"></p>

<h1 align="center">MpOsc</h1>

<p align="center"><strong>Your body is the controller.</strong><br>
Play visuals, sound and lights with your face, hands and body: MpOsc turns what a camera sees into live OSC.<br>
No suit, no sensors, no cloud: tracking runs on your machine.</p>

## Download

<!-- release-downloads:start -->
**LATEST VERSION · [v0.4.5](https://github.com/PixelStereo/MpOsc/releases/tag/v0.4.5)**

[![macOS Apple Silicon](https://img.shields.io/badge/macOS-Apple_Silicon-6b7787?style=for-the-badge&logo=apple&logoColor=white&labelColor=1a1c20)](https://github.com/PixelStereo/MpOsc/releases/download/v0.4.5/MpOsc-macos-arm64-v0.4.5.zip)&nbsp;&nbsp;[![Windows Installer](https://img.shields.io/badge/Windows-Installer-2b6fb6?style=for-the-badge&logo=windows&logoColor=white&labelColor=1a1c20)](https://github.com/PixelStereo/MpOsc/releases/download/v0.4.5/MpOsc-windows-x64-v0.4.5-Setup.exe)
<!-- release-downloads:end -->

## Move. It sends.

- **🎥 Any picture in.** A camera, a video file, NDI, OMT, Syphon (macOS) or Spout (Windows). The preview shows the source resolution and the measured input frame rate.
- **🖐 Pick what matters.** Track face, hands and body, enable the signals you want, configure your OSC receivers in the Device Manager.
- **🎛 Shape every signal.** Smooth, delay, hold, debounce, envelope… each signal has its own chain of filters, with a bar under every step so you see what it does.
- **💡 Configure OSC receivers.** Press **Cmd+K** (**Ctrl+K** on Windows) for the Device Manager.
- **📺 Show your work.** Publish **MpOsc Landmarks** over NDI, OMT, Syphon (macOS) or Spout (Windows). Adjust video and landmark opacity independently, including landmarks alone on a transparent background.
- **💾 Keep your setup** in a versioned JSON `.mposc` file. Older INI-based `.mposc` files still open and are saved as JSON on the next save. Opening a configuration restores the selected source and resumes a running movie loop at its saved position. If the file moved, choose **Relink…** to locate it.

## First minute

1. Install. On an **Apple Silicon Mac**, unzip and move MpOsc to Applications (not notarized by Apple: you may have to allow it in *System Settings → Privacy & Security*). On **Windows x64**, run the installer.
2. Choose a video source. With NDI, OMT, Syphon or Spout, MpOsc connects to the first sender that delivers a frame; **Choose sender…** switches.
3. Open **Devices…** and configure the host and port of each OSC receiver. Check **Send** on the signals you want. Each enabled signal goes to every configured OSC output.

Hover anything to read what it does, at the bottom right. With body tracking enabled, select a landmark signal such as **x** under **/body → /left → /wrist** to highlight the joint in the preview when it is visible. Its OSC address is `/body/left/wrist/x`. Left and right refer to the tracked person. **Draw** controls whether a landmark with a coordinate signal appears in the preview and video outputs. All axes of a landmark share the same checkbox state, which is saved in the configuration. Signal entries are saved when they are sent, pinned, or have a filter chain. Draw saves only landmarks hidden from the default overlay.


NDI input and output use the NDI runtime, which `build.sh` and the packages put in the application. `build.sh` downloads it from the NDI SDK, which accepts the [NDI SDK License Agreement](https://ndi.video/sdk/); `MPOSC_NDI=0 ./build.sh` builds without it. A build made with CMake alone uses an installed [NDI Runtime](https://ndi.video/tools/), or the one in `NDI_RUNTIME_DIR_V6`.

## Filter any signal

Every signal, whatever its type (a switch, a count, a measure), goes through its own chain of filters before it is sent and shown. Select a signal and choose **Add filter** in the filters panel: invert, average, attack / release, delay, hold, debounce, auto return, envelope… The menu is grouped (Smooth, Time, Trigger, Shape), each filter with a line saying what it does; hover for when to use it, and its description stays on its card. Only the filters that mean something for the signal are offered; the ones over time suit them all. Drag a filter to change the order, fold it to hide its settings. Right-click a family (`/face/*`, `/hands/left/*`, `/hands/right/*`, `/body/*`) to give a filter, or the chain of the selected signal, to all of its signals. A badge `≋ 2` marks the signals that have filters. The filters are those of [pxs-core](https://github.com/PixelStereo/pxs-core), run and edited through [pxs-qt](https://github.com/PixelStereo/pxs-qt), and are saved in the `.mposc` file.

OSC receivers get the filtered value at the signal’s own address (`T` / `F` for switches, `i` for counts, `f` for measurements).

## Drive it from anywhere

MpOsc is an OSCQuery device like every other Pixel Stereo application: it announces itself on the network, and any OSCQuery client (Ossia Score, Chataigne, Kadran, your own script) finds it, reads its tree and drives it. Ports **47821** (OSC) and **47822** (OSCQuery), or the next free ones.

| Address | What |
|---|---|
| `/detection/confidence`, `/detection/tracking`, `/detection/hands` | the detection thresholds |
| `/analysis/size` | the size of the copy the detection runs on |
| `/tracking/face`, `/tracking/hands`, `/tracking/body` | what to track |
| `/preview/mirror`, `/preview/landmarks` | the preview |
| `/video/stop`, `/video/camera/start` | the source |
| `/face/…`, `/hands/…`, `/body/…` | every signal MpOsc sends, listed so you know what to map |
| `/body/left/wrist/x/send`, `/body/left/wrist/x/pin` | writable switches per signal |
| `/body/left/wrist/draw`, `/face/position/draw` | writable switch shared by the coordinate axes of a landmark |

Writing a control address does exactly what a click does. Presence and gesture addresses show their current read-only state.

## Build from source

Initialize the SDKs with `git submodule update --init --recursive`, then run `./build.sh`. Requires Qt 6, CMake, a C++17 compiler and Python. The script prepares MediaPipe and OMT, checks inference and opens MpOsc; use `--no-run` to build without opening it.

## License

AGPL-3.0, see [LICENSE](LICENSE). A [Pixel Stereo](https://github.com/PixelStereo) project.

