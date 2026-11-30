# X360 Code Studio
Controller-oriented C++ text editor for Xbox 360, inspired by Visual Studio. No code compilation or execution.
Prototype: editor-like 720p UI, Explorer sidebar, line navigation and controller-keyboard row prototype.
Planned: persistent file/folder operations, save/load, tabs, syntax highlighting, autocomplete and a selectable keyboard grid.
Build workflow caches the toolchain and SDK components.


## Current editor controls

- **D-pad (editor):** move the cursor and between lines.
- **A:** open/close the on-screen character keyboard.
- **D-pad (keyboard):** move between character rows and columns.
- **X (keyboard):** insert the highlighted character; **X (editor):** start a new line.
- **Y (keyboard):** complete the current identifier using a built-in keyword/library list.
- **B:** delete/backspace.
- **START:** toggle the quick-help overlay.
- **BACK:** exit the editor.

## Editor features

- Syntax coloring for C/C++ keywords, numeric tokens, strings and character literals, comments, preprocessor lines and function-like identifiers.
- Controller keyboard with row and column selection.
- Lightweight prefix completion for language keywords and a small list of common C library identifiers. It is not yet a compiler-backed IntelliSense engine.
- Quick-help overlay for controls.

## Limitations

This prototype currently edits a small in-memory buffer (24 lines, 96 characters per line). Filesystem browsing, save/load, tabs, larger buffers and compilation are not implemented yet.
