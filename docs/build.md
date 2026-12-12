# Build ZOMBI

Run the commands for your platform from the repository root. Use CMake 3.25 or newer and a path without spaces. The first build downloads dependencies.

## Windows

Install [MSYS2](https://www.msys2.org/) and open its **UCRT64** shell.

```sh
pacman -S --needed make diffutils git curl xz \
  mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,nasm,python,glslang}
cmake -S engine -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-win --target ZOMBI
```

Run `build-win/app/ZOMBI.exe`. Keep the DLLs and `resources` folder alongside it.

## Linux

On Debian or Ubuntu, install the build tools and SDL dependencies, then build the game.

```sh
sudo apt install build-essential cmake ninja-build python3 glslang-tools pkg-config \
  nasm curl xz-utils git libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev \
  libdbus-1-dev libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev \
  libxfixes-dev libxss-dev libxkbcommon-dev libwayland-dev libdrm-dev libgbm-dev libvulkan1
cmake -S engine -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux --target ZOMBI
./build-linux/app/ZOMBI
```

## macOS

Install Xcode with the Metal toolchain and [Homebrew](https://brew.sh/).

```sh
brew install cmake ninja glslang spirv-cross
cmake -S engine -B build-mac -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-mac --target ZOMBI
open build-mac/ZOMBI.app
```

For Vulkan, install MoltenVK and use a separate build directory.

```sh
brew install molten-vk vulkan-headers
cmake -S engine -B build-vk -G Ninja -DCMAKE_BUILD_TYPE=Release -DZD_VULKAN=ON
cmake --build build-vk --target ZOMBI
open build-vk/ZOMBI.app
```

On first launch, select the [retail game’s Data folder](../README.md#play).
