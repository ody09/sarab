# Sarab Developer Guide

This workspace contains three Blood packages (`workspace.blood`):
- `core` (`sarab`): pure domain types, procedural scenes, catalog, config, protocol, status, paths.
- `worker` (`sarab.worker`): background Win32 wallpaper daemon + CLI (`--render`, `--probe`, `--version`, `--help`).
- `manager` (`sarab.manager`): native `pkg/ui` desktop manager app.

## Environment Setup (Windows PowerShell 5.1)

```powershell
$env:Path = "$env:LOCALAPPDATA\Programs\Blood\bin;$env:LOCALAPPDATA\Programs\llvm-23.1.7\bin;$env:Path"
$env:BLOOD_CC = "$env:LOCALAPPDATA\Programs\llvm-23.1.7\bin\clang.exe"
```

## Verification Gates

```powershell
blood test core
blood test manager
blood check
blood lint
blood build worker -o dist/sarab.exe
blood build manager -o dist/sarab-manager.exe
```

## Regenerating Scene Lookup Tables

Edit gradient stops in `tools/gen_tables.py` and run:

```powershell
python tools/gen_tables.py
```

## IPC Contract (`%LOCALAPPDATA%\Sarab`)

- `config.json`: persisted user settings (`fps`, `quality`, `pause_fullscreen`, `pause_battery`, `user_paused`).
- `selection.json`: persisted wallpaper id (`scene:<key>` or `picture:<filename>`).
- `status.json`: atomic worker heartbeat written every ~0.9 s and on state changes.
- `control.txt`: single-line command (`set <id>`, `pause`, `resume`, `next`, `reload`, `quit`); worker reads and deletes it immediately.
