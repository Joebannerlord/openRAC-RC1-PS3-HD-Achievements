Adds macOS (Intel and Apple Silicon) and Android ARM64 builds alongside Windows and Linux x64.

Native offline tests run on Windows, Linux and both Mac architectures. Android is cross-compiled with NDK r27c for API28 and additionally runs separate Linux host tests. No device gameplay test was performed.

Game/disc support and gameplay criteria remain unchanged. Built on standard public GitHub runners; packages transfer through draft Release assets, without Actions artifact/cache storage.

Retains PS3 trophy artwork, game-specific popup styling and platinum effects. Includes portable image/font rendering for the new platforms.
