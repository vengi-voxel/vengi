# Examples

[![asciicast](https://asciinema.org/a/723546.svg)](https://asciinema.org/a/723546)

## Convert palette

Convert Adobe Swatch Exchange palette file to png

`./vengi-palconvert --input infile.ase --output outfile.png`

## Create palette from image

This is removing fully transparent color entries and removes duplicates

```sh
vengi-palconvert --input yourimage.png --optimize --output yourpalette.png
```

## Convert from Gimp GPL palette to Magicavoxel png

If your `gpl` palette has more than 256 colors, you either might want to use `--quantize` or `--optimize`.

```sh
vengi-palconvert --input yourgimp.gpl --output magicavoxel.png
```

## Create filament palette from Open Filament Database

List available vendors, materials for a vendor, and colors for a vendor and material (`openfilamentdatabase.org`):

```sh
vengi-palconvert --ofd-brands
vengi-palconvert --ofd-materials bambu_lab
vengi-palconvert --ofd-colors bambu_lab:pla
```

Export specific filament colors (or qualify with `<filament>/<color>` such as `matte/black`) into a Gimp palette:

```sh
vengi-palconvert --input ofd:bambu_lab:pla:jade_white,bambu_green,black,red --output my-ams.gpl
```

Or generate a full palette for a vendor and material:

```sh
vengi-palconvert --input ofd:bambu_lab:pla --output bambu-pla.gpl
```
