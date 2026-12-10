<p align="center">
  <a href="cover.png">
    <img src="cover.png" alt="cover">
  </a>
</p>

<h1 align="center">NFS4-xport</h1>

<p align="center">
  Need for Speed: High Stakes (PSX) decompilation port via Codex
</p>

<p align="center">
  <a href="https://psxports.to/NFS4/"><strong>Play Game</strong></a>
</p>

## Project Status

| Stage | Progress |
| ---: | :---: |
| **decomp:** | [![Decompilation progress](https://psxports.pages.dev/progress?repo=NFS4-xport&label=decomp)](https://github.com/psxports/NFS4-xport/issues?q=is%3Aissue%20label%3Adecomp) |
| **refactor:** | [![Refactoring progress](https://psxports.pages.dev/progress?repo=NFS4-xport&label=refactor)](https://github.com/psxports/NFS4-xport/issues?q=is%3Aissue%20label%3Arefactor) |
| **enhance:** | [![Enhancement progress](https://psxports.pages.dev/progress?repo=NFS4-xport&label=enhance)](https://github.com/psxports/NFS4-xport/issues?q=is%3Aissue%20label%3Aenhance) |
| **remaster:** | [![Remaster progress](https://psxports.pages.dev/progress?repo=NFS4-xport&label=remaster)](https://github.com/psxports/NFS4-xport/issues?q=is%3Aissue%20label%3Aremaster) |

## Windows HD rendering

World and track materials use distance-aware blending with the lower-resolution
texture shape when the loaded track data provides a mip-map entry. No additional
texture files are required. Materials without a mip-map entry keep the existing
sampling path. The current renderer blends only the available lower level; it
does not generate a complete mip chain, and cars and UI are unchanged.

Validation: the Windows Debug x86 target builds successfully and the test binary
opens the game menu with the NVIDIA OpenGL driver. The game was not advanced into
a race, so the world and track shader compile path and the distant-texture result
remain unverified. In-game image and frame pacing checks are still required.



## Frontend movies

To restore the Game Setup, track selection, Tournament and Special Events
movies on Windows, extract the original `ZZZZVD*.DCT`, `ZZZZTR??.DCT` and
`ZZZZTRN.DCT` files from your PS1 disc into one directory. Then run this from
the repository root with Python 3.

```sh
python scripts/prepare_frontend_movies.py /path/to/extracted/files bin/VIDEO/native
```

The script wraps the original compressed video frames for the native player.
The game assets come from your disc.
