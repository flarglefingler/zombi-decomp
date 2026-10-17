# Performance and memory

[README.md](README.md) has this folder's rules.

## The hold (decided 2026-10-15)

There's no performance or memory work while the port is being made faithful. Doing both at once ties our hands and pulls attention from accuracy. Correctness fixes that happen to make things faster are fine.

Live slowness seen during development isn't evidence of an engine problem. It was thermal throttling: a fanless MacBook Air running Claude and several agents at once.

## When it starts

- **Measure first.**
  - `ZD_CPU_PROFILE=1` reports the loop's and the game's CPU phases every 240 live frames ([../engine.md](../engine.md)).
  - The repeated-rebirth measurement in engine.md, "Repeated rebirth cost", is an example of the method.
  - Profile a real play session on a cool machine before changing anything.
- **Keep the faithful output.** An optimisation must leave every regression case identical ([../conventions.md](../conventions.md)). One that changes the output is a deviation, and it belongs behind the `enhanced` profile.
- **macOS Game Mode.** When the one ZOMBI executable ships as a real `.app` (CP19, part of the faithful port), its `Info.plist` sets `LSApplicationCategoryType` to `public.app-category.games`, so macOS can turn Game Mode on. This one comes before the milestone, with CP19.
