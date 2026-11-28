# Buttons on every platform

Which button does each race and menu action on every version, where they differ, and the one map they should all
follow. The PC column covers the PC builds, the web build at smz3.com/play (the same code) and the Linux
handhelds. The Android column covers the Lemuroid build (`patches/lemuroid-tracker.patch`) on phones, the Retroid and the
AYN Thor. The 3DS column covers `patches/snes9x_3ds-smz3.patch`.

The PC pad names are SDL's, which are positions on an Xbox pad: A is the bottom button and B the right one. On the
Linux handhelds whose buttons SDL reports by their printed Nintendo letters (Knulli, ROCKNIX's virtual pad), the prompts
show the printed letter.

## As built

PC as of this change; Android and the 3DS as their patches are now.

| Action | PC keyboard (and web) | PC pad, one window | PC pad, two screens (RG DS) | Android | 3DS |
|---|---|---|---|---|---|
| Open the leave box | Esc | Select + Start; Guide on a one-stick pad (RG 40XXV) | Select + Start; the CONFIG tab's "Back to main menu" (tap twice) leaves without the box | Select + Start, or Back | "Leave the race" in the game menu (the touch pause icon, or a bound ZL/ZR) |
| Leave box: leave / stay | Enter / Esc | A / B | A / B | The highlighted row (A; it opens on stay), B stays | A yes / B no |
| Ask to pause | P in the leave box; F4 or the button in the CHAT tab | Y (or X) in the leave box; Y in the CHAT tab | Y (or X) in the leave box; the CHAT tab's button (touch) | Y (or the row) in the leave box; Y or the button in the CHAT tab | The "Ask to pause" row of the game menu |
| Pause length | Left / Right amount, Up / Down unit, Enter asks, Esc cancels; mouse on the picker's buttons | D-pad Left / Right amount, Up / Down or L / R unit, A or Start asks, B cancels | Same as one window | Left / Right amount, Up / Down unit, A or Start asks, B cancels; touch on its rows | Left / Right (or touch the arrows) through 1, 3, 8, 24, 48, 72, 168 hours, A asks, B cancels |
| Vote yes / no | Enter / Esc | A / B | A / B | A / B, nothing highlighted at first; Up / Down light the rows | A / B, or touch |
| Take back a pause asked | Esc | B | B | A or B on the wait box | B, or touch |
| Open / close the tracker | Tab, Esc closes | R3; L3 on a one-stick pad | Always on the bottom screen | R3 alone, L3 on a one-stick pad (single screen); always on the bottom screen on the Thor | Always on the bottom screen |
| Switch tracker tab | Q / W (or E), Left / Right | L / R | Touch | L1 / R1 in the landscape overlay, touch elsewhere | Touch |
| Chat: send a phrase | Enter (an empty line sends the phrase picked) | A, D-pad Left / Right picks | Touch | Touch; A, Left / Right picks in the landscape overlay | Touch |
| Chat: type | Typing in the CHAT tab | Not offered | Not offered | The system keyboard | The drawn keyboard on the bottom screen |
| Chat: mute a player | Up / Down picks, F2 | D-pad Up / Down, X | Touch | Touch; Up / Down, X in the landscape overlay | Touch |
| Chat on / off | F3, or the button | Select, or the button | Touch | Touch; Select in the landscape overlay | Touch |
| Save / load state (runs that allow it) | F5 / F7, F6 / F8 slot | Select + R / Select + L, Select + Left / Right slot | L2 + Start / L2 + Select, L2 + R1 slot | L2 + Start / L2 + Select | The game menu, the RUN tab's bar, or a bound ZL/ZR |
| Mute the sound | None | None | None | Lemuroid's menu (L3 + R3), outside races | The game menu |
| Settings | O with the tracker open, F1 on the run list | Start with the tracker open | The CONFIG tab | The CONFIG tab; Lemuroid's menu (L3 + R3) outside races | The game menu |
| Result card: ladder or keep playing / main menu | Enter / Esc | A / B | A / B | A / B, or touch | A / B, or touch |

## Where they differ

- L3: Until this change L3 opened the leave box on PC with a two-stick pad, but did nothing on Android, where L3 + R3
  opens Lemuroid's menu. A two-stick Android handheld (Retroid) and a two-stick Linux handheld therefore behaved
  differently, and a stick pressed by accident during a race opened the box, which stops the player's own game.
- Ask to pause: PC and Android take Y in the leave box and the CHAT tab; the 3DS has a row of the game menu.
- Pause length: PC and Android take minutes, hours or days. The 3DS still offers the fixed list of 1 to 168 hours.
- Leave box default: Android opens it on the stay row because A and B swap places on Nintendo-layout handhelds. On
  PC, A leaves the race at once.
- Chat on / off: It was Y on PC, which now asks to pause, as in the leave box. Android takes Select in the landscape
  overlay and touch elsewhere; the 3DS uses touch.
- Lemuroid's menu on Android: L3 + R3 (or Guide) opens it outside races, with the mute and its settings. In a race it
  stays shut, as it would stop the player's game and offers states a race forbids, and its toast is not shown.
- Save and load state: The one-window PC pad uses Select + R / L, while PC with two screens and Android use L2 +
  Start / Select. On one-window PC, L2 is rewind.
- Waiting on the 3DS: While a race waits for its start or is frozen by a vote, every button is ignored, so only the
  touch pause icon opens the menu.
- Web: It is the PC code, but a browser in full screen keeps Esc to leave full screen, and F1 and F5 may belong to the
  browser. A web player in full screen needs the pad, or the box's own buttons.

## One map for every platform

| Action | Pad | Keyboard | Touch |
|---|---|---|---|
| Open the leave box | Select + Start (plus the system's own Back or menu button) | Esc | The CONFIG tab's leave button |
| Leave box | A leaves, B stays, Y asks to pause | Enter, Esc, P | Its rows |
| Pause length | Left / Right amount, Up / Down unit (minutes, hours, days), A or Start asks, B cancels | Arrows, Enter, Esc | Its buttons |
| Vote | A yes, B no, nothing highlighted at first | Enter, Esc | Its buttons |
| Take back | B | Esc | Its button |
| Tracker | R3, or L3 on a pad with one stick; nothing on L3 otherwise | Tab | Always shown on a second screen |
| Tracker tabs | L / R | Q / W | The tab row |
| CHAT tab | A sends the phrase, Left / Right picks it, Up / Down picks a player, X mutes, Select turns chat on or off, Y asks to pause | Typing, Enter, F2 mute, F3 chat on or off, F4 asks to pause | The phrase, mute, chat and pause buttons |
| Save / load state | L2 + Start / L2 + Select | F5 / F7 | The RUN tab's bar where there is one |
| Settings | Start with the tracker open | O with the tracker open | The CONFIG tab |

### Applied on PC

- The leave box opens with Select + Start in one window too. L3 no longer leaves on a two-stick pad by default, and a
  pad with one stick keeps its menu button as well. A pad.cfg saved before this keeps its own buttons.
- In a race the leave box only closes on its answers (A, B, Y or X, the leave button), so a stray button doesn't drop the
  pause asked.
- The CHAT tab has Y (F4, or the button) to ask to pause, and chat on or off moved to Select.
- The pause picker takes minutes, hours or days.

### Applied on Android

- Select + Start opens the leave box in a race, beside Back. Y in it asks to pause; A takes the highlighted row, which
  is the stay row at first.
- The vote box opens with nothing highlighted, and the pause picker takes minutes, hours or days.
- R3 is the tracker button, L3 only on a pad with no right stick. "Back to the game" on the Thor's tracker screen moved
  from L3 to R3 (a button saved before keeps its own).
- The CHAT tab in the landscape overlay takes A, Left / Right, Up / Down, X, Select and Y.

### Left for later

- Save and load state on one-window PC: They stay on Select + R / L, because L2 is rewind there. Moving them to L2 +
  Start / Select needs rewind on another button first.
- Android: A in the leave box takes the highlighted row (stay at first) rather than leaving at once, for the
  Nintendo-layout handhelds where A and B swap places.
- The 3DS: its patch still needs Y for the pause, a vote box with nothing highlighted, the minutes, hours or days
  picker, and buttons that act while it waits.
