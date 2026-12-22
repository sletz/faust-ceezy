# AGENTS.md

ceezy is a YUP project managed with the `yup` command line tool.

## Files

- `yup.yaml` - the manifest: the values of the project and its dependencies. Edit it by hand, or with `yup add`, `yup remove` and `yup set`.
- `yup.lock` - the framework and the modules, pinned. Written by `yup sync`, committed, never edited by hand.
- `cmake/yup_bootstrap.cmake` - what CMake builds the lock with. Written by `yup sync`, committed, never edited by hand.
- `.yup/` - the fetched sources. A cache, never committed.
- `CMakeLists.txt` - the targets. `YUP_PROJECT_MODULES` lists the modules to link, and the values of the manifest are the variables `YUP_PROJECT_*`, `YUP_APP_*`, `YUP_PLUGIN_*` and `YUP_CUSTOM_*`.

## Workflow

- Run `yup sync` after changing `yup.yaml`: CMake does not configure with a lock that is older than the manifest.
- `yup add <module>` and `yup remove <module>` change the dependencies. A module that is not of the framework comes with `--git <url>` and `--tag`, `--branch` or `--rev`, or with `--path <dir>`.
- `yup update [<name>...]` moves what the lock pins to the newest the manifest allows. `yup update yup` moves the framework.
- `yup get <key>` and `yup set <key> <value>` read and write a value, such as `project.version`.
- `yup list`, `yup tree` and `yup graph` show what the project depends on.
- `yup build`, `yup run` and `yup test` configure and build with CMake into `build/<platform>`. `yup doctor` tells what the machine lacks.
- CMake alone builds the project too, with git and without the tool: `cmake -B build`, then `cmake --build build`.

## For programs

- `yup metadata --json` tells the state of the project in one call.
- Every command takes `--json` and prints one document on stdout: `{ "schema", "command", "ok", "data", "warnings", "error" }`.
- Exit codes are stable and `error.code` names them. `yup help --json` lists every command, option and exit code.
- No command prompts unless it runs on a terminal.
- In CI, `yup sync --locked` fails instead of changing the lock.
