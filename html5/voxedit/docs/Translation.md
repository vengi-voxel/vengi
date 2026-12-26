# Translation

The applications are directly reading `po` files.

> What are `po` files?
> `po` (portable object) files are used by the gettext translation system and a lot of tools exist to edit them (e.g. [poedit](https://poedit.net/))

To create a new translation you should use the `pot` file located in `data/shared` in the repository.

After you've created a new `po` file, copy them into any of the [search paths](Configuration.md) (either directly, or in a folder named `po`) and give it the name as specified [here](https://www.gnu.org/software/gettext/manual/html_node/Locale-Names.html).

> **Example:** Name it after the pattern `ll_CC` where `ll` is an ISO-639 two-letter language code, and `CC` is an ISO-3166 two-letter country code.

If you create a new translation it would be nice if you would contribute it to the project.

## Missing glyphs

If your translation uses unicode character which are not included in the default (Arimo) font, VoxEdit automatically searches standard system fonts for fallback CJK glyphs matching the selected language (such as Noto Sans CJK on Linux/macOS, or Meiryo, BIZ UDGothic, Yu Gothic, MS Gothic, Noto Sans JP, Microsoft YaHei, Microsoft JhengHei, and Malgun Gothic on Windows).

You can also register additional fonts manually by putting `.ttf`, `.ttc`, or `.otf` files into a subdirectory called `font`. Put it into `voxedit/font/` (if the directory doesn't exist, just create it in any of the [search paths](Configuration.md)).

For Chinese, Japanese or Korean (CJK) glyphs, download a Noto Sans CJK font from <https://github.com/notofonts/noto-cjk/releases> (e.g. `NotoSansCJKsc-Regular.ttf` for Simplified Chinese) and place it in the `font` directory.

## Developers

> Translators don't have to do this

### Updating the pot file

After new string were added in the code, you have to update the `pot` file to make those strings available to the translators.

There is a `Makefile` target called `pot` - so if you have gnu make installed, just run `make pot` in the root of the project. Otherwise use the tool `xgettext` to extract the strings from the source code.

### Mark strings as being translatable

use the `_` macro to mark a string as being translatable. E.g. `_("my string")`

For only extracting them, but not translating them, you can use `N_("my string")`. Now `my string` appears in the `pot` file, but the location where the string is stored, is still the english string `my string` - not anything translated.

By adding a context to the translators you could make things clearer, e.g. use `C_("Some string that describes the translatable string", "my string")` to add a `msgctxt` line to the pot file. And there is also a `NC_` version that works like the above mentioned `N_`.

### Scene scripts

Use `g_i18n.translate("Orders")` for a message or `g_i18n.translateCtxt("rail", "Train")`
when the same word has different meanings. Translate whole sentences before wrapping
or formatting them. Keep widget IDs and game state independent of the displayed text.

The engine's `make pot` includes Lua sources under `src/`. For a separate game,
keep the scene script in its own Lua file. Gettext treats a script inside a Lua
long string as data. Run extraction on the actual script and module sources.

```sh
xgettext --language=Lua --from-code=UTF-8 --keyword= --keyword=g_i18n.translate \
  --keyword=g_i18n.translateCtxt:1c,2 -o game.pot menu.lua
msgmerge --update de.po game.pot
```

Embed a UTF-8 PO file when generating the scene.

```lua
local po = assert(g_io.open("de.po", "r"))
g_scenegraph.addData("de.po", "text/x-gettext-translation", po:readString(false))
po:close()
```

Register the matching Data node once during scene startup, before translating text.

```lua
local language = g_var.str("core_language"):match("^%a+")
if language then g_i18n.register(language .. ".po") end
```

Registration reads a unique root Data node and never opens a file. A successful
registration replaces the scene's supplemental catalog. A failed registration
returns false and leaves the previous catalog intact. Missing entries fall back
to the application's dictionary and finally the source message. The scene catalog
is discarded when the script resets.
