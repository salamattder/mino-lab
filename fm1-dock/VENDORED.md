# fm1-dock in MINO-LAB

The parts of [fm1-dock](https://github.com/joakimeriksson/fm1-dock) (Joakim Eriksson and contributors, GPL-3.0-only:
`LICENSE`, `LICENSING.md`) that MINO-LAB's build uses, copied unchanged from commit
`b3e87ec4423fd5ee58821a9bbdc4764727a022bd`: the firmware (`firmware/`), the build tools (`tools/`), the module library
and linker scripts (`modules/lib`, `modules/*.ld`) and the built-in sine (`modules/sine`), the fallback every image
carries. fm1-dock's other modules, its pages and their media are left out.

One change: `tools/build.py` takes a package identity of `FM-1_9` and 2 to 7 digits, not only `FM-1_9NN`
(every short identity MINO-LAB tried is taken on the FM-1 Firmware Hub). `build.sh` checks the change is there.
