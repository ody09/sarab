# Contributing to Sarab

Thank you for your interest in contributing to **Sarab**!

## Development Environment

1. Install **Blood `0.0.25`** (see [Blood releases](https://github.com/anomalyco/blood/releases)).
2. Install **LLVM/Clang 16+** and **Windows SDK / MSVC Build Tools** on Windows 10/11 x64.
3. Set environment variables in PowerShell:
   ```powershell
   $env:Path = "$env:LOCALAPPDATA\Programs\Blood\bin;$env:LOCALAPPDATA\Programs\llvm-23.1.7\bin;$env:Path"
   $env:BLOOD_CC = "$env:LOCALAPPDATA\Programs\llvm-23.1.7\bin\clang.exe"
   ```

## Before Opening a Pull Request

Run all workspace gates and make sure every check passes with zero warnings:

```powershell
blood check
blood lint
blood test core
blood test manager
blood build worker -o dist/sarab.exe
blood build manager -o dist/sarab-manager.exe
```

## Guidelines

- Keep `core/` pure and deterministic (no Win32 FFI inside `core/`).
- Keep `worker/` (`sarab.exe`) free of `pkg/ui` to preserve the ~8 MB private memory target.
- Never commit personal desktop screenshots, credentials, or local `%LOCALAPPDATA%\Sarab` state.
