# Build Instructions

Install CMake 3.25 or newer, Python 3+, Ninja, and a C/C++20 toolchain.
Clone the repository with its submodules:

```sh
git clone --recurse-submodules https://github.com/flyngmt/ACGC-PC-Port.git
cd ACGC-PC-Port
```

## Windows

Install Visual Studio with the "Desktop development with C++" workload selected.
Either use the UI, or:
From an **x64 Native Tools Command Prompt for VS** (or after running
`vcvars64.bat`), configure and build the MSVC preset:

```bat
cmake --preset windows-msvc-relwithdebinfo
cmake --build --preset windows-msvc-relwithdebinfo
```

Use the `windows-msvc-debug` preset for unoptimized builds with debug info.


## Linux and macOS

Configure and build one of the included presets:

```sh
cmake --preset relwithdebinfo
cmake --build --preset relwithdebinfo
```

Use the `debug` preset for unoptimized builds with debug info.

## Android

See [BUILDING_ANDROID.md](BUILDING_ANDROID.md).

## iOS

See [BUILDING_IOS.md](BUILDING_IOS.md).


## Discord Rich Presence

Rich Presence is left out of a build unless it has a Discord application ID.

1. Create an application in the [Discord Developer Portal](https://discord.com/developers/applications).
   Its name is what Discord shows as the game being played.
2. Under Rich Presence > Art Assets, upload an image named `logo`.
3. Pass the application ID when configuring:

```sh
cmake --preset relwithdebinfo -DACGC_DISCORD_APPLICATION_ID=<application id>
```

The ID is not a secret. Status texts are the `discord.*` entries in `pc/res/lang/en.json`.
