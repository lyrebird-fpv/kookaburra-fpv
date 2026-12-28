# The tinkerglass mod

`mod.json` in the main folder describes it. tinkerglass builds the menu row (`menu/row.c`) and the starter (`mod/launch.c`). Everything else goes in as one packed file:

| File | |
|---|---|
| `build.sh` | builds the programs for the goggles and packs them into `out/assets/programs.kpk` |
| `pack.py` | the packer |
| `launch.c` | runs on the goggles: unpacks into `/data/local/tmp/kooka-mod`, starts `mod.sh`, deletes the folder at the end |
| `mod.sh` | one session, then its log goes to the mod's `run` folder, where the last four are kept |

The VTX's ID and the settings are in the mod's `data` folder.

## Building

With a checkout of tinkerglass and the Android NDK:

```sh
sh mod/build.sh
cd ../tinkerglass && pnpm tg dev pack --dir=../kookaburra-fpv --assets=../kookaburra-fpv/out/assets
```

## Releasing

1. Put the new version into `mod.json`.
2. Push a tag of the same version, such as `v0.39.0`. `.github/workflows/mod.yml` builds, signs and publishes the release.
3. The repository has to be public and have the topic `tinkerglass-mod`, or tinkerglass does not accept it.
