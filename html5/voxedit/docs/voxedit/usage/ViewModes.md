# View modes

There are several view modes available - most of them apply a preset of panel visibility and/or change options that are available in the ui. There is e.g. a Command & Conquer mode where you can manage the normals that are part of the [vxl](../../Formats.md).

Ace of Spades is another view mode that e.g. doesn't offer a Do-you-want-to-resize popup for the [vxl](../../Formats.md) maps.

Artists that only want to edit voxels without animating them might use the simple layout to get a less complex ui.

The main **View** menu offers these presets:

| View mode | Purpose |
| --- | --- |
| Default | General editing with scene, brush, palette and other tool panels. |
| Simple | A reduced layout with fewer panels and a single editing viewport. |
| All | Shows all panels controlled by view modes and enables multiple viewports. |
| Tiberian Sun / Red Alert 2 | Command & Conquer workflows, including normal palettes and 2D Views. |
| Minecraft Skin | A reduced layout for skin editing. |
| Ace Of Spades | Map editing with map-specific defaults and automatic splitting disabled. |
| Minimal | Brush and palette panels for a compact editing layout. |

## Panel visibility

Changing the view mode writes a preset into the `ve_show*` cvars (for example `ve_showpalette`, `ve_showanimationsettings`, `ve_showbrushes`, `ve_showpixelart`) and `ui_showconsole`.
Individual panels can then be shown or hidden from the **View** menu or by closing the docked window with its close button.
Those choices persist across sessions (see [configuration](../Configuration.md)).

**Reset layout** rebuilds the default dock layout and re-applies the panel visibility preset for the currently selected view mode.

Use **Generate** to show or hide **Script** and **L-System**. Both panels keep their visibility when you change view modes or reset the layout.

## Compact

Compact keeps the scene and edit viewports next to one dock with the palette, brush toolbar, and brush settings. Other panels controlled by the preset start closed and can be opened from the View menu. VoxEdit selects Compact on the first launch on mobile windows whose shortest side is below 600 dp. Choose another view mode in Options to change the layout.
