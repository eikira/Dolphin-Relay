# Using Dolphin-Relay

## Players: how to join

Dolphin **2609b** (the same version as the relay) and the same game file as the others.
`Tools > Start NetPlay > Connect`, connection type **Direct Connection**, the relay's IP, port **2626**.

## Running a session

1. Put games in the games folder (Linux: `/home/dolphin/games`, Windows: `Dolphin-Relay\games`
   in your user folder) and press **Rescan**. **Games Folder** picks another one.
2. Double-click a game to select it.
3. Wait for players. **Copy IP** copies the public address to send to them.
4. **Start Game**.

| Control | What it does |
|---|---|
| Stop Game | Everyone returns to the lobby, with a chat message |
| Select Game (while running) | Stops the game and announces the new one |
| Close Room / Restart Relay | Disconnects everyone |
| Kick, Lock room | Remove a player, stop new players joining |
| Buffer | Higher: fewer stutters, more input delay |
| List in server browser | Off by default. The password only hides the address in the public list |
| Open Log File | The log to send when something goes wrong |

Name, port and server list settings can only be changed while the room is closed.
Nobody can join while a game is running.

## Controllers

Joiners automatically get a free **GameCube** port. Wii Remotes are assigned by hand in the
**Wii Remote** row. A fifth person watches. If a player with a controller drops out during a game,
the game ends for everyone and the room stays open.

## Saves

**The relay does not keep game progress.** Every game starts from the save stored on the relay,
or from a blank one. Anything unlocked or won during a session is gone when the game ends.
Players' own saves are not touched (Dolphin puts the received copy in `WiiNetPlayTemp` /
`GC\NetPlayTemp`).

To play with everything unlocked:

- **Wii:** in Dolphin, right-click the game, **Export Wii Save**. The `data.bin` is at the bottom of
  the folders it creates. Select the game in the relay, **Import Save**.
- **GameCube:** **Import Save** with the `.gci` file.

The save must be from the same region of the game. **Open Saves Folder** opens the folder of the
selected game; click the empty part of the list to unselect and open the main saves folder.

## Cheats and settings

- Action Replay and Gecko cheats are switched off for everyone.
- Game **patches** (game properties, "Patches" tab) are not affected by that switch. One player's
  patch only changes that player's game and can cause a **desync**. Untick patches if you see one.
- The relay decides the Wii system settings for everyone: PAL60 on, widescreen on, Dolphin's default
  language. There is no switch for these yet.
- A slow PC slows the game for everybody.
