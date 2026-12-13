# Sockfish

Sockfish is a chess program written in C.

Overview:
- sdl
  - board
  - ui
  - engine (bridge-to-sockfish)
- uci
- sockfish (engine-itself)

## Strength

Estimated at **~2310 ± 64 Elo** on Stockfish's `UCI_Elo` scale (not an official FIDE rating).
Measured with `cutechess-cli` over 130 blitz games (`4+0.05`, 1 thread, 64 MB hash) against Stockfish 19 (`UCI_LimitStrength`) across 2000–2450 Elo brackets.  

You can challenge Sockfish on <lichess.org>: <https://lichess.org/@/SockfishEngine>  
Might not be always online.  

## Build

Build and run:
```
git clone https://github.com/DrShahinstein/sockfish.git
cd sockfish/
bash build.sh

# run sdl interface
bash run.sh

# run uci protocol
bash run.sh uci
```

Dependencies: SDL3
Installation below...

### Linux

#### pacman
```
sudo pacman -S sdl3 sdl3_ttf sdl3_image
```

#### dnf
```
sudo dnf install SDL3 SDL3_image SDL3_ttf
```

#### apt
```
sudo apt install libsdl3-dev libsdl3-image-dev libsdl3-ttf-dev
```

Just in case: [manual sdl installation](manual-sdl-installation.md).

### Macos

```bash
brew install sdl3 sdl3_image sdl3_ttf
```

### Windows (MSYS2)

Use the MSYS2 **mingw** terminal:

```
pacman -S                   \
git                         \
mingw-w64-x86_64-gcc        \
mingw-w64-x86_64-sdl3       \
mingw-w64-x86_64-sdl3-image \
mingw-w64-x86_64-sdl3-ttf   \
mingw-w64-x86_64-meson      \
mingw-w64-x86_64-python     \
mingw-w64-x86_64-ninja      \

git clone https://github.com/DrShahinstein/sockfish.git
cd sockfish
bash build.sh
bash run.sh
```

## Screenshot

<img width="1920" height="1080" alt="Image" src="https://github.com/user-attachments/assets/092cfa80-4190-4078-aa36-329cfcba743e" />

