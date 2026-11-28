# Carafe

A KDE Plasma-native game launcher for Windows games via Proton/UMU. Built with Qt 6.6+ and Kirigami.

<table>
  <tr>
    <td><img src="res/screenshots/grid.png" height="500"></td>
    <td><img src="res/screenshots/addgame.png" height="500"></td>
  </tr>
</table>

## Build

### Dependencies

Dependencies: 
CMake 4.2+, Clang, `openmp`, Qt 6.6+, KF6, `umu-launcher`. 
KF6 Wallet, `icoutils`, and `xdg-desktop-portal-kde` are optional runtime dependencies.

#### Arch Deps

```bash
sudo pacman -S --needed openmp cmake extra-cmake-modules umu-launcher ninja icoutils just vulkan-headers clang
```

For the KDE-integrated file picker, also install `xdg-desktop-portal-kde`.

This project supports a `just` workflow for debug/release configuration, building, and installing.

### Debug

```bash
just configure
just build
just run
```

### Release

```bash
just configure release
just build release
sudo just install release
```

### Direct CMake

```bash
cmake -B build -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build
./build/bin/carafe
```

### Tests

Configure the desired build type, then run the test suite:

```bash
just configure
just test
```

The test recipe builds first. For Release, use `just configure release` and `just test release`. For a direct CMake build:

```bash
cmake -B build -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build
ctest --test-dir build --output-on-failure
```

## Data and settings

- Application settings: `~/.config/carafe/settings.json`
- UI preferences: `~/.config/carafe/carafe.conf`
- Library: `~/.local/share/carafe/library.json`
- Artwork and icons: `~/.local/share/carafe/icons/`
- Prefixes: `~/Carafe/prefixes/<game-slug>/`
- SteamGridDB API keys are stored in KWallet when available. Otherwise, keys can only be used for one-time requests.

## Contributing

See [CONTRIBUTION.md](CONTRIBUTION.md) for development and release instructions.
