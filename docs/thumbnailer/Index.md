# About

![image](https://raw.githubusercontent.com/wiki/vengi-voxel/vengi/images/thumbnailer.jpg)

The command line tool uses an OpenGL context and runs without a visible window.

## In your browser

[Open Thumbnailer](https://vengi-voxel.github.io/vengi/html5/thumbnailer/) in a WebGL 2 browser.
Select a model and any companion files together, choose the output and render a preview. Files stay in the browser.
Download a screenshot, an isometric or side view, ASCII text, a path-traced image or a build animation.
For a turntable, move the frame slider to select the PNG to download.

Choose **Extract embedded thumbnail** to retrieve the stored preview at its original size. The other modes
generate a fresh image, even for files that already include a preview. Large animations and high sample counts
can temporarily pause the browser tab.

## Linux Filemanagers

Create thumbnailer images of all supported voxel formats. In combination with a mimetype definition and a `.thumbnailer` definition file
that must be installed in `/usr/share/mime/packages` and `/usr/share/thumbnailer` this will e.g. create small preview images for the [supported voxel formats](../Formats.md).

It works for any file manager that supports `.thumbnailer` entries, including Nautilus, Thunar (when tumbler is installed), Nemo, Caja,
and PCManFM.

## Windows Explorer

To enable Explorer previews, open an elevated terminal in the folder containing `vengi-voxelthumb.dll` and run `regsvr32 vengi-voxelthumb.dll`. Before moving or deleting the DLL, run `regsvr32 /u vengi-voxelthumb.dll`.

The DLL starts `vengi-thumbnailer.exe` in the background. Because each request uses an isolated
home path, Explorer thumbnails do **not** read `thumbnailer.vars`. Tune brightness and lighting
with environment variables (for example `CL_GAMMA`) - see [Environment variables](../Configuration.md#environment).

> You can still run this application from the windows command line to generate thumbnail images of your voxel models. See the [examples](Examples.md) for more details.

## macOS Finder / Quick Look

macOS Sequoia and later need a Quick Look Thumbnail app extension (`QLThumbnailProvider`), not a legacy `.qlgenerator`. The Info.plist template is generated as `contrib/installer/osx/thumbnailer.plist.in` via `formatprinter --qlthumbnail`. Host app plists export matching `com.github.vengi.*` UTIs for `QLSupportedContentTypes`.
