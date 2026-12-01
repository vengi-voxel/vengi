# Usage

Print a detailed description of the program parameters for your particular version.

```sh
vengi-palconvert --help
```

> You can use the bash, zsh or powershell completion
>
> Put this in your `.bashrc`, `.zshrc` or PowerShell `$PROFILE`
>
> `source <(vengi-palconvert --completion bash)` (or replace `bash` by `zsh` or `powershell`)

* `--force`: overwrite existing files
* `--input <file>`: allows to specify input files, built-in palettes (`built-in:*`), `lospec:<id>`, or Open Filament Database queries (`ofd:<vendor>[:<material>[:<color1,color2,...>]]`)
* `--optimize`: Optimize the palette by removing duplicated or full transparent colors
* `--output <file>`: allows you to specify the output filename
* `--quantize`: Quantize the input palette to 256 colors
* `--type <type>`: Specify the output type (ansi, json, hex)
* `--ofd-brands`: List available vendors from `openfilamentdatabase.org`
* `--ofd-materials <vendor>`: List available materials for the given vendor slug
* `--ofd-colors <vendor[:material]>`: List available filament colors for a vendor and optional material filter

## Shell completion

### bash

Add this to your `.bashrc`:

```sh
source <(vengi-palconvert --completion bash)
```

### zsh

Add this to your `.zshrc`:

```sh
source <(vengi-palconvert --completion zsh)
```

### PowerShell

Add this to your PowerShell profile (`$PROFILE`):

```powershell
vengi-palconvert --completion powershell | Invoke-Expression
```
