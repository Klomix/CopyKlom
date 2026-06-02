# CopyKlom - GUI Backup Utility for Linux

**CopyKlom** is a powerful GUI backup utility for Linux with support for full, incremental, and differential backups.

## Download

Go to **[Releases](https://github.com/Klomix/CopyKlom/releases)** and download `CopyKlom-*.AppImage`.

## Run

\`\`\`bash
chmod +x CopyKlom-*.AppImage
./CopyKlom-*.AppImage
\`\`\`

## Features

- 3 backup modes: Full, Incremental, Differential
- Multiple sources and destinations
- TAR.GZ compression
- Full system backup (requires root)
- Cron task scheduler
- Auto-delete old backups
- Hard links support
- Emergency stop button

## Build from Source

\`\`\`bash
git clone https://github.com/Klomix/CopyKlom.git
cd CopyKlom
mkdir build && cd build
cmake -DCMAKE_BUILD_TYPE=Release ..
make
./CopyKlom
\`\`\`

## License

MIT License
