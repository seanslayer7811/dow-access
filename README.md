# DoW Access

Speaks the Dawn of War: Definitive Edition menus through NVDA (the Windows voice if NVDA is not running) and makes them usable from the keyboard. Version 0.1 covers the front-end menus and cutscenes. Matches are not covered yet.

## Keys (in menus)

- **Up / Down**: previous or next item. The list wraps. **Home / End**: first or last item. **Tab / Shift+Tab**: also next or previous.
- **Enter or Space**: press the item (the mod clicks it for you).
- **Lists and combo boxes** (the skirmish map list, race, team, colour, team mode): Enter opens it. Up, Down, Page Up, Page Down, Home and End move through the rows, Enter picks one, Escape closes it without changing anything.
- **F1**: the item's description (the game's tooltip).
- **F2**: read all the text on the screen. **F3**: say the screen name and the current item again.
- **Ctrl+F12**: write everything the mod sees to the log (for fixing problems).

What is spoken:
- The screen name when it changes, then the item. Dialogs (Quit, the tutorial question) read their message first.
- Each item: its label, its value (check boxes, combo boxes, lists), its role, "unavailable" when greyed out, and "3 of 9".
- A screen starts on its main menu (Campaign on the main menu, the map list on Skirmish), or where you were last time.
- When a click opens new items on the same screen, the focus moves to the first new one. A panel drawn over the screen (Game Options) is read on its own while it is open, and closing it brings you back to the button that opened it.
- Items are read group by group: a column of options, then the next column.

## Options

The Options screen (from the main menu or the game menu) lists one item per setting: "Window, OFF", "Texture Detail, HIGH", "Ambient Volume, 95 percent, slider", "Resolution, 3840x2160, combo box". The page tabs come first: "Graphics, selected, tab", "Sound, tab", "Gameplay, tab" (Enter switches page).
- **Up / Down**: the settings. **Enter**: its choices ("Texture Detail, 3 choices. HIGH, 1 of 3, current"). **Up / Down** pick, **Enter** sets it and the setting is said again as it is now, **Escape** leaves it unchanged.
- Sliders (volumes) offer 0 to 100 percent in steps of ten; the percent is where the slider's knob sits along its bar, as a sighted player sees it.
- A row's test button reads as "Ambient Volume, test". **Accept!** keeps the changes, **Back** discards them (the game asks to confirm).

## Skirmish

1. Main menu, **Skirmish**. You start on the **Maps** list: Enter, pick a map with the arrows, Enter. Then **Accept!**.
2. The player slots: moving into a slot says whose it is ("Player 1, seanslayer1187", "Player 2"). Each slot has **Race**, **Colour**, **Ready**, **Army Painter**, and for the other slots **Player type** (Computer or Closed). **Team mode** and the **Auto teams** buttons follow.
3. **Game Options** opens the options panel: **AI difficulty** (Easy, Standard, Hard, Harder, Insane), Starting resources, Lock teams, Enable cheats, Starting location, Game speed, Resource Sharing, Resource Rate, Disable Flyers, then the win conditions as check boxes (Annihilate, Assassinate, Control Area, Destroy HQ, Economic Victory, Game Timer, Take and Hold, Sudden Death), then **Close** and **Reset**.
4. **F2** on the setup screen reads the map, its description and the chosen options. **Start Game** starts the match.

## Scanner (in a match)

- **Ctrl+Page Down / Ctrl+Page Up**: next or previous category, with how many it found ("Resources, 11"). Categories with nothing in them are skipped.
- **Shift+Page Down / Shift+Page Up**: the category's subcategories, with how many each has ("Infantry, 2"), and "All" to go back to everything. Only subcategories with something in them are offered; with just one you hear "Buildings, only Headquarters".
  - Units (and the units among Enemies): Infantry, Heavy infantry, Commanders, Vehicles, Aircraft, Monsters, Builders, Other units. These come from the game's own armour types (type_armour: tp_infantry_*, tp_infantry_heavy_*, tp_commander, tp_vehicle_*, tp_air_*, tp_monster_*); builders wear infantry armour, so they are known by name (Servitors, Heretics, Gretchin, Bonesingers, Enginseers, Builder Scarabs, Earth Caste builders, Slaves).
  - Buildings: Headquarters, Production (barracks, portals, vehicle buildings: anything that makes units), Research (armouries, shrines, temples, add-on and tech buildings), Power (generators), Defenses (turrets, mines, support platforms), Listening posts, Other. Sorted from every race's structure list in the game's data.
  - Resources: Strategic points, Critical locations, Relics. Enemies: Buildings plus the unit kinds above.
- **Ctrl+1 to Ctrl+0** right after picking one of your units or buildings: that one goes in the group ("Group 5 set: Scout Marine Squad, 2 models"). Without a pick, the group takes what is selected, as in the game.
- **Page Down / Page Up**: the next or previous result, from closest to farthest from your main base (your HQ, or your starting position if the HQ is gone). For example "Strategic point, unclaimed, 30 east, 1 of 11". At the ends you hear "closest" or "farthest". The list is made again on the first Page key after 3 seconds, so owners stay current.
- **End**: move the camera to the result and put the mouse in the middle of the screen, right over it.

Categories:
- **Resources**: strategic points, critical locations and relics, with their owner (yours, allied, enemy or unclaimed) and "built on" when a listening post stands on one.
- **Buildings**: every player's buildings (an enemy's only while you can see it), with "building 40 percent" while one goes up and its health when damaged.
- **Units**: every player's squads (an enemy's only while you can see any of it), with how many models and its health when hurt. End finds a squad where it is now, even after it moved.
- **Enemies**: enemy buildings and squads together, only what you can see right now. Buildings say "building", and both say their health when damaged.

## Resources (in a match)

**Ctrl+F2**: your resources as the game's resource bar shows them: "Requisition 1061, plus 20. Power 100, plus 0". The "plus" figure is the income the bar shows next to each amount.
**Ctrl+F4**: your unit caps from the same bar: "Squads 1 of 10. Vehicles 0 of 0". Races with resources of their own get them read too, because the mod reads whichever parts of the bar the game shows for your race: Orks "Ork resource 15, plus 13" and "Ork cap" (the game's name for their unit cap), Dark Eldar "Soul essence 50", Sisters of Battle faith.

Tested in matches as all nine races (Space Marines, Chaos, Orks, Eldar, Dark Eldar, Imperial Guard, Tau, Necrons, Sisters of Battle): resources, the HQ's menu, the builder's menu and its build sub-menu. Necrons have only power, so Ctrl+F2 says just that; Sisters add faith.

F2 alone stays the game's: in its classic keys it is the Stand Ground stance (in the modern keys, idle military units). Every F key is used by one of the game's key sets, and Insert is usually the NVDA key, so the mod uses Ctrl+F2, which no key set uses.

Note on [ and ]: the game's modern key set uses them for two Dark Eldar abilities. With the classic keys (the default) they are free.

## Enter: actions and orders (in a match)

Enter works on what you used last:
- **Your selection**, after you selected with the game's group keys **1 to 0**, its cycle keys (Comma, Period, Home, Tab), **[**, or **Ctrl+F3**: Enter opens the actions of what is selected ("2 Scout Marine Squad. Move, shortcut M, 1 of 10").
- **The scanner's result**, after Page Up / Page Down / End, as below.

A menu speaks its first entry at once (about a fifth of a second) and reads the rest while you listen; moving past what is read so far says "Reading". Enter on an entry while the rest is still being read uses it straight away. A menu closes by itself when the selection changes some other way (a click, a group key), so it never acts on units it was not opened for.

Pick something with the scanner, then press **Enter**:
- **Your unit or building** (Buildings or Units category): it is selected and its actions open as a menu, for example the Stronghold: "Servitor, 75 requisition, shortcut B", "Scout Marine Squad", "Chaplain, ... Requires: Monastery (HQ Add-on), unavailable", research, Squad Cap Increase, Set Rally Point; a squad: Move, Stop, Attack Move, stances, "Add More Squad Members (2 available), 45 requisition", weapon upgrades.
- **A strategic point, relic or critical location** (Resources category): the point's own options first, then your selection's orders ("Space Marine Squad orders: Move here, the default order", Move, Stop ...), each given on the point.
  - Not yours: "Capture, with your selection", or, with nothing selected (or only builders, which cannot capture), "Capture, with your nearest squad". On an enemy point with a building on it: "Attack the enemy building on it".
  - Yours: the buildings that go on points, for example "Build Listening Post, 100 requisition, by Servitor, 30 away". Enter sends your **nearest builder** (selected or not) to build it there; you hear "Servitor is going to build Listening Post on the strategic point", and what you had selected is selected again. "Already built on" and "No builder to build here" say why there is nothing to build.
  - The first time for each kind of builder the entry is "Build here, with Servitor": the mod opens the builder's build menus, reads which buildings the game's help says go on points ("Place on Strategic Points and Relics"), says "Learned" and opens the menu again with them. It remembers them in `points.txt` for later games.
- **Your units standing on a point** (Enter on them in the Units category, or after selecting them with 1 to 0 and the like): the same point options come first ("Space Marine Squad, on an unclaimed strategic point. Capture, with your selection"), then the squad's own orders ("Space Marine Squad orders: Move ...").
- **Anything else** (an enemy, an allied unit) while you have units selected: the orders you can give there. First the default order, the game's right click: "Attack" on an enemy, "Move here" otherwise. Then your selection's own commands, each given on that target.

With a builder selected (any race), its **build menu comes first** among its orders ("Servitor. Build Buildings, shortcut B, 1 of 4"), after a strategic point's options when it stands on one. The mod finds the button by its help ("access the build menu") and remembers it for that kind of builder in `buildslots.txt`.

Each entry says what it does right after its name, from the game's own tooltip, then its cost and shortcut: "Armory. Allows weapon upgrades on Space Marine, Scout, and Terminator squads. Allows Building: Heavy Bolter Turret, Monastery add-on (HQ upgrade). Contains research to improve infantry squads and Sergeants. 175 requisition, 50 power, shortcut R, 5 of 12". This holds for buildings, units, research, upgrades, abilities and stances of every race. Tooltips that only explain the mouse ("Left-click on this button and then ...", as for Move or Stop) are left out; **F1** reads any entry's whole tooltip.

In a menu: **Up / Down** (wraps), **Home / End**, **Enter** to use it, **F1** its description, **F3** repeat, **Escape** to close. Page Up / Page Down close it and go back to the scanner.
- Pressing an action that opens more (a builder's **Build Buildings**, a page button) opens that as a sub-menu, with the game's own **Back** in it.
- Pressing one that needs a place or a target (a building to place, Move, Attack, an ability): in an orders menu it is put on the target at once (Servitor, Enter on your strategic point, Build Buildings, Listening Post builds it on the point). From your own menu the mod says "Pick a place with the scanner and press Enter"; Escape cancels (with the game's own Back button, so the pause menu does not open).
- **Placing a building**: when a building waits to be placed (from a menu here, or the game's own keys), **Ctrl+Down** / **Ctrl+Up** go through the clear spots in your bases, nearest your main base first: the camera goes there and the mouse to the middle of the screen, so the building's ghost stands on it ("Spot 3 of 18, 24 north east"). **Enter** or **[** places it: "Placed", or "Can't place it here". Escape cancels the placement without opening the pause menu, also when it was started with the game's own keys. The spots are the ones the game itself would take (a green ghost): the mod asks the game's own placement check about spots around each of your buildings, for the building you are placing, so it is right for every race, building size and base. A spot that has filled up since (a unit standing there) is skipped. Enter on a scanner result still places it there, as before.
- After a press the mod waits for the game to answer (up to a second on a busy map) before reading the new menu. If the game's panel no longer matches the menu you are in (it answered late, or you used a game key such as Tab), Enter presses nothing: you hear "Menu changed" and the current menu is read again.
- Ctrl+F2 reads the campaign's resource bar as well as the skirmish one.
- An entry you cannot use now says why, worked out from what you have at that moment: the game's own requirement ("Requires: Monastery (HQ Add-on)"), what it costs beyond your resources ("needs 92 more requisition; needs 60 more power"; also Ork resource, soul essence, faith), and a full cap ("squad cap full, 10 of 10", "vehicle cap full", "Ork cap full"). For example "Monastery (HQ Add-on), 300 requisition, 125 power, shortcut U, unavailable: Requires: Chapel-Barracks or Armory; needs 92 more requisition; needs 60 more power". Enter on it says "Can't use ..." with the reasons instead of pressing it. Anything greyed out for a reason the game does not show (a full build queue, for one) is "unavailable: not available now".
- Production and research are queued; the queue shows as "Building now: ..." and "Queued: ..." (pressing one cancels it, as in the game).
- While the mod gives an order, the scanner keys wait ("One moment"); Escape stops it.

The menus come from the game itself: the mod points at each button of the command panel and reads the help the game shows for it (name, cost, shortcut, what it requires), so they are right for every race and every unit. Units are selected the way mission scripts select them (W40k_SelectSGroup / W40k_SelectEGroup), not by a click that could miss.

Fog of war: an order on an enemy is given only while you can see it; otherwise you hear "is not visible any more". The scanner itself never lists enemies you cannot see.

Enter goes to the game (chat) only when nothing is selected and nothing is picked in the scanner.

## Select all army (in a match)

**Ctrl+F3**: selects every squad you have except your builders, then says it: "Army, 2 squads: 2 Scout Marine Squad". With only builders: "No army units, only builders". The game itself has no key for this (Comma only cycles military units one at a time); Ctrl+F3 is in none of its key sets.

Builders are recognised by their blueprints from the game's data, for every race: Servitors (Space Marines, Sisters), Heretics (Chaos), Gretchin (Orks), Bonesingers (Eldar), Enginseers (Imperial Guard), Builder Scarabs (Necrons; their combat scarabs count as army), Earth Caste builders (Tau), Slaves (Dark Eldar).

## Control groups (in a match)

The game's own group keys, with speech:
- **Ctrl+1 to Ctrl+0**: put what is selected in that group. The mod says what went in: "Group 2 set: 2 Scout Marine Squad".
- **1 to 0**: select that group: "Group 2: 2 Scout Marine Squad", or "Group 5: Nothing selected" for an empty one. Enter then opens the group's actions.

## Mouse and selection (in a match)

- **[**: left click where the mouse is. **]**: right click where the mouse is. With End this selects what the scanner found ([) or sends your selection there (]).
- Whatever you select is said: "Servitor", "2 Tactical Marine Squad, Force Commander", or "Nothing selected". The name comes from the game's selection panel, and the scanner uses the same names once a kind has been selected on its own once (until then it says the blueprint name, such as "Space marine servitor"). Learned names are kept in `%LOCALAPPDATA%\DoW Access\names.txt`, so they carry over to later games.

Fog of war: the mod never changes the game's fog (it calls no FOW function), and the scanner tells you only what the game shows you. Lists that can hold enemies (Buildings, Units, Enemies) are made again on every key press, so an enemy that slips back into the fog is gone from them at once; tested in a match with scouts walking up to an enemy base and then being lost there. Strategic points, critical locations and relics are on the map for everyone, so they are always listed with their owner; "built on" is said for an enemy point only while you can see it. Enemy buildings and squads are listed only while you can see them, and enemy squads that are infiltrated are left out (the game hides them unless detected, and the mod cannot tell when they are). End on an enemy that has gone back into the fog moves the camera to where it was last seen and says so.

Loading a match: "Loading" with each team and its players. When it is done, "Loading complete, Start Mission": press Enter. Then "Match started".

Directions are as the screen shows them: north is up on the screen. The camera is turned, so the mod measures it: when you change category or press End, the mouse jumps right and up for a moment while the mod asks the game which ground is under it. Distances are in game units from your main base.

How it works: the mod runs the game's own mission script functions (SCAR: World_GetStrategicPoints, Player_GetStrategicPoints, Entity_GetPosition, Camera_FocusOnTargetPos, Misc_GetMouseOnTerrain) in the SCAR Lua state, found the way the console's Scar_DoString finds it. This needs the W40k.exe build the mod was made for; another build turns the scanner off (the log says so).

## Settings (Ctrl+F1, anywhere)

**Ctrl+F1** opens the mod's settings, in the menus or in a match:
- **Speech speed**: 50 to 300 percent of NVDA's own speed (100 leaves it as NVDA has it).
- **Speech volume**: 10 to 100 percent of NVDA's own volume.
- **Descriptions in menus**: full (the whole tooltip after each entry's name), short (its first sentence) or off.

**Up / Down** pick a setting, **Left / Right** change it at once (a speed or volume is heard at that speed or volume), **Enter** lists its choices (Up / Down, Enter sets it, Escape leaves it as it was), **Escape** or **Ctrl+F1** closes. Settings are kept in `settings.txt`. The speed and volume go to NVDA as speech markup (NVDA 2024.1 or later; with an older NVDA they are left out), and to the Windows voice when NVDA is not running. Ctrl+F1 is free in the classic and modern key sets; the grid key set uses it for Unload, which the mod then takes over.

## Cutscenes

**Escape** skips a movie (the game's own skip). **Enter** and **Space** do the same.

## Install

Build with `build.cmd` (Visual Studio 2022 Build Tools, x64), then run `install.ps1` with the game closed. `install.ps1 -Uninstall` removes the mod.

Logs, in `%LOCALAPPDATA%\DoW Access\`:
- `activity.log`: what happened in your last session, with the clock time. Every key you pressed (`KEY Ctrl+Page Down`), everything the mod said (`SAID ...`), what the mod did for you (`MOD ORDER ...`, `MOD POINT BUILD ...`, screens) and every error (`ERROR ...`). The two sessions before are kept as `activity-previous.log` and `activity-previous2.log`.
- `dowaccess.log`: the full development log (screen dumps, what each command button's help says, SCAR errors).

## How it works

- `dsound.dll` in the game folder is a proxy the game loads by itself (seInterface.dll imports DirectSoundCreate8). Every DirectSound call goes on to the system's dsound.dll.
- The menus are `.screen` files built into widget trees by `UserInterface.dll`, which exports its classes. The mod walks the active screens from `UI::ScreenManager::i()` and reads each widget's name, rectangle, state and extensions (children, text, button, check box, edit, list, combo box) through the exported `Widget::QI`. Offsets are documented at the top of `src/dowaccess.cpp`.
- Clicks are real mouse clicks at the item's position. UI coordinates run 0 to 1 over a 4:3 area centred in the window.
- List rows are picked with the exported `TextListBox::SelectItem`, which fires the same event as a click, so rows scrolled out of view work too.
- Keys are read with a message hook on the game's window thread, and the mod's work runs on a timer on that thread.

`tools\pe64.py` disassembles the game's DLLs (`exp`, `dis`, `str`, `imp`).

Development aid: `tools\drive.ps1 "focus skirmish" "key enter" "wait 1500"` writes `%LOCALAPPDATA%\DoW Access\cmd.txt`, which the mod reads and deletes. Its commands (`key`, `wait`, `focus`, `dump`) run in the game, and the script prints what the mod said meanwhile.
