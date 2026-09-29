# Deviations from the original

Every intentional difference from the original game's behavior. See [fidelity.md](fidelity.md) for what qualifies.

| # | What changed | Evidence it's a bug | Where | Toggle |
|---|---|---|---|---|
| 1 | **Vignette restored.** The PC build's `LGT_vignette.PC.tdt` (the vignette 60+ render-parameter sets use, the Safe House's included) is blank: every DXT5 block is zero, so the vignette they ask for is a flat ~5% darkening. The engine uses `vignette_DA.tex`, the game's one non-blank vignette (used by `RDP_FrontGates`), in its place. This approximates the Wii U look (press screenshots show a strong vignette); the real Wii U texture isn't available. | Not a bug in the code: the texture was blanked in the PC data. The retail Wii U images show the effect | `render/metal/renderer.mm` (`RenderOptions::restoreVignette`, `isBlank`) | `ZD_PC_VIGNETTE=1` renders the PC build's blank vignette |
