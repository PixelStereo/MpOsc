# Third-party components

MpOsc reuses the MediaPipe worker, OSC codec and portable runtime packaging from
[NyxMap](https://github.com/PixelStereo/NyxMap) by Pixel Stereo. See `LICENSE` for
MpOsc's AGPL-3.0 license.

The Qt desktop runtime is deployed using Qt's deployment tools. The MediaPipe
runtime uses portable CPython from python-build-standalone, MediaPipe Tasks and
its Python dependencies. Python and the installed wheels retain their license
files and distribution metadata. The packaging script lists the versioned
Google model URLs and verifies each model against its SHA-256 before bundling it.

The macOS release includes [Syphon](https://github.com/Syphon/Syphon-Framework)
and the Windows release includes [Spout2](https://github.com/leadedge/Spout2).
Both SDKs are built from the pinned Git submodules and ship with their licenses.

The macOS and Windows packages include libomt and libvmx from the
[Open Media Transport SDK release](https://github.com/openmediatransport/libomtnet/releases/tag/v1.0.0.19)
under the MIT license. The SDK license accompanies the binaries.

NDI input and output load an installed NDI runtime through
[pxs-av](https://github.com/PixelStereo/pxs-av). NDI is a registered trademark
of Vizrt NDI AB.
