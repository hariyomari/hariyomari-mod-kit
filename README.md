# hariyomari-mod-kit

Source that hariyomari's HellForge mods share. Each mod takes it in as a git submodule under its `src` folder, and HellForge builds it into the mod's DLL with the rest of the mod's source.

```sh
git submodule add https://github.com/hariyomari/hariyomari-mod-kit.git <mod>/src/mod-kit
```

HellForge builds every `.c` and `.cpp` under a mod's `src`, so this repository holds only the kit's sources and headers. Its tests live with the mods.

## License

[MIT](LICENSE)
