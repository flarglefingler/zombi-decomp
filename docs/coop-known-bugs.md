# Co-op known bugs

Reported during the December 13, 2026 [playtest](coop-playtest.md) with a macOS host and a Windows guest over the internet. All eight issues are open.

## Session and saves

- [ ] **1. A disconnected player can't rejoin.** If a guest drops during a campaign, they can't get back into the running session.
- [ ] **2. Continuing a save loses the guest's survivor and inventory.** The host resumed normally. The guest returned as a different survivor with only a flashlight. Each player should keep their own survivor and items.

## Missions and pickups

- [ ] **3. The BOB objective stays active for the guest.** After the team collected the BOB, the guest still saw the collection objective and the green circle at the original pickup location. Both should clear for everyone.
- [ ] **4. The guest sometimes misses the Prepper Pad.** During the first safehouse mission, the guest sometimes failed to receive the pad. Having the host pick it up worked around the issue. Either player should be able to collect it for the team.

## Animation, audio and input

- [ ] **5. Other players see the Prepper Pad appear instantly.** Hold `C` with a weapon equipped. The local player puts the weapon away before drawing the pad. Other players see the pad immediately and its light points at the ceiling instead of forward.
- [ ] **6. Other players hear button presses while unbarring a door.** When someone tears planks off a wall or door, nearby players hear the repeated `E` prompt sound but miss the wood ripping and the survivor's grunts. Only the interacting player should hear the button feedback.
- [ ] **7. Pausing leaves the cursor locked.** Opening the pause menu should release the cursor. Resuming gameplay should capture it again.
- [ ] **8. An empty gun appears to fire for other players.** When a player tries to shoot with no ammo, they hear the expected click, but teammates see the gun fire. Teammates should hear the same click and see no shot. Whether the apparent shot deals damage is unknown.

## Suggested improvements

- For mid-game joins, spawn the joining player near an active teammate.
- When a save succeeds, announce it to everyone in chat.
