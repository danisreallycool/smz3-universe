# Co-op regression runs

Two or three headless ALttP clients play in one room of a real co-op server. In each scenario one player does
something the game would do (opens a chest, a door, takes a key, sets off an overworld event, gains rupees, marks the map),
the poll runs between the clients, and the checks read the other players' work RAM.

- `coopsim.c`: one client with no window. It runs the PC build's emulator and the real co-op code (`core/coop`), and takes
  commands on stdin, one per line (`run`, `poke`, `peek`, `state`, `seat`, `fields`, `answer`, `ping`, `coop`, `cave`,
  `mapshot`, ...). The comment on each command in the source says what it prints.
- `build.sh`: links coopsim against the objects of the Linux PC build. Run `make -C frontends/pc` first.
- `pair.py`: the scenarios and their checks.

## Running

```sh
make -C frontends/pc -j8
sh tools/coop/regress/build.sh
SMZ3_COOP_SERVER=http://<staging server> python3 tools/coop/regress/pair.py --lab ~/smz3-coop-lab/lo
python3 tools/coop/regress/pair.py --lab DIR --server URL chest_both three_seats   # only these scenarios
```

The lab folder holds the ROM (`base.sfc`, made from the player's own copy) and the `.state` files the scenarios load.
They come from a real game and never go into the repository. Screenshots and map pictures go to
`build/coop-regress/out`.

Point it at a staging server, not production. The server makes at most 30 rooms an hour for one address, and refused
tries count too. A full run uses about 42 rooms: run it in two halves (name the scenarios) with a restart in between.

## Two kinds of case

Most cases set the bits the game would set (a chest's bit in `$0402`, a door's in `$0400`) and check what the co-op code
makes of them. The `play_*` cases play instead: Link walks a path over the room's collision map (`$7F2000`) with the
pad and presses A, so the ROM opens the chest, spends the key or picks the item up itself, and the checks see what it
really did. They found what the others could not: the game takes a key frames before it marks the door, and the key
then went out with no cause, so two players opening one door spent two keys. And `leave` found one in the server: a
new player in a seat someone left got the log's events of that seat, took them for its own and skipped them.

## What is covered

| Scenario | Checks |
|---|---|
| chest_same_room | a chest opened in the room the partner stands in opens there at once |
| door_same_room, neighbour_door | a key door opens on the partner's side, live in the same room and saved in the next room |
| bomb_wall, blast_wall | a bomb wall and the big blast wall open in front of the partner, with the game's own routines |
| shutter_notice, room_event_notice, area_notice | what the client cannot draw live (a shutter, a room's event, the castle barrier) tells the partner to re-enter, once |
| bombed_entrance | an overworld entrance bombed by one is drawn open on the partner's screen |
| floor_item | an item lying on the floor (a small key in the lab's seed) goes away in the partner's room |
| key_taken_twice, key_spent_twice | a small key found or spent by both at once counts once (the server dedupes by cause) |
| overworld_event, overworld_areas | an area's event (desert, castle, Turtle Rock, Kakariko, Lake Hylia, Zora, 0x28) reaches the partner standing there |
| heart_piece | an overworld item taken by one is gone for the other |
| dungeon_items, pendants_crystals | big keys, maps, compasses, pendants and crystals are shared |
| chest_both, boss_both | both open the same chest, or beat the same boss, in the same frame: nothing is given twice |
| three_seats | three players: each one's checks reach the other two |
| quiet_catch_up, late_join | a player who stops polling, or joins late, gets everything once |
| rupees_shared, rupees_own | the room's rupee option |
| ping, where, where_cave | map marks, and each player's place in a dungeon, a house or a cave |
| cave_picture | a cave room is drawn for the map from memory; nothing is drawn outdoors |
| play_chest, play_chest_both | Link walks to the chest in his house and opens it: it opens for the partner, who is told; both opening it is no double give |
| play_key_door, play_key_door_both | Link walks into a key door with the room's key: it opens for the partner and the key is spent once, also when both open it |
| play_partner_door | the partner, with no key, walks through the door the other opened |
| play_floor_key | Link picks up a key lying on the floor: it goes away for the partner, who has the key too |
| play_dungeon_chest | Link slips between the holes of Skull Woods 0x58 to the Map Chest and opens it: it opens for the partner |
| play_key_chest_both | a small key in a chest (a copy of the ROM changed for it, made in the out folder): both open it, one key counts |
| restart | a player's game is closed and opened again from an older save: back in the room, it gets what was found meanwhile, once |
| away | a player stops polling: after 15 s the others no longer show them; back, they show again and get what was found |
| leave | a player leaves for good and a new one takes the seat: the new one starts with everything, the leaver's finds too |
| map_head | one player opens the game's world map: the partner's head is on it where the partner is, in the seat's colour |
| died | a player dies: the partner is told once |
| three_same_room | three in one room: a chest and a key door open live for the other two, one key count for all |
| three_key_spent | three open one key door at once with two keys in the room: one key is spent |
| three_notices | a map mark and a death reach both partners, each told once |
| three_map_heads | the game's world map shows both partners' heads, each at its place in its seat's colour |
| older_save | a player finds two chests, then the game is opened again from a save made before them: they come back from the room |

The game itself was checked frame by frame for the other keys: a key from a chest or from the floor comes in the
frame its bit is set, so it goes out with its cause.

Not covered yet: key blocks and keys in pots (no state with one), curtains (the lab has no state where Link stands free in a room with one; its only one is Agahnim's
cutscene, where co-op waits on purpose). Super Metroid has no co-op to test: co-op is offered in A Link to the Past
Randomizer only.
