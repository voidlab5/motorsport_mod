# Optional LARP patch

The mod works without this. With it, LARP keeps the mod's keys away from the game while you drive and while a menu is open.

`host-overlay-v2-rc3.patch` applies to LARP commit `5b93652c714aeb6d8fda39e1b26be3501d85e054` (v1.4-rc.3). Apply it to that source and build LARP as its own instructions describe:

```powershell
git apply host-overlay-v2-rc3.patch
```

```powershell
cargo build --locked --release -p larp
```

LARP is licensed under the GNU GPL version 3, and so is this patch.
