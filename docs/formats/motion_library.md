# MOTION's library: step, solver, collision, queries

The rigid-body library inside ZOMBI.exe (`0x87xxxx`–`0x95xxxx`) that "Physics Main World" and "Physics Zde World" run on. The `.mtn` format, the engine's layer above the library (entities, bodies, effectors, the bones), the ragdolls and the implementation plan are in [motion.md](motion.md); the character collision (COB / DYN), which doesn't use this library, is in [physics.md](physics.md).

**Conventions.** [V] read in the code or the bytes, [I] inferred, with the reason. Addresses are ZOMBI.exe's. `mot_*` names are proposed for the library's functions, `zd_*` for the engine's (none applied in Ghidra). "Body" here is the library's rigid body (`0x8801F0`) or static body (`0x878D90`), not the engine's wrapper.

## 1. Summary

- **In-house** [V]: the library is LyN's own "Motion" module (`0x882020`, "Motion worker thread", also "MotionGpu" and a GPU cloth module, `ClothGpuSolver64…512`). No string, class or symbol of Havok, PhysX, Bullet, ODE or another middleware is in the exe; the only third-party text near the physics, "jrs@cs.berkeley.edu" (`0xC94B90`), is Shewchuk's Triangle (the navmesh's mesher).
- **The step** [V `0x877990`]: collide (broadphase refit, pairs, narrowphase), then solve: islands, each a sequential-impulse (PGS) solve of contact and joint rows, **8 velocity iterations** and no position iterations, Baumgarte 0.1 on contacts with 0.01 m allowed penetration, a hard-coded 0.4 on joints; semi-implicit Euler (gravity and damping into the velocities, the solve, then the positions); bodies sleep after 0.5 s under 0.5 m/s and 0.5 rad/s, whole islands at once. The engine calls it twice a frame with h = min(frame dt, 1/15) / 2 and gravity (0, 0, −20) ([motion.md](motion.md) 3).
- **Contacts**: friction μ = √(μA·μB), restitution max(eA, eB); a manifold of several points gets one "patch" friction block (two tangents and a twist on a circle); only the normal impulses are warm-started. A CCD pre-pass adds temporary contacts for fast small spheres, boxes and capsules.
- **Joints**: point-to-point, hinge (limits, motor), spherical (elliptical cone, twist, an orientation motor), 6-DOF, and the library's own callback and CCD constraints. The shipped `.mtn` use only spherical (78) and hinge (17).
- **Deterministic by design** [V structure; I conclusion]: the narrowphase's output is sorted by body ids, each island is solved alone with its own scratch memory. A single-threaded port solving the islands in the island manager's order gives the same result if it keeps MSVC's `qsort`, the CRT's `powf` / `sinf` / `cosf` and the exact SSE operation order (7).

## 2. The world

### 2.1 Objects [V]

World (`0x890A50`, 0x40 bytes, vtable `0xCB2740`):

| Offset | Contents |
|---|---|
| +0x10 | the world data S (0xC4 bytes, `0x891D70`): the description at S+4 (2.2), the bodies (+0x4C / +0x50), the callback constraints (+0x64 / +0x68, +0x70 / +0x74), the CCD bodies' tree (+0x7C), the actions' tree (+0xAC) |
| +0x14 | the broadphase (`0x8E2610`, "Dynamic tree multi-threaded broad phase") |
| +0x18 | the island manager (`0x88E830`, "Multi threaded island manager") |
| +0x1C | the narrowphase (`0x88AFC0`, "Narrow Phase") |
| +0x20 | state: 1 colliding, 2 collided, 3 solving, 0 idle |
| +0x24 | step counter (from 1) |
| +0x28 | a critical section |

### 2.2 The world description (`0x8E3EC0`, 0x48 bytes, vtable `0xCB2978`) [V]

The engine changes only the gravity (`0x877B90`, to (0, 0, −20) for both worlds) and +0x28 (`0x877BF0`: the Zde world sets 1); those are the only callers of `0x893460`, `0x877B90` and `0x877BF0`.

| Offset | Default | Meaning | Read by |
|---|---|---|---|
| +0x04 | (0, 0, −10) | gravity | the solver's body init `0x90D210`, `0x8FB880` |
| +0x10 | u8 1 | **deactivation (sleeping) enabled** (motion.md called it "multithreaded": wrong) | island manager +0x174 (`0x890290`; 0 wakes everything, `0x88EDF0`), `0x890930`, `0x8FB7E0` |
| +0x14 | 2.0 | the restitution cut: restitution only when the relative normal velocity is below 2.0 (1.4) [I name] | `0x90C6D0`, `0x90B4C0` |
| +0x18 | −0.01 | allowed penetration, added to the depth | the contacts' Baumgarte, the position pass (× 2) |
| +0x1C | u8 0 | skip the constraint solve (islands only integrate) [I: a debug switch] | `0x890847` |
| +0x1D | u8 1 | keep the contacts' normal impulses (warm start) | `0x90D170` |
| +0x1E, +0x1F, +0x20 | u8 1, 1, 0 | no reader found (+0x1E goes to the solver's flag bit 31) | [open] |
| +0x24 | u32 0 | friction model: 0 = a patch block per manifold of more than one point; else two rows per point | `0x90D7F0`, `0x90D4C0` |
| +0x28 | u16 8 | **velocity iterations** (Zde world 1) | `0x90D8B0` |
| +0x2A | u16 0 | position iterations (0: the pass is off) | `0x90CF70` |
| +0x2C | 0.1 | contact Baumgarte β | the contact rows |
| +0x30 | 0.2 | contact β of the position pass (unused) | `0x90A540` |
| +0x34 | 0.5 | default sleep duration (s) | island manager +0x178, `0x8ED270` |
| +0x38 | 0.5 | default sleep linear velocity | +0x17C |
| +0x3C | 0.5 | default sleep angular velocity | +0x180 |
| +0x40 / +0x44 | 0.001 / 0.001 | a keyframed body's "still" linear / angular velocity [I name] | +0x184 / +0x188 → `0x88EF80` |

## 3. One step [V]

```
mot_World_Step(W, h)                                   0x877990
  mot_World_Collide(W)                                 0x891610
  mot_World_Solve(W, h)                                0x891B50
  the module's callback (+0x1C) with the bodies put to sleep (IM+0x1A0, +0x1A4) and woken (IM+0x194, +0x198)
                                                       0x8831F0 [its registrant isn't traced]
  IM+0x1A4 = IM+0x198 = 0                              0x88F370

mot_World_Collide(W)                                   0x891610
  W.state = 1
  broadphase vt+0x4C: refit the tree                   0x913230
  lost pairs (vt+0x30 / 0x34) → the narrowphase drops their manifolds (0x88CB10) → the islands they joined split (0x890020)
  new and kept pairs (vt+0x20 / 0x24) → narrowphase   0x88B9A0: jobs min(n/10 + 1, workers, 16), worker 0x88D0A0;
        the parted overlap records freed first (0x88BFE0); a pair with a phantom keeps an overlap record (8.5);
        the threads' lists merged in thread order, then qsort by (body A id, body B id) (cmp 0x88CD70, 0x88CDB0);
        the new overlap records linked and filed unsorted (0x88CF30), the ones no job touched parted (0x88C4C0)
  ++W.stepCounter; W.state = 2

mot_World_Solve(W, h)                                  0x891B50
  W.state = 3
  callback constraints' rows (0x891C60 → 0x8F1FE0: at most 6 rows each; skipped when a body is disabled)
  actions (S+0xAC, 0x90DB30): each action's update (h), its body woken; the move-to actions set keyframed velocities (5.3)
  CCD: sweeps (0x90E300, 0x90F150 → 0x90E760), their queries run (0x8D2760(8, 0)), temporary contacts (0x90E4F0)
  islands from the manifolds (0x88FB50): each active manifold wakes both bodies' islands (0x88ECC0) and merges them (0x88FA70)
  the pairs of islands just woken re-validated in the broadphase (vt+0x50)
  mot_IslandManager_Solve(h, desc)                     0x890620
  any island active: the broadphase's tree marked dirty (vt+0x54(0))
  the CCD contacts removed (0x90E700); W.state = 0
```

**Islands** (`0x890620`, `0x8902F0`, `0x8907D0`, `0x890930`):

```
sort: islands without rows (joints + contacts == 0) moved to the end by swapping, the rest qsorted by
      descending row count (cmp 0x88F390; equal counts are common, and MSVC's qsort isn't stable)
batches of consecutive islands, each with Σ max(1, joints + contacts) ≥ 25; threads min(batches, workers, 16)
per island (worker 0x8907D0):
    rows and desc+0x1C clear:  mot_Island_Solve (0x90D7F0, 4)
    else: velocities only (0x8FB880; not for an island of one keyframed body), then mot_Island_Finish
asleep islands (+0x60) moved, last to first, to the sleeping list (+0x158), their bodies to the event list (0x890930)
```

**A body's contacts** (`0x8789D0` → `0x8E7160`, which the engine gathers after each step for its bodies with contact reports, [motion.md](motion.md) 4.7): the records in the body's list (+0x60, a ring walked from its head: the order they were made), each manifold, each point (+0x110 of them), 0x108 bytes each (`0x8E71F0`): the two bodies, their shapes' entries and (on a mesh) the triangle (its key's high half through the mesh's remap, +0x34), the points in their bodies and in the world (((r1·l.y + r0·l.x) + r2·l.z) + t), the normal, the separation, the points' velocities (`0x8E7AA0`) and, for a body with +0x6E bit 7, the material parts; from the asked body's side (the parts swapped and the normal negated when it's B).

## 4. The solver

### 4.1 An island's solve [V]

```
mot_Island_Solve(I)                                    0x90D7F0
  count the rows (patch 0x90D670 or per point 0x90D740; joints 0x90D5E0), allocate the scratch (0x90A290), configure (0x90A3F0)
  mot_Solver_Run                                       0x90CF70
    InitBodies (0x90D210): per body M = (world inverse inertia, inverse mass), V = (v, ω) with gravity and damping (4.2)
    SetupContacts (0x90D4C0, 4.4); SetupJoints (0x90D470 → 0x909E40 by type, 5)
    Prepare once (0x932C60: effective masses, the warm start), then 8 × Iteration (0x9331E0)
    StoreContactImpulses (0x90D170): each point's λn kept for the next step (desc+0x1D)
    WriteBackVelocities (0x90D0E0): body +0x140 = v, +0x14C = ω
    [position pass: desc+0x2A iterations, 0 by default: skipped]
    mot_Island_Finish (0x8FB7E0): the sleep test (6), then, unless the island fell asleep, each body's
        position integration (vt+8, 4.5) and AABB (vt+0x38, 0x8E6D60)
```

There is no force accumulator: an impulse changes the velocity at once (`0x8EBCA0` at a point: v += J/m, ω += I⁻¹(r × J); `0x8EBB90` angular), and the API (`0x87FC10(body, J, p, wake)`) ignores a sleeping body unless `wake` is set, which wakes it (`0x890C60`).

**Rows.** The scratch block holds a 0x180-byte header, the rows grouped by type (S+0x164), per body M (0x40 bytes: the world inverse inertia's three rows, then the inverse mass splatted; S+0x168) and V (0x20: v, ω; S+0x16C), and λ per row block (16 bytes, zeroed; S+0x170). Row sizes in 16-byte units (`0xD87E64`): 6, 7, 6, 7, 13, 16, 7, 8, 6, 7, 8, 11, 8, 11, 5, 6, 6, 7, 4, 5, 5, 6, 16, 22, 57. An even type acts on one moving body (the other static), an odd one on two:

| Types | Row |
|---|---|
| 0 / 1 | unilateral 1D (λ ≥ 0): a contact's normal |
| 2 / 3 | unilateral 1D: a CCD contact (`0x937120`) |
| 4 / 5 | patch friction: two tangents and a twist |
| 6 / 7 | 1D friction |
| 8 / 9 | unilateral limit (`0x954C20`, `0x9554A0`) |
| 10 / 11 | 3D point block (point-to-point; a spherical joint's anchor; `0x936030`) |
| 12 / 13 | 3-DOF orientation motor (`0x9557D0`) |
| 14 / 15 | bounded 1D (λ in ±b): the hinge's motor (`0x955D40`), a 6-DOF's locked linear axis (`0x9550D0`) |
| 16 / 17 | 6-DOF soft linear (`0x955210`) |
| 18 / 19 | 6-DOF locked angular (`0x954D80`) |
| 20 / 21 | 6-DOF soft angular (`0x954EA0`) |
| 22 / 23 | the hinge's 5-DOF block |
| 24 | a callback constraint's block |

**Order** of each Prepare and Iteration: types 24, 13, 12, 9, 8, 11, 10, 17, 16, 19, 18, 21, 20, 15, 14, 23, 22, 3, 2, **1, 0**, 5, 4, 7, 6: joints first, then the contacts' normals, then friction. Within a type, creation order: contacts by the island's pairs, each pair's manifolds and points in order, then the joints in the island's constraint order.

### 4.2 Body init: gravity and damping (`0x90D210`) [V]

```
M[0..2] = R · Iinv_local · Rᵀ (0x90A980, 0x88C560; zero for a keyframed body), M[3] = keyframed ? 0 : 1/m
V = (body+0x140, body+0x14C)
not keyframed:
    g = gravity, or 0 when the body ignores gravity (body+0x6E bit 3: the .mtn body flag 0x20)
    v = g·h + v
    f = damping ? (powf(1−d.x, h), powf(1−d.y, h), powf(1−d.z, h), powf(1−d.w, h)) : 1     // __libm_sse2_powf 0xAA20AE
    v = f.xyz · v,  ω = f.w · ω
```

The damping the library holds is `1 − 10^(−6·clamp(d, 0, 1))` of the engine's (`0x724D90`; NaN gives 1): the `.mtn`'s m_linearDamping and m_angularDamping are on a log scale (0.5 keeps 10^−3 of the velocity per second, Daren's 0.999 10^−5.994). The bodies without rows get the same in scalar form (`0x8FB880`: v.x = f.x·(v.x + g.x·h)).

### 4.3 Rows [V `0x934050`, `0x951A60`, `0x954570`, `0x953F70`, `0x952090`; two bodies `0x933760`, `0x933C20`, `0x951670`, `0x954150`, `0x9532D0`, `0x953CB0`, `0x951C70`; the joints' blocks 5.2]

Each dot product is summed (y + x) + z, angular part before linear.

```
prepare:     K = Jl·(m·Jl) + Ja·(M·Ja);  Meff = 1/(−K);  warm start: λ0 = λ[slot], V += M·J·λ0
unilateral:  jv = Ja·ω + Jl·v;  λ = max(Meff·(jv + bias) + λold, 0);  V += M·J·(λ − λold)
             (a contact's normal also adds λ into its patch's normal sum)
friction:    limit = μ · λ[normal slot];  λ = clamp((−jv)·Meff + λold, ±limit)
patch:       λ3 = λold + Meff3×3·(−Jv);  if |λ3| > μ·Σλn: λ3 *= μ·Σλn/|λ3|   (the twist inside the same norm), Σλn reset
bounded:     λ clamped to ±b
```

A row of two moving bodies (types 1, 5, 7) carries B's Jacobian too: a normal (0x70 bytes) and a friction (0x80) hold Jl, JaA and JaB, B's linear part being −Jl. A normal's K = (angA + m⁻¹A·|Jl|²) + (angB + m⁻¹B·|Jl|²) and Meff = −(1/K), its jv = (linB + linA) + (angB + angA); a friction's K = ((angA + linA) + linB) + angB and Meff = 1/(−K), its jv = (angA + linA) + (angB + linB); each part summed (y + x) + z, the impulse applied as (m⁻¹·Jl)·Δ and (M·Ja)·Δ. The patch (0x100 bytes) keeps S, TA, TB and K⁻¹, its Jv = ((S·vA + TA·ωA) − S·vB) + TB·ωB (`0x953B30`), its impulse vA += Sᵀ(m⁻¹A·Δ), ωA += MA·(TAᵀΔ), vB −= Sᵀ(m⁻¹B·Δ), ωB += MB·(TBᵀΔ).

**The patch's prepare** (`0x953830`, `0x9532D0`): K = T·M·Tᵀ + S·m⁻¹·Sᵀ, summed over the bodies (each product two `0x88C560`; two bodies ((TA + SA) + SB) + TB), its first two rows masked to (x, y) and its third to z; then the twist is set apart: inv = 1/|K.r2|, K.r2 = m⁻¹·(inv·K.r2) (m⁻¹A + m⁻¹B for two), K inverted (`0x8E1E30`), and K.r2 = (0, 0, inv). So K⁻¹ is the tangents' 2 × 2 block inverted through the 3 × 3 routine, and the twist's effective mass is 1/|K22|.

### 4.4 Contact rows (`0x90C6D0` one body, `0x90BD90` two; patch `0x90B4C0`, `0x90AA60`) [V]

```
per manifold: μ = sqrt(μA·μB) (0x90A030, mode 5, constant), e = max(eA, eB); a mesh's material is its triangle's
per point (normal n, local points pA, pB, cached λn):
    rA = R_A·(pA − comA)
    vrel = n · −(vA + ωA × rA)            // the body's stored velocity, before this step's gravity
    tangents: t = the tangential part of −(vA + ωA × rA), normalised (any perpendicular to n when |t|² < 1e−6, 0x90A130),
              t2 = n × t
    friction rows: Jl = t, Ja = rA × t (unless patch)
    normal row: Jl = −n, Ja = (rA + (pB_w − pA_w)/2) × −n           // the arm at the two points' midpoint
        depth = (pB_w − pA_w)·−n
        baum  = (depth + (−0.01)) · −(0.1/h)
        rest  = vrel − 2.0 < 0 ? vrel·e : 0
        bias  = |baum| < |rest| ? rest : baum            // the larger of the two, not their sum
        λ[slot] = λn (warm start)
```

Friction and joint rows aren't warm-started. [I] n points from A to B, so the 2.0 cut only drops restitution from bodies separating faster than 2 m/s: on approach restitution always applies.

**Two moving bodies** (`0x90BD90`, `0x90AA60`; chosen on B's proxy kind, bit 15): the same with rB = R_B·(pB − comB) and the relative velocity u = (ωB × rB + vB) − (vA + ωA × rA) in place of −(vA + ωA × rA) (vrel = n·u, the tangents from u); Δ = (comB_w + rB) − (comA_w + rA); the normal's JaA = (Δ/2 + rA) × −n and JaB = −n × (rB − Δ/2); a friction's JaA = rA × t, JaB = t × rB, and a bias (Δ·t)·(invH·−0) with FLT_MAX in w that its solve doesn't read.

**The patch** (`0x90B4C0`, `0x90AA60`): its row first (its λ slot before the points'), then a normal row per point whose λ goes into the patch's sum; A's points in the world, their centroid c and mean distance r̄ from it (the distances' sum at least 0.001, over the count), rc = c − com; t1 = −n0 × (the velocity at c: vA + ωA × rcA, less vB + ωB × rcB for two), or −n0 × X, or −n0 × Y when each of its components is under 0.001, normalised; t2 = −n0 × t1; S = (t1, t2, 0)ᵀ, TA = (rcA × t1, rcA × t2, −n0·r̄)ᵀ, TB = (rcB × −t1, rcB × −t2, n0·r̄)ᵀ; the sum starts at the points' cached λn.

### 4.5 Position integration (`0x8EC3F0`, rigid body vt+8) [V]

```
c_w = T + R·c                              // the centre of mass in the world
|ω| ≤ 1.1920929e−7: R unchanged
else R = R · rot(ω/|ω|, |ω|·h)             // a quaternion from __libm_sse2_sinf / cosf of the half angle (0x8E7FE0), 0x8E8540
     then Gram-Schmidt: X normalised; Y −= X(X·Y); Z = normalize(X × Y); Y = Z × X
T = (v·h + c_w) − R·c
```

No velocity clamp anywhere in the integration (`0x90D210`, `0x8FB880`, `0x8EC3F0`).

### 4.6 Mass and inertia [V `0x8EC930`, `0x8ECB10`]

+0xC0 the mass, +0xC4 its inverse; the engine sets the mass from the density as ρ·1000·volume (`0x729040`). The inertia sums each shape's unit inertia (vt+0x38) × its mass / volume (vt+0x30), moved to the body's centre of mass by the parallel-axis term and turned by the shape's matrix. Box: V = 8abc, I = V/3·diag(b²+c², a²+c², a²+b²) (`0x879EF0`, `0x8799B0`). Capsule (axis Y, half-length l, radius r): V = (2πl + 4πr/3)·r², the mass split between the sphere and the cylinder by 4r : 3L (L = 2l), Ixx = Izz = (0.375rL + 0.4r² + 0.25L²)·m_sphere + (L²/12 + r²/4)·m_cyl, Iyy = (0.4·m_sphere + 0.5·m_cyl)·r² (`0x879F20`, `0x879A60`). The assembly confirms (`0x8ECB10`) that the off-diagonal parallel-axis terms are **added** (+m·dx·dy) and that the offset goes in before the shape's rotation (Lᵀ·(I·m/V + PA)·L, `0x8E8540` twice), d being the shape's centre from the body's centre of mass in the body's frame: an original bug, reproduced (known-bugs.md #73). The sphere's unit inertia is V·(r·r)·0.4 (`0x879BB0`); the hull's isn't decoded. The inverse (`0x8ED050`): none when the trace (I11 + I00) + I22 is 0, else the cofactors over the determinant (`0x8E82F0`, kept as they are when the determinant is within 1e−6 of 1), computed on I·1e−9 and scaled back by 1e−9 when the trace is 1e9 or more. Volumes: sphere (r·r)·(r·4.1887903), box ((hx·8)·hy)·hz, capsule (l·6.2831855 + r·4.1887903)·(r·r). A volumetric shape's entry starts at 1000 × its volume (`0x8E56D0`); the engine then sets each one's density (`0x87B210`).

## 5. Joints and keyframed bodies

### 5.1 Types and the constraint base [V]

| `.mtn` type | Engine (vt+4) | Wrapper | Library | Class (vtable, size) | Library id |
|---|---|---|---|---|---|
| sixDof | `0x7C32C0` | `0x72AD10` | `0x87C200` | `0x8EFB10` (`0xCB2A10`, 0x140) | 2 |
| hinge | `0x7C3610` | `0x72B030` | `0x87C2D0` | `0x8F08C0` (`0xCB2A30`, 0xC0) | 3 |
| point2Point | `0x7C37B0` | `0x72B1E0` | `0x87C3A0` | `0x8F1A50` (`0xCB2A58`, 0x60) | 1 |
| spherical | `0x7C3840` | `0x72B2C0` | `0x87C4B0` | `0x8F0E70` (`0xCB2A48`, 0xF0) | 5 |

Library-only: 4 callback rows (`0x8F1D10`), 6 a CCD contact (`0x918AD0`).

**The base** (`0x916B30`, vtable `0xCB34A0`): +8 body A, +0xC body B (null: the world), +0x10 / +0x14 their serials, +0x35 swapped, +0x38 its island, +0x3C its index in the island's list. The two bodies it's made with (the engine passes the base, then the attached) are put in a pair entry's order (`0x8777A0`: a moving body before a static one, else the lower serial first; the second goes first only when strictly lower); when that swaps them, +0x35 is set and the description's A and B parts (anchors, axes, secondary axes) are swapped with them (hinge `0x8F08C0`, spherical `0x8F0E70`, point-to-point `0x8F1A50`), and the setups read the limits' sides and the motors' targets the other way (5.2). Both bodies are activated (vt+0x14) when both move.

**Descriptions.** Hinge (`0x8F09A0`'s defaults, 0x80 bytes): +0 / +0x10 the anchors, +0x20 / +0x30 the rotation axes, +0x40 / +0x50 the secondary axes (A's, then B's, in their bodies' frames), +0x60 / +0x64 the limits (−1e5, 1e5), +0x68 the motor's mode (0 off, 2 the target read as a velocity, any other a target angle), +0x6C its target, +0x70 its maximum velocity (0.04), +0x74 its maximum force (FLT_MAX). Spherical (`0x8F1070`'s, 0xB0 bytes): the same six vectors, +0x60 / +0x64 the cone's two limits (0.5, 0.5), +0x68 the twist limit's switch (on) and +0x6C its value (1.05), +0x70 the motor's switch (off), +0x74 its maximum velocity (0.4), +0x78 its maximum force (FLT_MAX), +0x80 its target (the relative rotation, the identity). The engine fills them from the `.mtn` and its constraint info ([motion.md](motion.md) 4.6): a hinge without `useLimits` gets ±10000, the maximum force is the motor's gain (5.4).

**Into the world.** A joint between bodies of one entity goes into the entity (`0x8E4420`; out `0x8E47E0`), else into the world's own list (`0x890D00`, `0x890DA0`). Either way it's linked into its bodies' joint lists (body +0x68, `0x903250(2)` / `0x903310(2)`) and, when both bodies are enabled and A isn't keyframed or B moves and isn't keyframed, joins the islands (`0x88F1C0`: both bodies' islands woken and merged, the joint added to A's, `0x8FB790`). Out of the islands (`0x88FCD0`, the island's `0x8FC190`) each body that is now a still keyframed one goes back to the keyframed island, else the island is marked for a split. The world's events 6 / 7 (a body enabled / disabled: `0x891300` / `0x891220`) and 8 / 9 (keyframed on / off: `0x8919E0` / `0x891AA0`) take the body's joints out of the islands and put back those that qualify (`0x88F220` for a batch), and an entity's insertion and removal (`0x893050`, `0x891970`) do the same for its joints. A keyframed body with a joint is never still (`0x8E5190`: no joint is one of the conditions), so it stays in a solved island and is integrated each substep, with the velocities the drive set (5.3).

### 5.2 Their rows [V]

The setups run once per island solve, after the contacts', for each joint of the island whose bodies are both enabled (`0x90D470` → `0x909E40` by type), in the island's joint order. The solver's flags are then the velocity pass's (S+0x34 & 0x18000000 == 0x8000000, set by `0x90CF70` between the two setups), which makes the joints' factor β = 0.4 (0 in a position pass). A joint's λ blocks start at 0 at every solve: no warm start. Each row is of the even type against a static B and of the odd one between two moving bodies (4.1); a body's frame is read packed (its rows and translation), the arms from each body's centre of mass, and B's parts only when B moves.

- **The anchor's block** (point-to-point `0x936030`, the spherical's first rows; types 10 / 11; prepare `0x952C60` / `0x952900`, solve `0x953120` / `0x952F10`): pA, pB the anchors in the world ((r0·x + t) + r1·y) + r2·z, the bias (pA − pB)·(β/h) with FLT_MAX in w; J = [I, −[rA]×] (A's angular rows the skew of −rA, `0x9355A0`; B's −I and the skew of rB). Prepare: K = m⁻¹·I + Ja·M·Jaᵀ summed over the moving bodies (`0x88C560` twice), inverted (`0x8E1E30`), the warm start λ0 (always 0). Solve: Δ = clamp(−K⁻¹·(bias + J·V), ±bias.w) lane by lane, λ += Δ, V += M·Jᵀ·Δ. The two-body Jv is ((JA·ωA + vA) − vB) + JB·ωB (`0x952E20`).
- **The hinge** (`0x9358C0`): the 5-DOF block (types 22 / 23, 0x100 / 0x160 bytes; prepare `0x950230` / `0x94FB10`, solve `0x950B30` / `0x9507C0`): the anchor's 3 rows as above (λ in the slot) and two angular rows across the axis, their Jacobian A's secondary axis s and the third axis t = a × s (B's −s, −t), their bias ((a_B × a_A)·(β/h)) projected on s and t, their K⁻¹ diag(0, 1/(s·M·s), 1/(t·M·t)) (two bodies: the sums), their λ at +0xF0 in the row itself (zeroed by the setup). Solve: the anchor's Δ = −K⁻¹·(J·V + bias) with no bound, then the angular rows' Δa = −Ka⁻¹·(T·ω + biasAng) on ω alone. Then the limits: θ = angle(a_B, s_A, s_B), where angle(a, b, c) = atan2(b·(a × c), b·c) (`0x916D50`, in double through `__libm_sse2_atan2`), two limit rows about a_B (`0x954C20`): not swapped (dir −1, maxLimit) then (+1, −minLimit); swapped (−1, −minLimit) then (+1, maxLimit). Then, when the motor's mode isn't 0, the motor row (`0x955D40`) toward the target kept within the limits (`0x8F0A40`), negated when swapped, and a wake of A (`0x8782E0(2)`: the listeners' event 2, `0x890C60`).
- **A limit** (`0x954C20`, types 8 / 9, solved as a contact's normal, 4.3, with Jl = 0): error = limit + θ·dir; the bias error/h when error ≥ 0 (the limit reached within the step, no push before), else β·error/h; Ja = axis·dir (B's −axis·dir); λ ≥ 0.
- **A bounded motor** (`0x955D40`, types 14 / 15; prepare as a normal's, solve `0x952090` / `0x951C70`): the target velocity v = the target itself in mode 2, else clamp((target − θ)/h, ±maxVelocity); the bias −v, its w maxForce·h; Ja = axis (B's −axis); Δ = clamp((Meff·(bias + J·V) + λ) − λ, ±maxForce·h) (two bodies: without the round trip through λ): the bound is on each iteration's impulse, not on the total.
- **The spherical joint** (`0x9363C0`): the anchor's block; the swing axis n = a_A × a_B (the main axes; a_B × X, then a_B × Y when under 1e−4 in every lane; normalised), ψ = angle(n, a_A, a_B) (≤ 0: minus the swing), φ = angle(a_B, s_B, n) (angle(a_A, s_A, n) when swapped); the cone (`0x936E50`, 5.4) on −ψ and φ, about the base's main axis (a_A; a_B when swapped), gives a limit row's axis and error (dir 1, limit 0). With the twist limit: the twist angle(a_A, s_A, s_B turned about n by ψ (`0x8E7FE0`)), four limit rows (A's main axis, dir +1 then −1, then B's, the limit the twist limit). With the motor on: the orientation motor (types 12 / 13, `0x9557D0`, 5.4) toward the target kept inside the cone and the twist limit (`0x8F11B0`), inverted when swapped (`0x8E82F0`), from the relative rotation Ra·Rb⁻¹ (`0x8E1E30`, `0x88C560`); then a wake of A as the hinge's.

### 5.3 Keyframed bodies [V]

The flag (`0x880090` → body vt+0x44 `0x8E6BA0` → `0x8E54B0`: state +0x4A bit 3) makes the solver see zero inverse mass and inertia and skip gravity and damping; the velocity set from outside is kept and the position integrates with it. In two-body rows the keyframed body's velocity enters jv, so a moving door or a bone-driven body pushes dynamic ones, and a keyframed ragdoll body pulls its jointed neighbours along. Their velocity comes from the engine's drive (`0x7267B0`, [motion.md](motion.md) 4.3) or from the library's move-to actions (`0x87FE40` / `0x87FEA0`, from the engine wrapper's vt+0x104 / +0x108: on their first substep v = (target − start)/h, on the next 0 and the action ends; a body that isn't simulated is teleported).

### 5.4 The cone, the orientation motor and the motors' gain [V]

**The cone** (`0x936E50`): circular when |cone1/cone2 − 1| ≤ 1e−4 in every lane: the row's axis n, the error cone1 − |ψ|. Else, below a swing of 1e−5 the axis n and the error 0; otherwise the swing's point (cos φ, sin φ)·|ψ| (`__libm_sse2_cosf`, `_sinf`), its nearest point on the ellipse x²/cone1² + y²/cone2² = 1 (`0x955E30`: on an axis within 1e−4, the vertex or, for a point inside the evolute, the off-axis foot; else Newton on t in (t + b²)²(t + a²)² − (t + b²)²a²x² − (t + a²)²b²y², from 0 inside the ellipse and from |p|·max(a, b) outside, at most 19 steps, until the residual is under 1e−4) and the unit normal there (`0x956210`: (px, a²·py/b²) normalised); the error the distance from the point to the ellipse along that normal (≥ 0 inside), the axis n turned about the base body's main axis by asin((y·nx − x·ny)/|ψ|), its argument clamped to ±1 (`__libm_sse2_asinf`): the angle between the swing's direction and the normal.

**The orientation motor** (`0x9557D0`): q1 the relative rotation's quaternion and q2 the target's (`0x8F3400`, each normalised), q2 negated when q1·q2 < 0; p = q2 ⊗ conj(q1) normalised; the error e = asin(p.xyz) lane by lane (clamped) × 0.4·(−2/h), scaled to the maximum velocity when longer than it in every lane, turned by A's rotation; the bias e with maxForce·h in w. Its rows are types 12 / 13, which the solver prepares and solves with the anchor's routines (`0x952C60`, `0x953120`; `0x952900`, `0x952F10`): their linear Jacobian is I, so the motor's J is [I, I] and it drives v + ω toward the target rate, not ω alone (known-bugs.md #75).

**The motors' gain** (the engine's, `0x72AC60`): a strength s in [0, 1] becomes the maximum force `10^(6·clamp(s, 0, 1)) − 1` (`__libm_sse2_powf`, 6.0 at `0xC946D0`), and a strength of 0 turns the motor off (`0x72B900`, `0x72B970`). The library's setters (`0x87C670` the hinge's target, `0x87C6A0` its force, `0x87C740` its mode; `0x87C800` the spherical target, `0x87C8A0` its force, `0x87C960` its switch) each end with a wake of A.

**6-DOF** (`0x9344D0`, types 14–21): per axis, freedom 0 locked (hard, or soft with stiffness and damping), 1 free, 2 limited [I names]; not transcribed: no shipped `.mtn` has one and the gamecode makes none.

## 6. Sleeping [V]

```
per body (0x8ED270, rigid body vt+0xC; thresholds: the body's own (+0x15C: lin, ang, duration; −1 = the world's), from the .mtn)
    never-sleep flag (+0x6E bit 1, 0x878B90: set by the .mtn body flag 0x8, through vt+0xB8(false)), or |v|² ≥ lin², or |ω|² ≥ ang²:
        timer = 0, awake
    else timer += h; timer > duration: ready
per island (0x8FC350): every body ready → each one asleep (0x8EC160: state 2, v = ω = 0, its pairs flagged), the
    island asleep (+0x60): no position integration this substep, moved to the sleeping list
```

**What wakes** [V]: an active manifold touching the island (`0x88FB50`); `mot_World_WakeBody` (`0x890C60`, 36 callers: an impulse with its wake flag, a mass change `0x880160`, the keyframed switch `0x880090`, a motor change `0x87C740`, the can-sleep switch `0x878B90`, the actions, a joint's creation); the deactivation switch set to 0; a keyframed body moving faster than 0.001 (`0x88EF80`). Islands merge only between "dynamic" bodies (state +0x48 bit 15, which keyframed rigid bodies have), so a moving keyframed body joins the islands it touches. Two special islands never sleep or wake: +0x148 holds the still keyframed bodies [V], +0x144 the statics [I].

## 7. CCD, threads and determinism

**CCD** (`0x90E760`) [V]: the bodies of the world data's CCD tree (S+0x7C; who adds them isn't traced) moving with |v|² ≥ 1e−4 sweep each shape whose entry has bit 0x10 and that is small for its motion (displacement d = h|v|, margin 1.1111112·d; a sphere r < margin, a box Σ|half extent·(axis·dir)| < margin, a capsule |l·(axis·dir)| + r < margin). The hits become temporary contacts (rows 2 / 3) removed after the solve. The library doesn't substep.

**Threads** [V structure]: the narrowphase and the islands run as jobs (at most 16 threads, the worker count `DAT_00DB5850+0xC`). The narrowphase's output is sorted by body ids before use; each island has its own scratch; batches are claimed with an interlocked counter but don't change any island's result.

**Determinism** [I, strong]: a single-threaded port solving the islands in the island manager's order should match the original if it keeps:

- MSVC's `qsort` (not stable: the islands' order by row count, and the pairs' by body ids) exactly;
- `__libm_sse2_powf` (`0xAA20AE`), `__libm_sse2_sinf` (`0xAA2080`) and `cosf` (`0xAA20CC`) bit for bit;
- the SSE operation order (packed operations; the sums as (y + x) + z), with IEEE `sqrtps` / `divps` and no fused multiply-adds (`-ffp-contract=off`, as the DYN code is built);
- the engine's `rcpps` / `rsqrtps` (the keyframed drive `0x726E3B`, `0x727C65`; the library near `0x93A71D`): their approximations differ between CPU vendors, so the original itself isn't bit-identical across machines. A port picks one documented approximation [I].

## 8. Collision

### 8.1 Shapes [V]

Every shape starts with a 0x18-byte header: +0 vtable, +4 −1, +8 the engine's shape wrapper [I], +0x10 its material (`0x8797C0`'s default), +0x14 a u16 type whose bit 0x8000 marks a volumetric shape (it has mass and collides on a dynamic body).

| Library type | Shape | Size | Vtable | Data | From `.mtn` type |
|---|---|---|---|---|---|
| 0x8002 | sphere | 0x1C | `0xCB2400` | +0x18 radius | 0 (`0x87A970`) |
| 0x8003 | box | 0x28 | `0xCB2370` | +0x18 half extents | 1 (`0x87A690`) |
| 0x8004 | capsule (axis local Y) | 0x20 | `0xCB23B8` | +0x18 halfLength, +0x1C radius | 2 (`0x87A800`) |
| 0x8005 | convex hull | 0x140 (vt `0xCB2AF8`; base 0xC0, `0xCB25C0`) | | +0x18 vertices (+0x1C their count + 1), +0x20 triangles (+0x24 count), +0x28 volume, +0x2C centre of mass, +0x40 / +0x50 / +0x60 inertia, +0x70 diameter, +0x74 local AABB, +0x8C … +0xA4 support map, +0xA8 / +0xAC face planes, +0xB0 polytope, +0xF0 the vertices' average (below) | 4 (`0x881980`) |
| 6 | triangle mesh | 0x38 | `0xCB2ACC` | +0x18 the mesh data (shared), +0x1C / +0x20 a material table, +0x24 / +0x28 a material index per triangle, +0x2C scale | 3 (`0x881D10`) |
| 7 | [I] a heightfield (materials per pair of triangles) | | `0xCB29B4` (ctor `0x8E8F50`) | | none: only the deserialiser `0x900180` makes it |

**No collision margins** [V]: primitives and meshes collide on their surfaces (sphere–sphere only when touching or overlapping, `0x925C90`); the hull's "0.03" is quickhull's tolerance, measured in the points' unit box (below: a point extends the hull only when it lies more than 0.03 above a face there, about 3% of the points' extent across that face, not 3 cm), so a hull can lie that far inside its points; sweeps add a 1 mm skin.

**Triangle meshes** [V]: the mesh data (`0x887860`, 0x78 bytes: u16 vertex count, 3 × u16 triangles) drops degenerate triangles (`0x887C50`: an edge² or sin² of an angle ≤ 1e−8) but keeps a map back to the original indices, which hits report; coplanar connected triangles (|det| ≤ 1e−6) share a patch id (`0x889A10`: a flood over the half-edge twins, `0x88A070`, from each triangle not yet in a patch in index order, the ids from 2); a quantised AABB tree (`0x889880`, 12-byte nodes) answers segments (`0x886F60`; an AABB query when two direction components are under 1e−4) and boxes (`0x886F40`). The per-triangle material indices the engine writes (`0x7A7A10`) are indexed by the triangle's index within its `.geo` element instead of its global index (known-bugs.md #64).

**Convex hulls** [V; every field below checked bit for bit against the exe under an emulator on the data's 674 hull shapes and 1,600 random clouds]: `0x881980` (from `0x7366E0`, tolerance 0.03 = `0x3CF5C28F`) copies the points (12 bytes each), runs quickhull, and on a failure makes no shape (it returns {0, 0}); otherwise the shape (`0x8F7B40` → `0x8F5D10`), then `0x8FA840(1)`, then the library body's vt+0x50 / +0x58 add it at its local transform. In order:
- **Quickhull** (`0x8F5BC0`; its 0x60-byte state `0x8F3E40` / `0x8F3F00`, the work `0x8F41B0`): fewer than 4 points fail with −0x5B. The points' box (`0x8F42F0`, comparing differences: a minimum is lowered unless v − min ≥ 0, a maximum raised when v − max ≥ 0) fails with −0x5D when a side is no longer than 1e−4; the points are then mapped into the unit box ((p − min) × (1 / size), `0x8F5950`) and **everything below is measured there**. The simplex (`0x8F5410`): the lowest x (the first of equals), the point farthest from it, the one farthest from their line (−0x5E when that distance is no more than 1e−4), the one farthest from their plane by magnitude (−0x5D when none is more than 1e−4 off it), the first two swapped when the fourth lies above. Its four faces (`0x8F4830`, `0x8F45E0`: each face's unit normal (b − a) × (c − a) and its offset at the centroid ((a + b) + c) × 0.33333334), every other point put in the outside set of each face it is strictly above (`0x8F40D0`: a NaN distance counts as above; the farthest kept) and listed as pending when in any. Then, while some face's farthest point is more than the tolerance above it (`0x8F53A0`, the first face's of equals): the faces that point is strictly above (`0x8F5B20`), extended (`0x8F4DF0`, the list growing as it's walked) to a neighbour that is nearly coplanar (normals' dot > 0.5) or degenerate from the point (a corner within √1e−7 of it, or two corners' unit directions with a cross product within 1e−7 per component) when the point is on its side of the shared edge; those faces removed (`0x8F4D80` → `0x8F4B00`: their outside sets released, their neighbours' links cleared by `0x8F5C70`, the last face moved into each hole); a face from the point to each open edge (`0x8F4430`, the new faces' links found by walking round their edges' far vertex, `0x8F5890`); the pending points put into the new faces' outside sets (those left in none dropped). The output (`0x8F4940`): **the original points still used by a face, in their order**, and the faces' triangles in the faces' order, renumbered. The data's 674 hulls all succeed.
- **The shape** (`0x8F5D10`, 0x8005; `0x8F7B40` sets the vtable): the vertices copied into a buffer of count + 1, the triangles (their index count a u16, over 3), the vertices' box at +0x74 (the same comparisons as quickhull's), the polytope at +0xB0 (`0x917500`), and the **face planes** at +0xA8 (`0x8F9300`, 0x18-byte entries: each triangle's unit normal and its first vertex, unless an earlier entry's normal matches within 1e−5 per component; a degenerate triangle gives a NaN normal, never matched).
- **The polytope** (`0x917500`, one block: the 0x18-byte header of `mot::Polytope`, then the points (a copy of the vertices), faces, edges and indices): a face per triangle (`0x917160`: unit normal, offset at its first vertex); the edges (`0x916FE0`: each face's from its last point round, an edge not already listed the other way, with the later face that has it reversed, `0x917720`, else the face itself); then **coplanar faces merged** (`0x917A40`, from the last edge down): the edge's faces when the angle between their normals is below 0.05 rad (`__libm_sse2_acosf` of the clamped cosine), their polygons joined across the edge (`0x917DE0` / `0x917780`), the result within 5e−4 of its Newell plane (`0x917F80`: the offset at the points' average) and convex (`0x9178B0`: no point more than 5e−4 outside an edge's side plane): the edge removed (the last edge moved into its place, the loop going on below it), the first face taking the polygon and the plane, the edges' second face renamed to the first (`0x918140`), the last face moved into the second's place (and renamed in the edges). Merges happen in 664 of the 674 hulls.
- **`0x8FA840(1)`**: the vertices' average (+0xF0, `0x8F87B0`, summed in order); the diameter (+0x70, `0x8F8970`, the largest distance between two vertices, which vt+0x3C / +0x40 / +0x44 return); the volume, centre and inertia (`0x8F8C30`: the divergence theorem over the triangles, each one's normal (b − a) × (c − a) unnormalised and turned away from the average; the volume ×1/6 at +0x28, the centre ×1/24 over the volume at +0x2C, the second moments ×1/60 and the products ×1/120 moved to the centre: the inertia of the volume at unit density, rows at +0x40 / +0x50 / +0x60, **products of inertia included**, which vt+0x30 / +0x34 / +0x38 return to the body's mass, `0x87B210`); and the **support map** (+0x8C … +0xA4): a grid of resolution³ cells of directions (resolution 1 here, +0xA0; +0x9C resolution − 1; +0xA4 resolution / 2), each listing the vertices that can be furthest along a direction in it (+0x8C per cell: bit 0 clear, the vertex ×2; set, its list's start ×2 in +0x94, whose entries are a vertex ×2 with bit 0 on the last). It's built from the triangles' outward unit normals (`0x8F8A30`), each vertex's triangles (`0x8F9FD0`, the latest first) and each vertex's fan (`0x8F88E0` → `0x8F9B20`): a vertex in at least three triangles, its normals' average as the axis, a tangent (the axis × the world axis it leans on least) and bitangent, the fan bubble-sorted on 16-bit angles ((atan2 + π) × 10430.219, `0x8FAC00`; `__libm_sse2_atan2` for the first, the x87's FPATAN for the others), consecutive normals within 1e−6 per component merged (the last and first aren't compared); with at least three left, the fan is rasterised into the cells (`0x8F95B0`, `0x8FAE80`, `0x8F7E60`, `0x8F8210`) and the cells' lists compacted (`0x8FA0A0`). With one cell every index clamps to it: **every vertex with three distinct normals joins the one list, in descending order**, the others (on an edge or a face) don't. The support point (vt+0x24 `0x8F66B0`, vt+0x20 `0x8F66F0` with w cleared, which MPR `0x91ACF0` calls with vt+0x34's centre as its interior point) is the list's vertex furthest along the direction (`0x8F6720`, the first of equals: the highest index). `0x8FA480` frees the scratch (the normals, the vertices' lists, the cells' lists and their pools `0x8F7A30`).
- **The rest of the vtable**: vt+4 `0x8F6E30` (the query kinds it answers: 1 and 5), vt+8 `0x8F6450` (the box: the local box's centre through the transform, its half extents by the rotation's absolute values), vt+0xC / +0x10 `0x8F6AE0` / `0x8F6960` (ray casts against the face planes: all hits / any), vt+0x14 `0x8F6E50` (the deserialiser: mass properties, box, diameter, vertices, triangles, face planes, the support map's grid), vt+0x18 `0x8F6160` (a copy), vt+0x1C `0x8E8D80` (the material to another shape), vt+0x28 / +0x2C `0x8815C0` / `0x881540` (a point inside every face plane), vt+0x30 / +0x34 / +0x38 (`0x881720`, `0x881690`, `0x8816E0`).

**A body's shapes** (body +0x78, 0x30-byte entries, u16 count at +0x7C; defaults `0x8E56D0`) [V]: +0 the shape, +4 its local transform, +8 u64 query flags, +0x10 u64 group **bit** (1 << g), +0x18 u64 rules, +0x20 the local group bit, +0x24 local rules, +0x28 mass, +0x2C flags (0x1 volumetric; 0x2 collidable, cleared for a mesh on a dynamic non-keyframed body, so **a dynamic body's mesh shapes never collide**; 0x4 detects collision, cleared by the `.mtn` shape flag 0x1; 0x8 reports contacts, cleared by 0x2; 0x10 from the shape flag 0x4 [open]). The body's broadphase proxy (+0x1C, `0x877EE0`): its AABB (the tight union of its shapes'), the step it last moved at when static, its library entity (+0x20), the ORs of its shapes' query flags, groups, rules, local groups and rules (+0x28 … +0x44), its kind (+0x48: 1 static, 0x8002 rigid, 0x8003 cloth; bit 15 movable), flags (+0x4A: 0x2 no shape detects collision, 0x4 phantom, 0x8 keyframed, 0x10 "local only"), its state (+0x4B & 0xF; 2 asleep), its serial (+0x4C, from `DAT_00D427C0`).

**Materials** (`0x87BB20`, 0x40 bytes) [V]: +0x18 friction, +0x1C queriesFlags, +0x20 restitution, +0x28 / +0x30 / +0x38 a group, rules and a third mask, all −1: the materials' own pair filter always passes. The default is "Default material" (friction 0.25, queriesFlags −1, restitution 0, `0x8E8DD0`); the `.gml`'s materials are made through `physics::Interface` vt+0x78 (`0x72BAC0` → `0x87BD10`).

### 8.2 The pair filter [V `0x88B750`, `0x914970`, `0x88D0B0`]

```
mot_CollisionFilter_Test(a, b, sameEntity, localOnly)       // a, b: {u64 group, u64 rules, u32 localGroup, u32 localRules}
    grp = (a.rules & b.group) != 0 || (b.rules & a.group) != 0
    loc = (a.localGroup & b.localRules) != 0 || (a.localRules & b.localGroup) != 0
    !sameEntity: grp;  localOnly: loc;  else grp && loc
```

Same entity means the same library entity, i.e. the same `.mtn` modifier. The "local only" flag (proxy +0x4A 0x10, from the entity's +0x1E) is never set [I: only code that clears it was found], so bodies of one `.mtn` need both tests: their local rules can only forbid. The engine's groups are numbers (0x79FE10 passes 1 << g, the local group 1 << lg); the rules table is [motion.md](motion.md) 3.

**Broadphase pairs** (`0x914970`): a pair is skipped when either body has no shape detecting collision; when both are static or keyframed; when one is static and the other asleep and the static one didn't move this step; when both are asleep; unless either is a phantom (a zone), which overrides these. Then the ORed blocks must pass the filter and the AABBs overlap. So keyframed bodies (the characters' capsules, an animated ragdoll) never pair with static level art.

**Narrowphase** (`0x88D0B0`): a pair with a phantom only records the overlap (the zones' lists, `0x88DF90`); otherwise each shape pair needs both entries collidable and detecting, the entries' filter (the "local only" bit from A's proxy) and the materials' (always true), and mesh–mesh is skipped. Contact reports need both entries' report bit. **Joined bodies aren't excluded**: only the broadphase's exclusion list (pairs of serials, add `0x911FF0`, remove `0x915450`, test `0x914930`; the engine's world wrapper vt+0x0C / +0x10 / +0x14 for entities, a body and an entity, a pair) keeps two bodies apart, which the gamecode uses for thrown projectiles and the hat, and the engine for a body leaving keyframed ([motion.md](motion.md) 1c, 0x800).

### 8.3 The broadphase [V]

"Dynamic tree multi-threaded broad phase" (`0x8E2610`, base `0x911400`, vtable `0xCB2900`) is a **k-d tree** of 0x40-byte nodes (+0 parent, +4 bounds, +0x1C / +0x20 children, +0x24 / +0x28 the dynamic proxies, +0x2C / +0x30 the static ones, +0x34 the split, +0x38 the axis). A proxy sits in the deepest node whose plane it doesn't straddle (`0x915BD0`); a leaf with more than 3 proxies splits (`0x915E10`, its heuristic not decoded), empty leaves collapse (`0x915710`). Proxies have tight AABBs, no fat margin; moving a body fires event 0 (`0x890EB0`: a static body stamps the step and wakes its contacts) and marks the tree dirty for a refit at the next collide (`0x916A60`).

**Pairs** (vt+0x4C `0x913230`): each node's lists against themselves and their ancestors', as parallel jobs, each candidate through `0x914970`; an entry is {body A, body B, serial A, serial B} with the dynamic body first, else the lower serial first; then a 64-bit LSD radix sort on (serial B << 32 | serial A) (`0x8E3410`), the excluded pairs removed (`0x9377A0`), and a merge against last step's list into added and removed pairs (`0x912970`). **The order depends only on the proxies' creation serials**; the narrowphase's new pairs are qsorted by (serial A, serial B) (`0x88CDB0`). The pairs of the islands an active manifold woke (vt+0x50, `0x911FB0`) are appended to the list as they come, after the sorted ones, and so reach the next update's difference in that order.

### 8.4 The narrowphase [V; I fine detail]

The dispatcher (`0x906720`, lookup `0x88C150` = table[A.type × 8 + B.type], library types 2..7) gives each pair a routine; a swapped pair calls (B, A) and swaps the points and the normal (`0x90F220`). The dynamic body is A, so a capsule on a static mesh runs the mesh–capsule routine swapped. **In the engine** (`mot/collision/collision_dispatcher.cpp`, MOTION package 6) every routine of the table but sphere–sphere, sphere–capsule, capsule–capsule and type 7's row and column, each with its swap (deviations.md T53).

| A \ B | sphere | box | capsule | hull | mesh | 7 |
|---|---|---|---|---|---|---|
| sphere | `0x925C90` | `0x9260B0` | `0x926680` | `0x926BC0` | swap | swap |
| box | swap | `0x927D10` | `0x92A530` | `0x92CD00` | swap | swap |
| capsule | swap | swap | `0x92E3A0` | `0x92E840` | swap | swap |
| hull | swap | swap | swap | `0x92F250` | swap | swap |
| mesh | `0x91B920` | `0x91D4D0` | `0x91F5C0` | `0x923B10` | none | none |
| 7 | `0x931C10` | `0x92F360` | `0x930650` | `0x932100` | none | none |

A contact (0x30 bytes, `0x925C90`): +0 the normal from A to B, +0xC the signed separation (≤ 0 penetrating), +0x10 the point on A, +0x1C a feature id, +0x20 the point on B, +0x2C a key (0xFFFF0000 for convex pairs; triangle << 16 | patch for meshes); up to 500 a pair (`0x88BA60`).

- **Convex polytopes** [V, bit for bit under the emulator]: the box–triangle (`0x8B8830`), box–hull (`0x92CD00`) and hull–hull (`0x92F250`) routines pass two polytopes in their frames (the frames' w lanes masked) to one SAT and one clipper: box–hull (vtable `0xCB31A0`: `0x92D0E0` → `0x92CD00`; hull–box through the swap `0x903CF0`) builds the box's polytope as `0x8B8830` does, hull–hull (`0x92F340` → `0x92F250`) passes both hulls'. Under the emulator, with the game's 674 hulls built by the exe's quickhull on its side and by `ShapeConvex::build` on ours, 0 of 1,800 box–hull, hull–box and hull–hull cases each differ, and 0 of 1,500 box–triangle cases. A polytope (a hull's at its +0xB0; the box's and the triangle's built on the stack): +0 its points (12 bytes), +4 its faces (0x14 bytes: the plane's normal and offset, n·p = offset on the face, a u16 point count and the u16 index of its first point in +0xC), +8 its edges (8 bytes: two points, the two faces), +0xC the faces' points, +0x10 / +0x12 / +0x14 the u16 counts. The box's: points (hx, −hy, hz), (hx, −hy, −hz), (−hx, −hy, −hz), (−hx, −hy, hz) and the same with +hy; faces +x, −z, −x, +z, −y, +y of four points each (`0xCB27BC`), twelve edges (`0xDB5930`, filled at the first call). The triangle's: its normal (b − a) × (c − a) normalised, faces n and −n of its three points (`0xCB27B0`), three edges (`0xDB5914`), in the identity frame with its points in the world.
  - **The axis** (`0x8B86B0`): A's faces (`0x8CC1F0`: each face's plane into the world, B's point farthest along −n found in B's frame (the rows' sums), its separation from the plane; the first positive one ends the search, else the largest), then B's against A; separated when either is positive (type 3); the edge pairs only with the pair's +0x89 switch (`0x8CBC80`: A in B's frame; the pairs whose arcs cross on the Gauss map, each test beyond 1e−6; the axis the edges' cross product normalised unless shorter than 0.001, turned out of A by its two faces' normals; the largest negative separation), chosen when it beats both faces' × 0.98 + 0.01 (type 2); else A's face when it beats B's × 0.98 + 0.01 (type 0), B's otherwise (1).
  - **The contacts** (`0x893B30`): a face (`0x894190`, B's face swapped in for type 1: the contacts' normal negated and points exchanged): the reference plane in the world; B's face most opposed to it (`0x8BA5A0`, the first of equals) as the incident polygon in the world (`0x893A20`), each point's feature id ((((k & 0x3F) | ((swapped ? 6 : 2) << 6)) << 12 | incident) << 12) | reference; the reference face's side planes, each its edge × the normal normalised (`0x8934F0`); the clip (`0x90F920`: plane after plane through `0x90F9D0`, Sutherland–Hodgman with a distance within 1e−5 taken as 0, a crossing taking the outside point's feature id; nothing once fewer than three points remain); the points on or below the plane with their separations (`0x90FC70`: `0x90FDF0`), a point within 1e−4 of an earlier one replaced by the last (`0x9102F0`), four kept with the pair's +0x88 switch (`0x90FED0`, as the manifolds'). Each contact: the normal, the separation, the point on A the clipped point moved back along the normal, feature 0, key 0xFFFF0000. The edge pair (`0x893BC0`): the edges' closest points (Eberly's clamping), the normal A's edge × B's normalised and turned out of A, **the separation −(the points' distance squared)** (dimensionally odd; never reached, below).
  - The box's, the triangle's and the hulls' arithmetic is packed SSE: a direction into the world (r0·x + r1·y) + r2·z, a point ((r0·x + T) + r1·y) + r2·z, the sums (y + x) + z.
- **Box–box** (`0x92A030` → `0x927D10`) [V, bit for bit]: the faces' axes (`0x929B00`: each box's extent along the other's axes through the inverses' products (`0x8E1E30`, `0x88C560`), the separations (|t·axis| − h) − the other's extent; separated when any is positive; the best face from A's x, y, z then B's, each replacing the best when best × 0.98 + its half extent × 0.01 is below its separation; the reference face's outward normal, its index (0 +x, 1 −x, 2 +y, 3 −y, 4 +z, 5 −z) and the axis' (0–2 A's, 3–5 B's)); the reference face's four side planes, the slabs of its box's two other axes, and its plane (`0x9274E0`); the other box's face most opposed to the normal (its largest component of −(rows·n), x before y, then z) as the incident quad with feature ids (((A's axis ? 2 : 6) << 18 | a corner pair's code) << 12 | the reference face; `0x926FE0`); the clip and `0x90FC70` as above; a contact for each point with a **strictly negative** separation, feature id the point's, key 0xFFFF0000. The edge pairs (`0x9289A0`, with +0x89) aren't transcribed (below).
- **Sphere–box** (`0x926520` → `0x9260B0`) [V, bit for bit]: the box's point nearest the centre (`0x925F60`: each axis's projection clamped by MINPS(·, h) then MAXPS(·, −h), summed onto the box's origin); nothing beyond the radius; with the centre more than 1e−2 from it (the distance squared above 1e−4) one contact along it, the separation the distance less the radius; inside, one contact along the face of least depth (x before y, x and y before z), turned to the centre's side: the normal into the box, the separation −(r + depth), the point on the sphere the centre less r along the axis, on the box the centre plus the depth. Feature 0, key 0xFFFF0000. It writes its one contact without reading `max`.
- **Box–capsule** (`0x92A530`, through `0x92CC50`, which masks the frames' w lanes; the swapped entry `0x903B60` as `0x904B00`; `collide_box_capsule.cpp`, bit-exact under the emulator): the capsule's core segment, (0, ∓h, 0) through its frame, and its GJK distance to the box (`0x899D40`, below). **Apart** (distance > FLT_EPSILON): n the normalised direction from the box's closest point to the segment's; the box's face along n (`0x92C690`: the largest component of n in the box's frame, |x| < |y| picking y unless |y| < |z|, else z when |x| < |z|; the face 2·axis, + 1 when that component is negative) and its plane (`0x92B9E0`: the frame's row, negated on the negative side, offset t·n + h). When |plane normal · n| > 0.997 the segment's two ends (tagged `0x80000000 | face` and `0x81000000 | face`) are clipped by the face's four side planes in turn (`0x92B650`: the other two axes' rows, each negated then not, offsets h − row·t and row·t + h; a point is kept when its distance is ≤ 0, then, when the two are strictly on either side, the crossing p0 + (p1 − p0)·d0 / (d0 − d1) with the tag of the end outside); with two points left, each whose distance s to the face's plane is ≤ r gives a contact: the face's normal, separation s − r, on the box the point taken onto the plane, on the capsule the point − r·n, **its tag as the feature id** (0, 1 or 2 contacts; no fallback then, [known-bugs.md](../known-bugs.md) #100). Otherwise (the normal not within 0.997 of the face's, or fewer than two points left) one contact from the closest points when distance − r ≤ 0: on the capsule the segment's point − r·n, feature id 0. **Touching or crossing**: the box as a polytope (as `0x8B8830`'s) against the segment (`polytope_segment.cpp`, which capsule–hull shares). Its faces (`0x92CAB0`: each face's plane in the world, the segment's nearer end's distance (`MINPS`); the first positive one, else the largest) and, unless that's positive, its edges (`0x92C770`, in the box's frame: an edge whose two faces' normals lie on either side of the segment's direction u, their products with u multiplied below −1e−6, gives the axis edge (first point − second) × (segment's first end − second), normalised (none below 0.001 long), turned out of the box by the sum of the faces' normals, its separation from the edge's first point to the segment's first end; the first positive one, else the largest); the edge is taken when its separation is positive or beats the face's × 0.98 + 0.01 (`0x92C5D0`). A face (`0x92C0D0`): its plane, the segment clipped by its side planes (`0x8934F0`; a single point is kept when on or inside each, nothing left no contact), each point on or below the plane a contact: separation s − r, on the box the point taken onto the plane, on the capsule the point − r·n, feature id 0. An edge (`0x92BB30`): the closest points of the box's edge and the segment (the clamped parameters as Eberly's, parallel when |a·e − b²| ≤ a·1e−5), the normal edge × segment normalised and turned out of the box by its two faces' normals, **the separation −(d² + r)**, d the closest points' distance ([known-bugs.md](../known-bugs.md) #99). At most two contacts; the routine doesn't read the pair's maximum.
- **Sphere–hull** (`0x926BC0`, through `0x926F30`, which masks the frames; the swapped entry `0x904FB0` as `0x904B00`; `collide_sphere_hull.cpp`, bit for bit under the emulator with the game's hulls): the GJK distance between the hull and the sphere's centre (`0x89ED50`); beyond the radius (r < distance), no contact. Apart (distance > FLT_EPSILON): one contact, the normal n the normalised direction from the centre to the hull's closest point, separation distance − r, on the sphere n·r + c, on the hull its point. Inside: the hull's face the centre is least deep behind (each face's plane in the world, the depth −(c·n − d), the smallest, the first of equals; FLT_MAX to start), one contact: the normal −n, separation −(depth + r), on the sphere (−r)·n + c, on the hull n·depth + c. Feature id 0; one contact at most, the pair's maximum not read.
- **Capsule–hull** (`0x92E840`, through `0x92F1A0`, which masks the frames; the swapped entry `0x903E80` as `0x904B00`; `collide_capsule_hull.cpp`, bit for bit under the emulator with the game's hulls): the capsule's core segment ((0, −1, 0) and (0, 1, 0) times h through its frame) and its GJK distance to the hull (`0x8A1220`); beyond the radius, no contact. Apart: n the normalised direction from the segment's point to the hull's; the hull's face most along −n (`0x92F060`: each face's normal in the world, the largest dot product, the first of equals) and its plane; when |its normal · n| > 0.997, the segment's ends (tagged `0x80000000 | face` and `0x81000000 | face`, `0x92E7D0`) clipped by the face's side planes (`0x8936C0`: from the hull's **edges** in their order, an edge whose first face is the face running from its first point to its second, one whose second face is running back, the plane edge × face normal normalised, its offset taken at the edge's first point; `0x8934F0`, the box's, walks the face's points instead, so the order and a back edge's offset differ) as the box–capsule's clip, each plane in turn (a single point kept when its distance isn't positive); with two points left, each within the radius of the face's plane gives a contact (the normal −n_face, separation s − r, on the capsule (−n_face)·r + p, on the hull (−n_face)·s + p, its tag the feature id; no fallback then, as box–capsule's, [known-bugs.md](../known-bugs.md) #100); otherwise one contact from the closest points (the normal n, separation distance − r, on the capsule n·r + the segment's point, on the hull its point, feature id 0). Touching or crossing: the hull's polytope against the segment as box–capsule's (`0x92C5D0`, `0x92C0D0`, `0x92BB30`), with the hull the pair's B: the normal negated, on the capsule (face) the point − r·n and (edge) the segment's closest point − r·n, on the hull the other (the edge's separation −(d² + r), #99). At most two contacts; the pair's maximum not read.
- **The GJK** (`gjk.h`, `gjk_simplex.cpp`; bit for bit under the emulator): one body in three routines, each with its supports inlined: box–segment `0x899D40` (`gjk_box_segment.cpp`; the box given as `0x8CEF10`'s support object, its frame and half extents; A's feature the box corner's signs as bits 0x100 / 0x10 / 0x1 for x / y / z negative, starting from the corner (+, +, +)), hull–point `0x89ED50` and hull–segment `0x8A1220` (`gjk_hull.cpp`; the support object the hull's frame then the hull; A's support the hull's vertex furthest along −d through `0x8F6920` → `0x8F6720` (−d turned into the hull's frame), its index the feature, starting from its vertex 0; a point's feature 0). The segment's support: its second end when (p1 − p0)·d > 0, else its first (the feature 1 or 0), starting from its first. A simplex of up to four points (0x50 bytes: A's feature, B's, both support points, their difference w = B − A, the weight) starting from the supports' first points. Each step: the direction d from the simplex, taken from its first point w0 (one point −w0; two (e × −w0) × e, e = w1 − w0; three the normal (w1 − w0) × (w2 − w0), negated unless w0 · normal < 0); none (its length² below 2⁻⁴⁶) ends the search; A's support along −d, B's along d; **a feature pair already among the points added at the last step ends the search** (a cache kept from before the last reduction); the point is added and the simplex solved by Voronoi regions, only those of the newest point: two points A's region, B's, or the segment; three C's, then the edge AB (without its ends' tests), BC, CA, else the triangle (the weights the normal's dot products with the cross products of the other two points, over the normal's length²); four D's, the edges AD, CD, BD, the faces ABC, ABD, ACD, BCD (each when the fourth point's signed volume, oriented by the tetrahedron's, is ≤ 0 and the face's three weights positive; the points reordered A, C, B / A, B, D / A, D, C / B, C, D), else inside: they overlap, the search ends. Then the closest point v = Σ λ·w; when |v|² isn't below 0.999999 × the last one's, the simplex before the step is restored and the search ends; at most 16 steps. The results: the closest points Σ λ·(support points) (A's for both when inside), their distance (splat). Every operation is a packed one, the dot products summed (y + x) + z; the solver's helpers aren't inlined (`0x8D0B10` a × b, `0x879770` a dot, `0x8DF670` 1/x with w cleared, `0x8D0140` acc + w·p, `0x8D0070` a point's copy, `0x8CFF50` the simplex's).
- **The edge pairs are never reached**: their switch (the pair's +0x89) comes from a body's library flag +0x6E 0x40, which only the `.mtn` body flag 0x1000 sets (`0x7429E0`), and no `.mtn` in the data has it (`zd_physics --motion-check`). So the edge queries and contacts (`0x8CBC80` / `0x893BC0`, the hull–triangle's `0x922A80` / `0x9219D0`, the box pair's `0x9289A0`) don't run; the first two are transcribed, the others aren't.
- **Mesh against a shape** (`0x91B920` sphere, `0x91D4D0` box, `0x91F5C0` capsule, `0x923B10` hull): the tree queried with the shape's AABB in mesh space (divided by the scale); per triangle the per-triangle material filter when the mesh has one, then the triangle routine (sphere `0x8BA0B0`, box `0x8B8830`, hull `0x922790`, capsule `0x8B8E20`: a segment on one side `0x8B9630`, crossing `0x8B9000`); then **per coplanar patch only the contacts whose normal matches the deepest one's within 0.001 per component** are kept (the internal-edge fix, always on). The box's and the hull's routines take the triangle's points in the world (scaled, through the mesh's frame: ((r0·x + T) + r1·y) + r2·z) and the shape at its frame, and their contacts, from the shape to the triangle, are turned (the points exchanged, the normal negated) and keyed triangle << 16 | patch. **The box's reads the wrong triangle past 21,845** (known-bugs.md #98): it keeps 3 × the triangle's index in 16 bits (`MOVZX ECX, AX` at `0x91D8EC`), so a mesh with more triangles gives the box the points of another triangle, or of two; the hull's and the others' don't.
- **Hull–triangle** (`0x922790`) [V, bit for bit on synthetic polytopes]: the triangle's polytope as the box's routine builds it, the hull's at its +0xB0, and the polytope pairs' algorithm compiled in scalar code (`0x922610` with `0x9233D0` for the faces; `0x921940` → `0x922270` with `0x9217F0`, `0x9215A0`, then the shared `0x90F920` and `0x90FC70`): the same sums except that a point goes into the world as ((r0·x + r1·y) + r2·z) + T.
- **Capsule–triangle** (`0x8B8E20`): the triangle's normal normalize((b − a) × (c − b)) and the segment's ends' distances to its plane. Both ends on one side (`0x8B9630`): each end whose projection lies inside the triangle (each edge's test ≥ −1e−5) gives a contact at its projection when it's within the radius, its point on the capsule taken along the side's normal at the capsule's reach there (r when the other end is farther from the plane, r/sin θ up to the cosine limit L/√(L² + r²), the far cap's beyond; θ the axis' angle to the normal, L the segment's length); an end outside adds the segment's closest points to the nearest edge (both ends outside: the two nearest edges). Crossing the plane (`0x8B9000`): one contact, from the closest points of the segment and the nearest edge, or, when the segment pierces the triangle (`0x8D9BF0`, Möller–Trumbore), from the end nearest the plane to its projection, the separation −(its distance) − r. **Sphere–triangle** (`0x8BA0B0`): the triangle's nearest point to the centre (`0x8CB7D0`), one contact within the radius, the normal (b − c) × (c − a) when the centre lies on the triangle.
- Each routine's algorithm also answers whether its two shapes overlap (vt+4, which the zones' overlap records ask, 8.5): sphere–sphere `0x925EF0`, sphere–capsule `0x926B10` → `0x926970` (capsule–sphere through the swap `0x907C00`), capsule–capsule `0x92E470` → `0x92E0A0`, sphere–box `0x9265D0`, box–box `0x92A050`, MPR (`0x91ACF0`) for box–capsule and every pair with a hull, the meshes' and type 7's their own (the swapped pairs' through their swap, which copies the frames and shapes exchanged). Whether some routines keep a positive "resting distance" isn't decoded.

**Manifolds** [V]: a convex pair's (`0x909600`, 4 slots of 0x40 bytes) is **regenerated every step**, a new contact taking the old slot's normal impulse when their feature ids match (no distance matching, no breaking threshold); a mesh pair's contacts (`0x909270`) are qsorted by patch, one manifold per (shape A, shape B, patch), and a patch no longer touched loses its manifold; the match walks the manifolds in their list order as if it were the patches' (known-bugs.md #74). A run of more than 4 contacts is reduced to 4 (`0x909880` → `0x90FED0`: the extremes along the first normal's perpendicular turned by 0.6456 rad, then along the line those two span and across it). The qsort isn't stable: the order within a patch is the CRT's.

### 8.5 Overlap records: the zones [V `0x88BA60`, `0x88DF90`, `0x88D900`, `0x88BFE0`, `0x88CF30`, `0x88C4C0`, `0x88C800`]

A broadphase pair with a phantom body (proxy `+0x4A & 4`: the engine's zones) gets no contacts: the job looks its overlap record up by the serials (`0x88CC60`, a second tree at +0x28, 0x20-byte nodes, ordered by (serial B, serial A)) and makes it (`0x88DF90`) or updates it (`0x88D900`). The record (0x48 bytes, vtable `0xCB26CC`, `0x88B160`, pooled by `0x88BE80`): +8 / +0xC the bodies, +0x10 / +0x14 their serials, +0x30 / +0x34 the shape pairs that overlap (each `i | j << 16`, A's entry and B's), +0x3C the state (0 the bodies began to overlap, 1 they still do, 2 they've parted), +0x40 touched this run.

```
make (0x88DF90): sameEntity = A.entity == B.entity
    each A entry with a shape that's collidable and detects ((f >> 1) & f & 2), its frame; each such B entry that
    passes the entries' filter (8.2, A's local-only flag) and the materials' (all −1): the pair's overlap test (the
    algorithm's vt+4, 8.4); the record made at the first overlap (state 0, touched 1), each overlapping pair appended
    an entry's frame: the rotation local × body (0x8E8540, as the contacts'), the origin ((r0·l.x + r1·l.y) + r2·l.z) + t
update (0x88D900): touched = 1
    a body is active when it moves and isn't asleep, or is static and moved this step (+0x1C == the step)
    neither active: state 0 becomes 1; nothing else
    else each A entry with a shape: not detecting, its pairs taken out; else for each B entry with a shape: the pair's
        index looked up; detecting, passing the filter and overlapping: appended when missing (0x88B530), state 1;
        otherwise taken out when present (the last pair moved into its place)
    no pair left: state 2
run (0x88B9A0): before the jobs the parted records (state 2) leave the tree in its order, their rings, back to the
    pools (0x88BFE0); after the contacts' records, the jobs' new overlap records (gathered job by job, no sort) are
    linked into both bodies' rings and filed (0x88CF30), then in the tree's order an untouched record parts (state 2)
    and every touched flag is cleared (0x88C4C0)
```

A body's ring of overlap records (+0x64, `0x903250(0)` / `0x903310(0)`, the record's +0x18 / +0x1C in A's ring, +0x20 / +0x24 in B's) is the contacts' kind: a record joins an empty ring as its head, otherwise right after the head (from the head: the newest first, the oldest last), and when the head leaves, the record before it (the oldest) becomes the head. **A body's overlaps** (`0x878AB0` → `0x8E5030` → `0x9039A0`, which the engine gathers after each substep for its zones, [motion.md](motion.md) 4.8): from the ring's head, {the body, the other body, the state, the pair count} (0x10 bytes). Leaving the world (`0x88C800`) a body's contact records go first, then its overlap records (out of the tree and the rings, freed); losing a pair in the broadphase (`0x88CB10`) touches contact records only, so an overlap record whose pair is gone parts at that run's sweep and is freed at the next.

**The overlap tests** (each algorithm's vt+4, the frames' w lanes masked by `0xDB5B20`, all four lanes compared and `MOVMSKPS` = 0xF): sphere–sphere (`0x925EF0`) d = A.t − B.t, (d.y² + d.x²) + d.z² ≤ (r_B + r_A)²; sphere–capsule (`0x926970`) the centre in the capsule's frame (each row's (r.y·d.y + r.x·d.x) + r.z·d.z), its height beyond the half length max(|y| − h, 0) (`MAXPS`), (h'² + x²) + z² ≤ (r_s + r_c)²; capsule–capsule (`0x92E0A0`) the closest points of the two core segments (P − u to P + u, u = h × the frame's Y row; the parallel case when |a·e − b²| ≤ a·1e−5; the clamped parameters as Eberly's) and their distance squared, (y² + x²) + z², against (r_A + r_B)²; sphere–box (`0x9265D0` → `0x926450`) the centre in the box's frame (the rows' sums), each component's distance beyond the half extent (MAXPS with 0), (y² + x²) + z² ≤ r²; box–box (`0x92A050`) the fifteen separating axes (Gottschalk's: B in A's frame by A's rows' products with B's, t = rowDots(A, B.t − A.t); A's three axes, B's three, then A's axes × B's three at a time, the radii from |R| + 1e−5 (`0xCB37B0`, w 0)); **MPR** (`0x91ACF0`, XenoCollide's portal refinement on B − A from the centres (vt+0x34 into the world): the difference's support along n is B's along n minus A's along −n, each through the shape's support mapping (vt+0x20: box `0x879CA0` the half extents signed by the direction (a component below 0 negates), sphere `0x879E80` the direction scaled to the radius ((r, 0, 0) for a zero one), capsule `0x879D70` the same plus ±h along Y by the direction's Y, hull `0x8F66F0`) in its frame; an overlap when the centres are within 2^−14 in every lane (`0xCB3790`) or the first portal normal is, when the origin is inside the portal (0 ≤ v1·n); none when a support point isn't past the origin or the portal stops moving ((v4 − v3)·n ≤ 0); **no iteration limit**). 0 of 6,700 random cases differ from the exe's under the emulator, nor 0 of 2,100 of the pairs with a hull (sphere, box, capsule and hull against the game's 674 hulls, both orders: MPR and the swaps `0x907D60`, `0x906CE0`, `0x906E40`).

## 9. Queries

The gamecode's queries and their wrappers are [physics.md](physics.md) A.3; how a query's mask meets the data is [motion.md](motion.md) 3.1.

### 9.1 The record (0x80 bytes, `0x87CC00` and the per-type pushes `0x87D4D0` ray, `0x87D5E0` sphere, `0x87D3E0` capsule, `0x87D2F0` box) [V]

+0 the broadphase, +4 the world data, +8 the ignore count, +0xC mode << 30 | has-ignore << 28 | ignore start (mode 1 the world, 2 a list of bodies), +0x10 **flags** (params +0x08: 0 from every gamecode query; the engine's sound propagation ORs in 0x80, `0x5CF8B4`), +0x14 a dependency handle, +0x18 u64 any-mask, +0x20 u64 all-mask, +0x28 / +0x2C the material masks, +0x50 maxHits | 0x80000000 (pending), +0x58 the descriptor (+0x5C its type: 1 ray, 2 sphere, 3 capsule, 4 box; a ray's unit direction +0x60, length +0x6C, origin +0x70). A query handle's type is (handle >> 25) & 7 (`0x8D95A0`). Flags: 0x1 broadphase-only any hit, 0x2 hits from inside and exit hits, 0x4 every triangle for sweeps, 0x20 / 0x40 skip when the dependency hit / didn't, 0x80 double-sided triangles for rays, 0x200 cloth only, 0x400 no cloth, 0x80000000 filter by groups and rules instead of query flags. Without params the filter is `0xD42790` = {any −1, all 0, material any −1, all 0}; a shape with query flags 0 (group 14) is never hit.

### 9.2 Execution and the filter [V]

```
iface vt+0xFC(ctx) → 0x8D2760: the context's 9 queues (rays 0x8D1AE0, …) as jobs → 0x8E1330 → 0x8D60E0(record)
    the dependency test (+0x10 & 0x20 / 0x40)
    the world: 0x8DAA20 → the broadphase's segment walk (vt+0x40 0x913A60; an AABB query vt+0x44 0x9132D0 when two
        direction components are under 1e−4); each proxy kept when (proxy.queryFlagsOR & any) != 0 (or, with flag
        0x80000000, when the group filter passes) and the cloth flags allow it
    per candidate body, in the walk's order (rays 0x8D41F0; sweeps and overlaps their own, same filters):
        its library entity in the ignore list → skip
        the hits full and the body's AABB no nearer than the farthest kept → skip (0x8DFA30; the ray shortened)
        per shape entry, in order:
            0x8DF570: (queryFlags & any) != 0 && (queryFlags & all) == all
            0x889050 (except a mesh with per-triangle materials, filtered inside): (material.queriesFlags & matAny) != 0
                && (material.queriesFlags & matAll) == matAll
            the descriptor into shape space
            maxHits 0: shape vt+0x10, and the whole query stops at the first hit found
            else shape vt+0xC → 0x8E0A30, a sorted insert by distance
    0x8D9030 / 0x8D91F0: the hits copied in order; the status: bit 1 hit, the count = status >> 7
```

- **Order** [V `0x8E0A30`]: the hits are kept by ascending distance up to maxHits; an equal distance goes **before** the hits already kept while there's room; once full only a strictly nearer hit replaces the farthest. Overlaps come in discovery order, cut at maxHits.
- **maxHits 0** is an "any hit" test: the first hit found (not the nearest), no records; the result's vt+0x10 is true and its count 0 (the zombies' lines of sight).
- The ignore list (params vt+0xC, `0x732740`) holds an object's MOTION entities: a whole `.mtn` is ignored.
- **Candidates** [I]: without the k-d tree ([deviations.md](../deviations.md) T52) the candidates are the broadphase's proxies in their join order, each whose box meets the cast's (the segment's box; the walk's own segment test isn't transcribed) and whose query flags answer; the walk's order shows only in the order of hits at equal distances and in which hit an any-hit test finds first. A mesh's triangles are likewise tested in index order (its tree `0x886F60` isn't built either).
- **The sweeps' per-body tests** [V `0x8D47F0` a sphere, `0x8D3950` a capsule] are the ray's but for their order and frame: the proxy's kind first (1 or 0x8002), then the ignore list, then the early-out (`0x8DFB90` / `0x8DF870`: the body's box widened by the sweep's box' half extents, its centre's distance from the sweep's centre against the farthest hit, the length cut to it), the descriptor saved (`0x8CF210` / `0x8CF130`) and restored after the body (the cuts inside the body undone), and the shape's frame (`0x8E1C50` / `0x8E19F0`: the centre less the translation, the axis and the direction, each through the inverse rotation; the box about the new centre). Their candidates come from the same walk (`0x913A60`) with the sweep's box (`0x8D6250`, `0x8D5DC0`).
- **The record during a body's test** [V `0x8D41F0`]: the descriptor is saved (`0x8CF1C0`; the sweeps' `0x8CF210`, `0x8CF130`) and put back after the body; before each shape entry but the first, once the hits are full, the length is cut to the farthest kept hit; each entry gets the descriptor in its shape's frame (the body's transform times the entry's local one: the origin less the translation and the direction, both through the inverse rotation). Checked under the emulator: 500 random bodies of 1–4 entries (every shape type, random masks, materials, maxHits 0–3) against `0x8D41F0`'s chain, the hits, their order and the shortened lengths bit for bit.

### 9.3 The shapes' tests [V; I where noted]

- Ray–sphere (`0x8EF5A0`, any `0x8EF470`): analytic, the origin brought nearer first when it's at least ten diameters away (`0x8EF8B0`: the ray restarted a diameter before its closest approach, the offset added back to the distance); the normal outward. Ray–box (`0x8EDAF0`, any `0x8ED550`): slabs, a zero direction component nudged by ε = max(half extents) × 2 × 1e−5 (`0x8EDB47`), a parallel axis tested against its slab first. Ray–hull (`0x8F6AE0`, any `0x8F6960`): Cyrus–Beck against the distinct face planes (+0xA8) in fractions of the length, an entering hit needs t > 0, its distance L × t, its sub-index the face.
- **Ray–capsule** (`0x8EE890`, any `0x8EE550`; decoded with MOTION package 7): the axis along local Y from (0, −h, 0) to (0, h, 0); the ray brought near (`0x8EF1D0`, extent (r + h) × 2); the end sphere the ray meets first (`0x8EEE50`: the top one when the direction's y is negative), then the cylinder (the segment against the infinite cylinder by the closest-point quadratic, ε = the shape's vt+0x40 (its extent) × 1e−5: no hit when |a| < ε with the origin outside, or the discriminant below 0; the hit kept within h + ε of the middle along the axis), then the other end sphere when neither hit; the normal from the axis' closest point. The any-hit test compares the distance between the ray's segment and the axis (the closest points of two segments) with r.
- **A ray starting inside** a sphere, box, capsule or hull doesn't hit it (flag 0x2 adds the exit).
- **Ray–mesh** (`0x8881A0` → `0x888910`, Möller–Trumbore `0x888DB0` with a barycentric ε of 1e−5, 0 ≤ t ≤ length): the normal normalize((P1 − P0) × (P2 − P1)) from the `.geo`'s index order; **front faces only** (dot(n, dir) ≤ 0; the any-hit test `0x8883A0` < 0) unless flag 0x80 (`0x888CB7`, `0x88883F`: both faces); a mesh with per-triangle materials filters each triangle by its own (`0x888A1C`); **one hit per crossed triangle**, all sorted with the other hits, the sub-index the triangle's original index.
- **Checked under the emulator** (MOTION package 7): 30,000 random rays against the five shapes' cast and any-hit routines (`0x8EF5A0` / `0x8EF470`, `0x8EDAF0` / `0x8ED550`, `0x8EE890` / `0x8EE550`, `0x8F6AE0` / `0x8F6960`, `0x8881A0` / `0x8883A0`; 3,000 each, from 199 to 660 hits per routine), the answers and the hits' distances, points, normals and sub-indices bit for bit (`mot/queries/ray_*.cpp`).
- **Sweeps** [V, MOTION package 7]: a sphere (`0x87DCB0`: the record's +0x70 radius, +0x74 centre, +0x80 / +0x8C its box, centre ∓ r) or a capsule (`0x87D810`: +0x70 centre, +0x7C unit axis, +0x88 half length, +0x8C radius, +0x90 / +0x9C its box, centre ∓ (|axis × h| + r)) swept along the unit direction (+0x60) over the length (+0x6C). Per shape the dispatch on its type (`0x8C6AF0` a sphere, `0x8C6D50` a capsule) to one routine per pair: the shape still (A: a sphere its centre and radius, a box the identity frame and its half extents, a capsule its axis from (0, h, 0) to (0, −h, 0) and its radius, a hull the identity frame and the hull), the sweep moving (B: the centre, or the axis' ends centre ∓ axis × h, its w lane cleared) by direction × length; **conservative advancement** on their GJK distance (10 routines, `0x8C9130` sphere–sphere … `0x8CAD10` capsule–triangle, one per pair of sides: 16 GJK iterations, at most 32 steps): within the radii and the **1 mm skin** (`0xCB28B0`) at the start, **no hit** (the time 0); each step the unit direction n between the closest points, the closing speed n·(vB − vA) (none: no hit), the time advanced by (distance − radii − skin) / speed (past 1: no hit; less than 1.0000119 × the time, `0xCB28D0`: converged), both sides moved and their distance taken again (0, or within the skin: done); the hit at A's surface point (its closest point less rA·n) with the normal −n, its distance the time × the length (`0x8E09B0`, sub-index −1). Without a hit list (the any-hit test) the first hit returns. Flag 0x2 (a second cast back from the sweep's end, the time 1 − t) and 0x4 aren't used by the engine.
- **A sweep against a mesh** (`0x8C5230` a sphere, `0x8C5D10` a capsule): the tree's triangles under the swept box (`0x886F60`: the centre, the direction, the length, the box's half extents max − (max + min) × 0.5, the scale), each keyed by its vertices' least projection on the direction (the points scaled, ((s.x·x)·dx + (y·s.y)·dy) + (z·s.z)·dz) less the leading point's projection plus the radius (a capsule's leading end the one with (p1 − p0)·d above 0), sorted by a binary search (an equal key before the one met); scanned in that order until a key passes the nearest hit's distance (strictly): a triangle with its own materials filtered by the record's materials' masks, facing the sweep (n = (P1 − P0) × (P2 − P0), (n.x·dx + n.y·dy) + n.z·dz above 0 skips), the triangle's advancement (A the triangle, rA 0) kept when its time is strictly below the best (1 to start); **one hit per mesh**, the nearest triangle's, its sub-index the original index.
- **Checked under the emulator**: the 10 advancement routines (3,000 cases), the two dispatches against the five shapes (2,200 cases, with and without a hit list), and the per-body tests (`0x8D47F0`, `0x8D3950`: 1,000 cases of 1–6 bodies with up to 3 entries each, meshes included), bit for bit (`mot/queries/sweep_*.cpp`, `world_sweeps.cpp`).
- **Overlaps** (`0x8C6C60`): 0x5C-byte results (`0x8D9980`): the body, shape index, entity, triangle, material, points, normal, depth.
- **Sphere overlaps with flags 0** [V, grenade piece 3]: `0x880650` / `0x880EA0` → `0x8D66F0` → `0x8D5640` → `0x8DEAF0`. Static/rigid candidates, ignored entities, query masks and material masks use the existing filters. Each shape is tested in its world frame; pair vt+8 (`0x91ACD0`, sphere/box vtable `0xCB313C`, sphere/capsule `0xCB3150`) forwards to the same vt+4 overlap test used for phantom contacts. One record per intersecting shape (`0x8D98C0`), in discovery order, stops at maxHits; maxHits 0 returns any-hit without records. No contact points or sorting. The engine interface queues the query in its requested context. `motion_overlap` checks 11 boundary/filter/count cases. [I] The broadphase order, missing mesh/type-7 pairs and flag-8 contact reports remain T201; the grenade consumes body wrappers only.

### 9.4 The hit [V `0x8E0A30`, `0x7348A0`]

The library's (0x38 bytes): +0 the entity, +4 / +8 the body, +0xC / +0x10 the shape's index, +0x14 the triangle (original index) or a hull's face, −1 for primitives, +0x18 the material, +0x1C the world position, +0x28 the world normal, +0x34 **the distance in metres** along the cast (a sweep's fraction × length, `0x8E09B0`). The position and normal are the shape-space hit through the shape's world frame. The engine's (`0x7348A0`): +4 the engine's entity (its vt+4 is the `.mtn` modifier), +8 the engine's body wrapper, +0xC the engine's shape wrapper, +0x10 the shape's index, +0x14 the triangle, +0x18 the material's +0x10, +0x1C the position, +0x28 the normal, +0x34 the distance. ([physics.md](physics.md) A.3.2 had +4 / +8 / +0xC one slot off.) Its methods: vt+0xC the surface (`0x7347D0` → `0x645540`), vt+0x10 the game material (`0x7346F0` → `0x645210`), vt+0x14 the object (`0x734760`: the entity's modifier's +0x20); the body kind the gamecode reads is the entity's vt+0xC (`0x72DE40` → `0x7510C0`: its modifier's rank among its object's MOTION components) and the part the body wrapper's vt+8 (`0x725990`: its index in its entity).

## 10. Proposed names (not applied)

World and islands: `0x877890 mot_World_Create`, `0x890A50 mot_World_Construct`, `0x8E3EC0 mot_WorldDesc_Construct`, `0x877990 mot_World_Step`, `0x891610 mot_World_Collide`, `0x891B50 mot_World_Solve`, `0x890C60 mot_World_WakeBody`, `0x891C60 mot_World_BuildCallbackRows`, `0x90DB30 mot_ActionTree_Update`, `0x8831F0 mot_Module_FireActivationEvents`, `0x882020 mot_Module_Construct`, `0x88E830 mot_IslandManager_Construct`, `0x890620 mot_IslandManager_Solve`, `0x8902F0 mot_IslandManager_SortIslands`, `0x88F390 mot_Island_CompareRowCount`, `0x8907D0 mot_IslandManager_Worker`, `0x890930 mot_IslandManager_CollectSleeping`, `0x88F370 mot_IslandManager_ClearEvents`, `0x88FB50 mot_IslandManager_AddContacts`, `0x88ECC0 mot_IslandManager_WakeIsland`, `0x88FA70 mot_IslandManager_MergeBodies`, `0x88EF80 mot_IslandManager_UpdateBody`, `0x88EDF0 mot_IslandManager_WakeAll`, `0x88AB60 mot_JobManager_Run`, `0x8FB750 mot_Island_AddPair`.

Solver: `0x90D7F0 mot_Island_Solve`, `0x90A290 mot_Solver_Allocate`, `0x90A3F0 mot_Solver_Configure`, `0x90CF70 mot_Solver_Run`, `0x90D210 mot_Solver_InitBodies`, `0x90D4C0 mot_Solver_SetupContacts`, `0x90C6D0 / 0x90BD90 mot_Solver_SetupContact{1,2}Body`, `0x90B4C0 / 0x90AA60 mot_Solver_SetupPatchContact{1,2}Body`, `0x90A030 mot_Material_CombineFriction`, `0x90D470 mot_Solver_SetupJoints`, `0x936030 / 0x9344D0 / 0x9358C0 / 0x9363C0 / 0x937120 mot_Solver_Setup{PointToPoint,SixDof,Hinge,Spherical,CcdContact}`, `0x954C20 mot_Solver_AddLimitRow`, `0x955D40 mot_Solver_AddMotorRow`, `0x9557D0 mot_Solver_AddOrientationMotor`, `0x9342A0 mot_RowSolver_Run`, `0x932C60 mot_RowSolver_Prepare`, `0x9331E0 mot_RowSolver_Iteration`, `0x934050 / 0x933C20 mot_RowUnilateral_Solve{1,2}`, `0x954570 / 0x954150 mot_RowFriction_Solve{1,2}`, `0x953F70 / 0x953CB0 mot_PatchFriction_Solve{1,2}`, `0x952090 / 0x951C70 mot_RowBounded_Solve{1,2}`, `0x90D170 mot_Solver_StoreContactImpulses`, `0x90D0E0 mot_Solver_WriteBackVelocities`.

Bodies: `0x878D90 mot_StaticBody_Create`, `0x8801F0 mot_RigidBody_Create`, `0x8FB7E0 mot_Island_Finish`, `0x8FC350 mot_Island_TrySleep`, `0x8FB880 mot_Island_IntegrateVelocities`, `0x8ED270 mot_RigidBody_UpdateSleepTimer`, `0x8EC3F0 mot_RigidBody_Integrate`, `0x8E6D60 mot_Body_UpdateAabb`, `0x8EC160 / 0x8EBB80 mot_RigidBody_Deactivate/Activate`, `0x8E6BA0 mot_RigidBody_SetKeyframed`, `0x8E54B0 mot_Body_SetKeyframedFlag`, `0x8EC930 mot_RigidBody_SetMass`, `0x8ECB10 mot_RigidBody_ComputeInertia`, `0x878B90 mot_Body_SetCanSleep`, `0x878C60 mot_Body_SetGravityDisabled`, `0x87FC10 mot_Body_ApplyImpulseAtPoint`, `0x87FE40 / 0x87FEA0 mot_Body_MoveTo{Position,Transform}`, `0x877EE0 mot_Proxy_Construct`, `0x8E43B0 mot_Entity_AddBody`, `0x8E56D0 mot_Body_AddShape`, `0x8E5410 mot_Body_SetPhantom`, `0x87BB20 mot_Material_Construct`, `0x87BD10 mot_Material_Create`.

Joints and CCD: `0x87C200 / 0x87C2D0 / 0x87C3A0 / 0x87C4B0 mot_{SixDof,Hinge,PointToPoint,Spherical}_Create`, `0x87C740 mot_Hinge_SetMotorValue`, `0x90E760 mot_Ccd_QueueSweeps`, `0x90E4F0 mot_Ccd_CreateContacts`, `0x90E700 mot_Ccd_RemoveContacts`.

Collision: `0x88B750 mot_CollisionFilter_Test`, `0x914970 mot_BroadPhase_TestPair`, `0x8E2610 mot_DynamicTreeBroadPhase_Construct`, `0x913230 mot_DynamicTreeBroadPhase_Update`, `0x913A60 mot_DynamicTreeBroadPhase_CastSegment`, `0x9132D0 mot_DynamicTreeBroadPhase_QueryAabb`, `0x915BD0 mot_KdTree_FindNode`, `0x911E10 mot_KdTree_InsertProxy`, `0x916420 mot_KdTree_Maintain`, `0x8E3410 mot_BroadPhase_RadixSortPairs`, `0x912970 mot_BroadPhase_DiffPairs`, `0x911FF0 / 0x915450 / 0x914930 mot_BroadPhase_Add/Remove/IsExcludedPair`, `0x88AFC0 mot_NarrowPhase_Construct`, `0x88B9A0 mot_NarrowPhase_Run`, `0x88BA60 mot_NarrowPhase_Worker`, `0x88D0B0 mot_NarrowPhase_CollideBodies`, `0x906720 mot_CollisionDispatcher_Init`, `0x88C150 mot_CollisionDispatcher_Get`, `0x909600 mot_Manifold_Update`, `0x909270 mot_MeshManifolds_Update`, `0x925C90 mot_Collide_SphereSphere`, `0x927D10 mot_Collide_BoxBox`, `0x92F250 mot_Collide_ConvexConvex`, `0x91B920 / 0x91D4D0 / 0x91F5C0 / 0x923B10 mot_Collide_Mesh{Sphere,Box,Capsule,Convex}`, `0x8B8E20 mot_Collide_CapsuleTriangle`, `0x91ACF0 mot_Mpr_Intersect`, `0x881980 mot_ConvexHull_CreateFromPoints`, `0x8F5BC0 mot_QuickHull_Build`, `0x8F7B40 mot_ConvexHull_Construct`, `0x917500 mot_ConvexPolytope_Create`, `0x917A40 mot_ConvexPolytope_MergeCoplanarFaces`, `0x8F9300 mot_ConvexHull_BuildFacePlanes`, `0x8FA840 mot_ConvexHull_ComputeProperties`, `0x8F8C30 mot_ConvexHull_ComputeMassProperties`, `0x8F6720 mot_ConvexHull_SupportIndex`, `0x881D10 mot_TriMesh_Create`, `0x887860 mot_MeshData_Construct`, `0x887C50 mot_MeshData_RemoveDegenerates`, `0x889A10 mot_MeshData_BuildPatches`, `0x889880 mot_MeshData_BuildTree`.

Queries: `0x87E790 mot_World_Cast`, `0x87D990 / 0x87DCB0 / 0x87D810 / 0x87D6D0 mot_World_Cast{Ray,Sphere,Capsule,Box}`, `0x87CC00 mot_QueryRecord_Init`, `0x8D2760 mot_QueryContext_Run`, `0x8D60E0 mot_Query_Execute`, `0x8DAA20 mot_Query_BroadPhase`, `0x8D2C50 mot_Query_TestCandidates`, `0x8D41F0 mot_RayQuery_TestBody`, `0x8DF570 mot_QueryFilter_TestShape`, `0x889050 mot_QueryFilter_TestMaterial`, `0x8E1020 mot_QueryFilter_TestRules`, `0x8E0A30 mot_QueryHits_InsertSorted`, `0x8D91F0 mot_QueryResult_CopySorted`, `0x8E09B0 mot_CastHit_Emit`, `0x8C9130 / 0x8C7FC0 / 0x8CA230 / 0x8C89C0 / 0x8CA950 mot_ConservativeAdvance_{PointPoint,BoxPoint,SegmentPoint,HullPoint,TrianglePoint}`, `0x8C9790 / 0x8C82E0 / 0x8C9B10 / 0x8C8D50 / 0x8CAD10 mot_ConservativeAdvance_{PointSegment,BoxSegment,SegmentSegment,HullSegment,TriangleSegment}`, `0x8C6AF0 / 0x8C6D50 mot_{Sphere,Capsule}Cast_Shape`, `0x8BC5D0 / 0x8BB990 / 0x8BD400 / 0x8BC110 mot_SphereCast_{Sphere,Box,Capsule,Convex}`, `0x8BCB60 / 0x8BBB60 / 0x8BCE50 / 0x8BC2E0 mot_CapsuleCast_{Sphere,Box,Capsule,Convex}`, `0x8C5230 / 0x8C5D10 mot_{Sphere,Capsule}Cast_TriMesh`, `0x8D47F0 / 0x8D3950 mot_{Sphere,Capsule}Query_TestBody`, `0x8DFB90 / 0x8DF870 mot_{Sphere,Capsule}Query_BeyondFarthest`, `0x8E1C50 / 0x8E19F0 mot_{Sphere,Capsule}Query_ToShapeFrame`, `0x87DCB0 / 0x87D810 mot_World_Cast{Sphere,Capsule}Descriptor`, `0x8EF5A0 / 0x8EDAF0 / 0x8EE890 / 0x8F6AE0 mot_{Sphere,Box,Capsule,Convex}_RayCast`, `0x8EF470 / 0x8ED550 / 0x8EE550 / 0x8F6960 mot_{Sphere,Box,Capsule,Convex}_RayCastAny`, `0x8EF8B0 / 0x8EF1D0 mot_{Sphere,Capsule}_BringRayNear`, `0x8EEE50 mot_Capsule_RayCastCap`, `0x8881A0 / 0x8883A0 mot_TriMesh_RayCast/RayCastAny`, `0x888DB0 mot_RayTriangle`, `0x8DFA30 mot_RayQuery_BeyondFarthest`, `0x8CF1C0 mot_RayQuery_SaveDescriptor`.

## 11. Open questions

- The readers of the description's +0x1E, +0x1F, +0x20; who fills the CCD tree (S+0x7C) and which engine flag sets a shape's bit 0x10.
- The 6-DOF's rows (`0x9344D0`, types 16–21): no data uses them.
- Whether the orientation motor's linear part (5.4, known-bugs.md #75) was meant.
- The module callback with the slept and woken bodies (+0x1C): its registrant.
- The bit-exact behaviour of the CRT's `powf`, `sinf`, `cosf`, and the `rcpps` refinement in `0x7267B0`.
- Library type 7's identity; a positive "resting distance" in some contact routines (`MOTION_WorldRestingDistanceSet` names one); the k-d tree's split heuristic (`0x915E10`).
- Whether the DLL ever sets a query's all-mask (+0x18): it never sets the flags (params +0x08; the engine's sound propagation does, 9.1).
