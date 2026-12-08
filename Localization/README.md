# Custom interface languages

English is built in and selected by default. The launcher and all SDK editors
share one language setting. In the launcher, open **Settings > Interface**; in
an editor, open **Editor Preferences > Interface language**.

Use **Open languages folder** to open the shared personal folder:
`%LOCALAPPDATA%\FarkashedSDK\localization`. Files may also be installed in
`localization` beside `Launcher.exe`. Opening the personal folder also copies
the installed English template there when it is available and absent.
A personal file overrides an installed
file with the same name. **Refresh languages** discovers added/edited files.
Restart the launcher and editors after choosing a language; running processes
keep their current translations and fonts.

## Author a translation

Copy `en.template.ini` to a name such as `ru.ini` in the personal folder, change
the language name, and translate values in `[strings]`. Keep the source keys.
Files with `.template.` in their name are reference files and are not selectable.
`en` is reserved for built-in English. Only UTF-8 INI files are supported; a UTF-8
BOM is optional.

```ini
[language]
name=Русский

[strings]
Settings=Настройки
Language=Язык
File=Файл
Open=Открыть
Save=Сохранить
Cancel=Отмена
Editor Preferences=Настройки редактора
Interface language=Язык интерфейса
```

Translations can be partial. Missing entries keep their original English text.
Keys are case-sensitive visible source text: `Open`, `Open...` and `OPEN` are
different entries. Hidden ImGui suffixes such as `##button_id` are omitted from
keys. Original labels still determine widget IDs and saved window state.

The escape sequences `\n`, `\t`, `\\` and `\=` represent a newline, tab,
backslash and equals sign. Escape an equals sign in a key, for example
`Value \= %d=Значение \= %d`. Leading/trailing whitespace around keys and values
is ignored. Lines beginning with `;` or `#` are comments. Empty translations,
duplicate keys, malformed UTF-8 and `##` in translated values invalidate a file.

Keep printf conversions in the same order and with the same types/lengths:
`Loading %s (%d objects)` must retain `%s` then `%d`. Star width/precision
arguments must also remain in order. Positional arguments and `%n` are not
supported. A file with incompatible format arguments is rejected and reported
in language settings. The maximum file size is 4 MiB.

Glyphs are collected from the active translations and language names. The SDK
keeps its Roboto faces and merges missing glyphs from installed Windows fonts
(Segoe UI, Malgun Gothic, Meiryo, Microsoft YaHei). If a script is absent from
those installed fonts, Windows language fonts must be installed for that script.

## Coverage and extension points

Standard ImGui labels, menus, window titles, tooltips and text, SDK dialogs,
the shared panel helpers, and the launcher's custom captions use the localization
service. Editable text buffers are not rewritten. Rendering-only localization
does not translate serialized identifiers or command names.

Formatted ImGui text is translated before formatting. Already-formatted dynamic
logs/errors, OS-native file pickers and custom draw-list text outside the shared
helpers may need explicit integration. Use `SDKLocalization::Text` before
measuring/drawing UTF-8 captions and `TranslateRange` for bounded ranges. Do not
replace labels used to compute ImGui IDs. Legacy CP1251 text needs conversion to
UTF-8 before a dictionary lookup. ImGui keeps its existing left-to-right layout;
bidirectional shaping is not added by the language-file feature.

`python Localization/extract_template.py` regenerates the English reference
from UI literals. This is an authoring utility, not a build dependency. Review
new custom controls and dynamic formats when extending the catalog.
