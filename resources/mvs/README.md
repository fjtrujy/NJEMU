# NJEMU - MVS (Neo Geo MVS)

Neo Geo MVS arcade emulator.

## Directory Structure

```
MVS/
├── MVS.elf / EBOOT.PBP    # Executable
├── roms/                   # Place your ROM files here
│   └── neogeo.zip          # BIOS file (REQUIRED)
├── processed/              # ROMCNV output for large or encrypted games
├── cache/                  # Legacy location for streaming builds
├── cheats/                 # Cheat files (optional)
├── nvram/                  # NVRAM saves (created at runtime)
├── memcard/                # Memory card saves (created at runtime)
├── state/                  # Save states (created at runtime)
├── config/                 # Configuration (created at runtime)
├── rominfo.mvs             # ROM database
├── game_metadata.mvs       # Generated canonical game metadata
├── gamelist_mvs.txt        # Generated supported games list
└── game_name.ini           # No-GUI game selector
```

## Required Files

### BIOS (MANDATORY)
Place the BIOS file in the `roms/` directory:

| File | Description |
|------|-------------|
| `neogeo.zip` | Neo Geo BIOS |

**Supported BIOS options:**
- Standard MVS/AES BIOS
- UniBIOS 1.0–3.3
- NeoGit BIOS

In the MVS file browser, press **R** (**R1** on PS2) to select a BIOS before launching a game. **Back up the `nvram/` folder before changing BIOS images.** Switching images clears the saved NVRAM files.

With **UniBIOS 3.0–3.3**, open **Emulation** during a game (**Start + Select** on PS2). Set **Machine Region** to Japan, USA or Europe and **Machine Mode** to Console (AES) or Arcade (MVS). Confirm the restart. Each setting is saved per game. Choose **Default** to use the BIOS's own saved choice for that setting.

### ROMs
Place your ROM ZIP files in the `roms/` directory. ROMs must be in **MAME format**.

Examples:
- `mslug.zip` - Metal Slug
- `kof97.zip` - The King of Fighters '97
- `garou.zip` - Garou: Mark of the Wolves

**Note:** Some games require parent ROMs. For example, `kof97a.zip` (clone) requires `kof97.zip` (parent).

### Cache Files (Required for large games)
Many MVS games have graphics data larger than available RAM. These games require cache files.

Generate cache files using the web-based ROM converter:
- **https://fjtrujy.github.io/NJEMU/**

Place the generated `<game>_cache/` folder or `<game>_cache.zip` in `processed/`.
For PS2, choose **Folder** in ROMCNV for the fastest startup. Keep the
`vrom` file with the other generated files.

When a game needs to stream sound from a ZIP, NJEMU extracts the audio
once to `<game>_cache.<crc>.vrom` beside the archive. For SVC Chaos, leave
16 MiB free and make sure the directory is writable. You can delete this
file while NJEMU is closed. It will be recreated on the next launch with
sound enabled. On read-only media, use the Folder format instead.

> **Note:** Games shown in **gray** in the file browser cannot run without cache files.

## Optional Files

### Cheats
Place cheat INI files in the `cheats/` directory. Files must be named after the ROM (e.g., `mslug.ini` for `mslug.zip`).

## Troubleshooting

**"BIOS not found" / Game won't start**
- Ensure `neogeo.zip` is in the `roms/` directory
- Verify BIOS file is not corrupted

**Game appears gray / won't run**
- Game requires cache files - generate at https://fjtrujy.github.io/NJEMU/
- Place the generated folder or ZIP in `processed/`

**"ROM not found"**
- Verify the ROM set appears in `gamelist_mvs.txt`
- Ensure ROMs are in MAME format
- Check that parent ROMs are present for clones

**Game doesn't appear in list**
- Check `gamelist_mvs.txt` for supported games
- ROM filename must match exactly (case-sensitive on some platforms)

**Region/mode switching doesn't work**
- Some games have protection against region changes
- Use UniBIOS 3.0–3.3 for the in-game controls. Older versions do not support these overrides.

## Legal Notice

ROMs are copyrighted material. You must own the original hardware/software to legally use ROM dumps.
