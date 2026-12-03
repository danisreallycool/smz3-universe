Changes on main since v0.17.2, for the next release's notes. Not built or tested together yet.

### Co-op

- Android, single screen: in a co-op run the game no longer stops while the tracker is open over it, so the partners
  go on.
- Partners are drawn by the app over the game on PC, the web, Android and 3DS, all of them at once, each with their
  own sprite, mail, gloves, sword and shield. Until now the game drew one partner a frame in your own colours.
- Each player picks a tunic colour (the sprite's own or one of 15) in Options; you and your partners see it.
- The RUN tab lists the co-op players one row each on PC, Android and 3DS: their Link in their tunic, the tunic's
  colour, their name, "you" or "away" and where they are: the dungeon, the Super Metroid area or the overworld screen
  ("Kakariko", "Link's House (inside)" for a house or cave, by the door they went in). The screens' names come from
  zelda3's table. On Android, tapping a row shows that player in the middle of the mini map for a few seconds.
- The co-op room is now a waiting room on PC, Android and 3DS. Each player has a card with their Link sprite, name,
  tunic and READY. You pick your Link and tunic in the room, and the run is made with that sprite, so partners see it
  in the game. Players press Ready. The host can start before everyone is ready after a warning, and those not ready
  play with the look they have. A player who joins a run already going picks a look and presses Ready to come in.
  Each card shows the player's Link in their tunic colour, and the Tunic row shows the colour. The host has no Ready:
  only Start co-op, with how many of the others are ready.
- The partners in your world show on A Link to the Past's world map as Link's head in their colour, with their name
  above it. Those inside a house, cave or dungeon show at the entrance they used, and a partner who has not been
  outdoors yet shows at the door of Link's house (or the sanctuary). The heads come in with the map, not over the
  fade to black. Every player needs this version, since the
  position the games send each other changed.
- Names over the partners' heads, and your own name shown to them. Both can be turned off. Partners standing side
  by side get their names one above the other instead of on top of each other.
- What partners use or throw (arrows, boomerang, bombs, hookshot and the like) is drawn too.
- Partners' sounds play when they are near you, panned to where they stand. Can be turned off.
- Bushes, rocks, grass, dug ground and graves a partner changes on the overworld change for you too, and dungeon
  torches a partner lights stay lit for you while their timer runs.
- Race mode: Share progress Off when making a co-op room. Each run keeps its own items, keys and chests; players only
  see each other.
- PC: Discord activity (Options, off by default) shows the co-op run on your Discord profile, with the room code or
  without it.
- The server needs this version's relay and sprite endpoint for any of the above online.

### Fixes

- 3DS co-op: the others now see the 3DS player. The 3DS never managed to send its Link to the room: RetroAchievements,
  which came with the 3DS emulator, opened the app's connection first with room for 4 KB of upload, and Link takes about
  38 KB. RetroAchievements is now off on the 3DS.
- 3DS co-op: the 3DS player is sent with their sprite. The 3DS emulator ends its frame after the game has cleared its
  sprite list for the next one, so the 3DS sent a Link with no pieces; it now reads Link, the objects and the camera as
  they were when the picture was finished.
- PC: co-op could crash when partners were on screen. The picture's size was read before it was set, so the partners
  were drawn far outside the picture; the save RAM's size had the same fault.
- 3DS: a run played again after closing the app no longer stutters every ten seconds. The app read the run's file from
  the SD card every ten seconds to keep its play time, and looked for its debug files on the card while the run's file
  was being written, each a stop of 45 to 75 ms; it now reads the run's file once a run and leaves the card alone while
  it writes.
- 3DS: the menu's corner, the daily and world goal cards and the bottom screen's ladder say Connecting, not Offline,
  while the first answers are on their way; a failed answer in the app's first 25 seconds (the console still joining
  its network) is asked again every two seconds.
- The game carousel's first turn is animated on every platform; a slow frame (the 3DS loading the cards' pictures)
  ended it at once.

- Co-op on the 3DS: the 3DS now joins the room's live channel, so partners walk around a 3DS game and the 3DS player
  walks around the others'. Until now the 3DS asked for the channel the wrong way and the server refused it.
- Co-op: an event a partner opened on the overworld that changed many cells at once could scramble the partners' heads
  on the game's world map (X).
