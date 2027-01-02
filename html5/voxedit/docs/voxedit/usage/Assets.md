# Asset browser

**File > New** and the **Asset browser** panel share the same controls. Each keeps its own selection and filters.

## On this device

Use **Choose folder** to set the base folder for both views. Hover over **Choose folder** to see the base path. Click any folder in the breadcrumbs to jump to it, or use the home icon to return to the base folder. Subfolders appear first, followed by local models, downloads and bundled templates. Click a folder to browse its contents. **Up** takes you back one level, up to the base folder. Each view remembers its own location. Refresh rescans the current folder.

Visible models get previews automatically. Companion files such as `robot.vxr.png` appear as previews for their models and remain available in **Images**. VoxEdit uses existing images or embedded previews first. For local and downloaded models without a preview, it generates one in the background and caches it in the application data directory. Your model folder stays unchanged. As in the file dialog, VoxEdit skips generating previews for meshes and files larger than 16 MiB. You can still import them.

Search by name, choose a source or use the filter button to narrow results by license and [format](../../Formats.md). Switch between thumbnails and a compact list with the view button.

- **New Scene** opens with **Templates** selected. Select a model and choose **Create from model** to start with a copy. Choose **Empty scene** to return to the name and size fields. Expand **Position** to change the origin.
- In **Asset browser**, select a model and choose **Import model**, or double-click it. Right-click a local model to use it as a [stamp](Brushes.md).

Drag a model or template into a viewport to preview its placement. In **Scene view**, it snaps to the face of the nearest model's bounding box. In **Edit view**, it snaps to the first solid voxel in the active model. Release to import the model as a group under the target node. If the cursor misses, VoxEdit uses the reference point. Release outside the viewport to cancel.

## Online collections

Open **Online collections** and choose **Load catalog**. Select a collection and choose **Load collection** to request its listing and previews. Search filters the loaded listing locally. The refresh menu lets you update the catalog or one collection.

Select **Download** to save a model. **Download all** saves the entire open collection, including items hidden by filters. It reuses existing downloads and caches missing previews in the background, even for models outside the visible area. **Stop** finishes the current item and leaves completed downloads in place.

Downloaded models are available under **On this device > Downloaded**. ZIP collections also put their extracted models there. A missing preview does not trigger a model download.

VoxBox has its own browser for account access and uploads.

## Images

Open **Images** to browse your Pictures folder. **Choose folder** sets a separate base folder for images. The thumbnail grid and list work the same way as for models. Images over 16 MiB remain available without automatic previews.

Drag an image onto a viewport or an image [Data node](NodeInspector.md) to use it at full resolution. Choose **Import as plane** to add it as a one-voxel-thick model or **Create from image** in **New Scene** to start a scene with it.
