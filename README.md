[ENG](README.md) | [ITA](README.it.md)

# Red Panda Rust

Red Panda Rust is a desktop IDE for learning, teaching and developing in Rust. It is derived from [Raffaele Mele’s RedPanda-CPP fork](https://github.com/lellomele/RedPanda-CPP) and uses Qt and the QSynEdit editor. You can compile and run a single Rust file, work with a Cargo project, navigate and refactor code, debug and use Git.

**1.0.0-beta.7 for Windows x64** · [Download for Windows](https://github.com/lellomele/RedPanda-Rust/releases/download/v1.0.0-beta.7/RedPandaRust-1.0.0-beta.7.zip) · [Download the sources](https://github.com/lellomele/RedPanda-Rust/releases/download/v1.0.0-beta.7/RedPandaRust-1.0.0-beta.7-Sources.zip) · [Release notes](https://github.com/lellomele/RedPanda-Rust/releases/tag/v1.0.0-beta.7)

This beta is available for evaluation on exercises and real projects. Back up your own source files and the `config` folder before upgrading.

## Installation

Extract the ZIP to a writable folder and run **RedPandaRust.exe**. The package includes Qt and the UI libraries. To keep your preferences, tabs and recovery data, close the previous version and copy its `config` folder next to the new executable before the first launch.

Install a Rust toolchain with [rustup](https://rustup.rs) and the linker for your MSVC or GNU target. Add the Rust components with this command.

```text
rustup component add rust-analyzer rust-src rustfmt clippy
```

For debugging, install [CodeLLDB 1.12.3](https://github.com/vadimcn/codelldb/releases/tag/v1.12.3). The VS Code extension also works. The IDE searches `%USERPROFILE%\.cargo\bin`, `$CARGO_HOME/bin` and `PATH` for Rust tools, and VS Code’s extensions folder for CodeLLDB. Under **Tools → Options → Rust**, open the compiler tools page (`Strumenti del compilatore`) to configure paths, the debugger and the Rust edition for stand-alone files. **Verifica strumenti** lists the tool versions found.

The IDE records the working folder and the paths of open files during a session. Enable automatic reopening of the last session to restore those tabs. Unsaved text is recovered at the interval configured in the interface and workspace preferences. After a native Windows crash, check `config/diagnostics.log.native-crash.log` and any `crash-*.dmp` file. The IDE also shows a notice on the next launch.

## Usage

When you reopen a tab, the **Structure** panel can immediately show the types and methods from the last analysis. If the file path, editor text and analysis configuration match, select a symbol to jump to its definition. The saved-outline indicator disappears when rust-analyzer refreshes the tree. A first analysis requires rust-analyzer. Save a document recovered into a new tab once to enable analysis. Reusable outlines are stored in `config/outline-cache`.

- **Single file.** Open or save a `.rs` file, then compile, check, run or debug it. The IDE invokes `rustc` directly and places build output in a temporary folder. Tests, rustfmt, assembly and LLVM IR output are also available.
- **Cargo project.** Open `Cargo.toml` from the File menu or create a Rust project. The project commands cover build, check, run, test, Clippy, formatting, documentation, benchmarks and fetching dependencies.
- **Build and run options.** Select the Debug or Release profile, package, target, features, platform, arguments, environment and working directory. Stand-alone files support rustc options, profiles, platforms and run arguments.
- **Code navigation and editing.** rust-analyzer reads unsaved edits. **Ctrl+Space** opens completion, Enter or Tab accepts and Esc dismisses. **F12** or **Ctrl+click** opens a definition. The Refactoring menu offers references, Rename with preview, code actions and macro expansion. Structure displays types, methods and fields with colored icons sized to the font. Its toolbar sorts by name or kind and toggles trait implementations. Editor preferences control completion, tooltips and signature help.
- **Snippets and templates.** **Ctrl+Alt+Space** inserts a Rust snippet. Tab moves between fields. Edit snippet collections and the Rust file template in editor preferences.
- **Debugging.** Set a breakpoint in the gutter, from the context menu or with **Ctrl+F4**. **Ctrl+F5 / Run to Cursor** builds and starts debugging up to the selected line, or resumes a paused session. Other breakpoints can stop execution earlier. The debugger may move a breakpoint on a non-executable line to the next executable line or report that it could not set it. Restart debugging after source edits to rebuild. The Rust debug panel provides threads, stack frames, variables, watches, value editing, program input, memory, disassembly and LLDB commands. You can step, continue, pause and use conditional breakpoints, hit conditions, logpoints, function breakpoints and watchpoints on supported variables.
- **Git.** Install Git separately and configure it in the tools preferences. The Git menu supports repositories, staging, commits, branches, merges, history, remotes, fetch, pull and push.

Select a compiler diagnostic in the Problems panel to jump to the source. The run console accepts input and can stop a process. The Cargo artifact cleanup command shows the destination before moving artifacts to the Recycle Bin. It protects folders with source files, open documents or links and checks whether the contents changed after the preview.

Use the **Debug** profile when stepping through code. Release optimizations can remove variables or combine source lines into one instruction.

## Requirements and limits

Windows 10 version 1809 or later, or Windows 11, x64. The 2024 edition requires Rust 1.85 or later. The Windows distribution was verified with Qt 6.11.2, Rust and rust-analyzer 1.98.0, and CodeLLDB 1.12.3. Linux distribution is deferred.

Initial indexing can take time. Save a new file once to enable semantic analysis and Structure. Subsequent edits are analyzed before saving. If rust-analyzer exits, the IDE makes a limited number of restart attempts. You can restart it from Tools. Analysis covers up to 128 documents, 8 MiB of UTF-16 text per document and 64 MiB total. You can still open or compile larger files. The editor displays server diagnostics. Use Build or Check when you need compiler results.

Rename and code actions update editor buffers with preview and undo. Save explicitly to write the changes to disk. The IDE rejects LSP operations that create, rename or delete files, and arbitrary server commands. LSP snippets support simple fields, defaults and choices. Transformations, nested fields and repeated references are not expanded. Explicit formatting uses Cargo or rustfmt on saved files. Format-on-save runs rustfmt on the editor buffer and respects the Cargo edition, including one inherited from the workspace. Stale results are discarded. A formatting failure preserves the original text.

Command output is limited to 16 MiB per command and the console to 10,000 lines. Variable inspection requests 200 entries per page, up to 20,000 per container, with a 32 MiB cache. The run console supports program input but does not emulate a full terminal. The Windows debugger uses ConPTY. Use Cargo or rustc to run Rust tests. The C/C++ contest panels are hidden.

## Build from source

The build requires CMake, Ninja, a C++17 compiler and a compatible Qt 6.8+ kit with Core, Concurrent, Gui, LinguistTools, Network, PrintSupport, Svg, Test, Widgets and Xml.

```powershell
tools/build-rust-windows.ps1 -QtRoot <Qt-kit> -CompilerRoot <MinGW>
```

To produce the portable folder and ZIP with dependencies, licenses and SHA-256 checksums, add `-PackageRoot <destination>`. Choose a destination with available folder and archive names. Use `-Python <path-to-python.exe>` to select the interpreter used for packaging.

`tools/package-rust.py` collects DLLs and licenses. To run the tests, configure CMake with `BUILD_TESTING=ON`, build `all-test-targets` and run `ctest --output-on-failure`. Debugger tests require CodeLLDB and accept its path in `REDPANDA_TEST_CODELLDB`. Enable `REDPANDA_UI_CHECKS` only for a dedicated UI test build. Production packages disable it.

## Copyright and license

The original RedPanda-CPP and QSynEdit code is by Roy Qu (`royqh1979`) and the contributors. The rmele fork changes and Rust adaptation are **Copyright © 2026 Ing. prof. Raffaele Mele (lellomele@gmail.com)**. Red Panda Rust is licensed under GPL-3.0-or-later. Original copyright notices are retained. [Attributions and third-party notices](ATTRIBUTIONS.md) · [License](LICENSE)
