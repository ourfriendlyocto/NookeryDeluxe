<div align="center">
    <img src="assets/nookery-logo.png" alt="Nookery" width="800">
</div>

> [!NOTE]
> **Nookery Deluxe** is a fork of [Nookery](https://github.com/flyngmt/Nookery) with extra features, many of them inspired
> by Animal Crossing Deluxe. Ready-made versions for Windows and Mac are on this repository's
> [Releases](https://github.com/ourfriendlyocto/NookeryDeluxe/releases) page.
>
> **The museum's observatory and The Roost:** press *City Folk Disc* on the start screen and pick your own disc image of
> Animal Crossing: City Folk (North America, RUUE01; ISO, WBFS, RVZ and others work). The game makes what it needs from
> it in a few seconds, once, and the museum gets stairs up to Celeste and down to Brewster. Without that disc the museum
> stays as it is. All of this is from [ac-plus](https://github.com/BwahFox/ac-plus) by BwahFox (MIT licence), who worked
> out how City Folk's rooms, characters and music can live in the GameCube game.

Nookery (formerly known as ACGC-PC-Port) is a native Windows/Linux/macOS/Android/iOS port of Animal Crossing (GameCube), based on the
[ac-decomp](https://github.com/ACreTeam/ac-decomp) decompilation.

This repository contains no game assets. A legally obtained GAFE01 Rev 0 (USA)
disc image is required. RVZ, ISO, CISO and GCM images are supported.
Nookery Deluxe's two extra museum floors also need the player's own disc image of Animal Crossing: City Folk.

## Running the port for players

- Download the latest release in the [Releases](https://github.com/flyngmt/ACGC-PC-Port/releases) page.
- Extract Nookery.
- Optionally download the [texture pack](https://forums.dolphin-emu.org/Thread-animal-crossing-hd-texture-pack-version-25-october-11th-2026)
(Highly recommended, made by extremely talented artists, it looks really good.) and put the extracted files under `{your_data_folder}/texture_pack`
- Run Nookery. You'll need to select your legally obtained Animal Crossing copy to play the game.

Nookery includes various toggleable quality of life changes, we recommend taking a look under gameplay tab in settings. 
You might also want to take a peek at [features](#features) to have an idea about what to expect.

If you have a save you want to import, you can drop them under `{your_data_folder}/saves/card_a`. 
You can also use card_b for the towns you want to visit.

If you are having issues with your controller/Steam Deck acting weird with inputs, try closing steam, or adding Nookery as a non-steam game. 

On iOS, see [INSTALLING_IOS.md](INSTALLING_IOS.md) to install the `.ipa` with iloader.

## Building and running for developers

See [BUILDING.md](BUILDING.md) for Windows, Linux, and macOS, [BUILDING_ANDROID.md](BUILDING_ANDROID.md) for Android, and [BUILDING_IOS.md](BUILDING_IOS.md) for iOS.
You can use `Nookery --help` to see available command line options after building.

## Data Folder

The data folder holds saves, `config.json`, `input.json`, `texture_pack/`,
and `nes_roms/`. Its default location is:

| Platform | Default data folder |
|---|---|
| Windows | The executable's folder |
| macOS | `~/Library/Application Support/Nookery/` |
| Linux | `~/.local/share/Nookery/` |
| Android | The app's internal files directory, exposed through its system documents provider |
| iOS | The app's Documents folder, visible in the Files app under **On My iPhone (or iPad) > Nookery** |

For android, you might need to use a different file browser app such as [Material Files](https://play.google.com/store/apps/details?id=me.zhanghai.android.files)
if you can't see internal files of Nookery.

On desktop, use Settings > Data to move game data to a custom folder.

## Save Data

Your main town is at `save/card_a/` in the data
folder. We support .gci files, you can just use your dolphin save if you are migrating. You can put multiple towns in `save/card_b/` to visit them in game.

## Features

- Native 64-bit Windows, Linux, macOS, Android and iOS support, with Vulkan, D3D12, D3D11 and Metal renderers via Aurora
- Online visits: talk to Porter at the station to open your gate, or to ride to a friend's town and see each other there
- Widescreen support
- Unlocked framerate
- Borderless acres
- Outdoor furniture: choose Place on anything that can stand in a room, shirts, fish and tools included. Tap A to turn it or switch it on, hold A to push, pull or turn it as indoors, B to pick it up
- Keyboard shortcuts for the pockets, the map, picking up, each tool and more, which you can change under Settings > Shortcuts
- Kick holes shut without a shovel
- Speech bubbles, pockets and town map in the style of New Horizons, under Settings > Video > Game Menu Style
- Dolphin HD texture pack support
- Full mouse support for walking, inventory and all of the overlays
- Keyboard support for typing letters
- Town flagpole beside the station: press A at it to fly one of your patterns
- Wear a shirt straight from the pockets menu, and carry bags of up to 99,000 Bells
- Town layout choice: Rover shows four maps on the train to a new town, and you pick one
- Controller support with hotplug, button remapping and stick deadzones
- Touch controls on Android/iOS, with a layout editor and vibration
- Built-in NES emulator that allows loading your own ROMs from the `nes_roms` folder
- Multiple towns in Card B so you can select where you want to visit easily
- Wardrobe storage: 160 slots per player, opened from any wardrobe, dresser or closet at home
- Ability to visit the island without a GBA
- Extended date support up to year 3000
- Custom UI
- Update checker for new releases
- Quality-of-life options: skipping Tom Nook's part-time job, fast text, single-player shop upgrades, optional Resetti, outdoor camera control, tool switch with D-pad and more!

## Credits

This project would not be possible without the work of the [ACreTeam](https://github.com/ACreTeam) decompilation team. Thanks to everyone who worked on that project.

Even though [Cuyler](https://github.com/Cuyler36) is already included in ACreTeam, his contributions go well beyond decompilation side. 
He gave me access to deluxe's code even though he had no reason to (the reason this port got so much QoL from deluxe mod!), 
and was always helpful whenever I had questions about how the game worked. It was a lot of fun working together,  
thanks man.

Also special thanks to [Encounter](https://github.com/encounter) for handling so much of the Aurora migration and their massive help, 
[Tom Lube](https://github.com/tomlube) for extensive private testing, [Aurora](https://github.com/encounter/aurora) developers,
[Dusklight](https://github.com/TwilitRealm/dusklight) team for both their help and advice,
and all [contributors](https://github.com/flyngmt/ACGC-PC-Port/graphs/contributors). This project couldn't get where it is without you.

Nookery icon and in game signs has been made by [Rainy Ram](https://bsky.app/profile/rainyr.am).

Old ACGC logo has been made by @YourPalFox.

Thanks to both of them, they are really talented and I would highly recommend checking them out.

And lastly, shoutout to Animal Crossing Modding Discord members for being such a chill community!

## AI Notice

This project had AI assistance during development (PC port code only).

## FAQ

See [FAQ](FAQ.md) for more info.

<br/>
<div align="center">
    <a href="https://github.com/encounter/aurora">
        <img src="assets/aurora-powered.png" alt="Powered by Aurora" width="800">
    </a>
</div>
