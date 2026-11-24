"""Generate engine/src/Abi/AiFunctionTable.h, the AI function table as the engine hands it to
the gamecode library (docs/engine.md, The gamecode library).

The table is a struct whose members sit at their ABI index (data/abi_map.csv, from
AIFunctionsMapping.txt), with null padding between them, so the gamecode calls it the way
Ghidra shows the DLL's calls: g_AIFunctionTable->DYN_SpeedSet(dyn, &v). ENTRIES below lists the
functions the engine implements, with the signature traced from the DLL's call sites and the
exe's native (the AI's integers are 64-bit, floats 32-bit, vectors and matrices by pointer). To
add one, add its line here and run:

  python tools/abi_table.py

What's still missing, measured against what the DLL calls (abi_map.csv's dll_call_sites):

  python tools/abi_table.py --coverage            per module prefix (DYN, OBJ, SND, ...)
  python tools/abi_table.py --coverage DYN        that module's functions, most called first
"""

import csv
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'engine/src/Abi/AiFunctionTable.h'

# (index, return type, parameters, what it does; exe native when abi_map.csv has none)
ENTRIES = [
    (1487, 'void', 'MDF* skeleton, i64 joint, const Gear::Mat4* matrix',
     "copy a bone's local rotation, preserving translation and homogeneous components", None),
    (1998, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out', "local horizon; zero for an unknown bone", None),
    (1205, 'i64', 'MDF* par', "sum of live particles across sub-systems; zero with no first sub-system", '0x007edb00'),
    (1894, 'void', 'MDF* skeleton, i64 joint, const Gear::Mat4* matrix',
     "a bone's world matrix converted through its parent's inverse", '0x007165f0'),
    (1999, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out', "local sight; zero for an unknown bone", '0x00718b90'),
    (2000, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out', "local banking; zero for an unknown bone", '0x00716ea0'),
    (2006, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out', "world banking; zero for an unknown bone", '0x00715700'),

    (40, 'i64', 'MDF* kit', "the current action node's finished byte (+0xAB), exe 0x7F7020", None),
    (41, 'i64', 'MDF* kit', "the current action node's number (+0xA6), -1 for 0xFFFF, exe 0x7F71A0", None),
    (1585, 'i64', 'const char16_t* text, const Gear::Vec3* position, i64 option, i64 viewport',
     "a numbered viewport UTF-16 string displayed for `option` seconds (a float's bits; negative: until released), "
     "its number (-1: none) returned (the menu cursor at DLL 0x10009A60 ignores it, Exec_DisplayText's 0x1001F880 takes it)",
     '0x6758F0 -> 0x517C30'),
    (1597, 'void', 'i64 index, i64 position, const char16_t* text',
     'text inserted into numbered entry `index` at a visible-character position (negative: the end)',
     '0x6764D0 -> 0x517690'),
    (1599, 'void', 'MAT* material',
     'select STR font pages from a visual material, exe 0x6766C0 -> 0x517890', '0x6766C0'),
    (451, 'i64', 'MDF* event, i64 track', 'event track running bit, except disabled flag 0x1000 (0x7725C0)', '0x007725c0'),
    (452, 'void', 'MDF* event', 'enable every event track without rewinding (0x772760)', '0x00772760'),
    (453, 'void', 'MDF* event, i64 track', 'enable one event track without rewinding (0x772920)', '0x00772920'),
    (454, 'void', 'MDF* event', 'reset every event track to its start state (0x772A80 -> 0x6FF5E0)', '0x00772a80'),
    (463, 'void', 'MDF* event', 'stop every event track through its type cleanup (0x773DA0)', '0x00773da0'),
    (2196, 'i64', 'MDF* event', 'greatest running event-track frame (0x772320 -> 0x6FF0D0)', '0x00772320'),
    (2719, 'void', 'MDF* event', 'empty PC native (0x829D80)', '0x00829d80'),
    (1788, 'i64', 'const Gear::Vec3* position, i64 max, i64 unused, u32* previous, i64 previousCount',
     "the actor's sector list and the world's active counts (0x602340)", '0x006c9820'),
    (616, 'OBJ*', 'i64 list, i64 world, i64 index, i64 flags',
     "the index-th object of list `list` in world 0 (m_ListFlagInit bit 1 << list; weather lists 5/6)", '0x6CC520'),
    (617, 'i64', 'i64 list, i64 world',
     "the number of objects in list `list` in world 0 (weather lists 5/6)", '0x6CC5F0'),
    (2704, 'i64', 'i64 inst, i64 level, const char* typeName',
     "whether a material-animation layer is of the named class (weather excludes K3D_material_Refraction from opacity)", None),
    (38, 'i64', 'MDF* kit, i64 list, i64 index', "a crossed sound signal's m_soundId (the bank's item)", None),
    (39, 'i64', 'MDF* kit', "the current action node's father is a blend node (0x77BCB0)", None),
    (48, 'void', 'MDF* kit, Gear::Vec3* out',
     "the current action node's magic-box move over its last goForward (its +0x50's T row, the object's axes)", None),
    (49, 'void', 'MDF* kit, Gear::Vec3* out',
     "the current action node's magic-box turn over its last goForward (its +0x50's Y row)", None),
    (53, 'void', 'MDF* kit, i64 action, i64 flags',
     "the current action node (+0x10B4) plays the action (0x77BE50), as ACT_NodeActionSet does", None),
    (72, 'i64', 'MDF* kit', "the current action node's current item, -1 for none", None),
    (95, 'void', 'MDF* kit, MDF* source, i64 flags, i64 from, i64 to',
     "the source kit component's actions from..to (at most 999) into the kit's table (0x8062D0): every slot, "
     "flags 1 only the empty ones, 2 only from the source's set ones", '0x7FBC10'),
    (96, 'void', 'MDF* kit, i64 action, i64 item, Gear::Vec3* out',
     "the magic box's final position of an item that plays a track list; out untouched for a tree item", None),
    (123, 'i64', 'MDF* kit, i64 tree, i64 node', "the action node's action, -1 for none (tree 0: the component's)", None),
    (126, 'void', 'MDF* kit, i64 tree, i64 node, i64 action, i64 flags',
     "the action node plays the action, through a transition unless flags has 4 (0x77BE50)", None),
    (127, 'void', 'MDF* kit, i64 tree, i64 node, f32 speed', "the action node's play speed (0 ignored)", None),
    (128, 'i64', 'MDF* kit, i64 tree, i64 type, i64 parent',
     "a new node of that type (2 action, 3 item, 4 anim, 5 mix...) under parent, the root for 0; the node", None),
    (152, 'f32', 'MDF* kit, i64 tree, i64 node', "the node's ratio (+0x18), -1 without a kit", None),
    (153, 'void', 'MDF* kit, i64 tree, i64 node, f32 ratio', "the node's ratio (its vt+0x24)", None),
    (157, 'void', 'MDF* kit', "the component's tree emptied", None),
    (158, 'i64', 'MDF* kit, i64 node, i64 item', "the tree of the action node's item node `item`", None),
    (159, 'f32', 'MDF* kit, i64 action, i64 item',
     "the item's track list's m_speed times its f32_FreqMul (0 for an item with a tree)", None),
    (198, 'void', 'i64 viewport, const Gear::Vec3* in, Gear::Vec3* out',
     "the inverse of CAM_View3Dto2D (0x48C510): the screen point (x and y from 0 to 1, z the depth) back to the world", None),
    (199, 'void', 'i64 viewport, const Gear::Vec3* position, Gear::Vec3* out',
     "the point in the viewport's view (0x48C7A0): x and y from 0 to 1 across the screen (2^31 behind), z its depth", None),
    (200, 'void', 'i64 viewport, Gear::Vec3* out',
     "the view's banking vector (0x649ED0: negative viewport column at +0x40, the source object's Z)", None),
    (202, 'void', 'i64 viewport, i64 set, i64 clear',
     "the viewport's flags (+0x164, 0x6155A0) = (flags & ~clear) | set, the integers' low words", None),
    (204, 'void', 'i64 viewport, f32 focal', "the viewport's vertical field of view (rad), clamped to 0.05..2.8", None),
    (205, 'void', 'i64 viewport, Gear::Vec3* out',
     "the view's horizon vector (0x64A280: viewport column at +0x30, the source object's X)", None),
    (208, 'void', 'i64 viewport, OBJ* camera', "the viewport's view from the camera object's matrix", None),
    (209, 'void', 'i64 viewport, Gear::Vec3* out', "the viewport's view position (+0x60..+0x68: its camera's)", None),
    (210, 'void', 'i64 viewport, f32 x, f32 y, f32 w, f32 h',
     "the viewport's rectangle on its display (+0x154..+0x160: x, y, width, height)", None),
    (211, 'void', 'i64 viewport, Gear::Vec3* out',
     "the view's sight vector (0x64AA40: viewport column at +0x50, the source object's Y)", None),
    (404, 'void', 'MDF* dyn, i64 set, i64 clear', "the DYN's crossable mask (+0x2BC) |= set, &= ~clear", '0x7B2460'),
    (405, 'i64', 'MDF* dyn', "the DYN's flags (+0x308; 0x10000000: its last apply ran out of iterations)", None),
    (406, 'void', 'MDF* dyn, i64 set, i64 clear', "the DYN's flags |= set, &= ~clear", None),
    (407, 'void', 'MDF* dyn, Gear::Vec3* friction', '', None),
    (408, 'void', 'MDF* dyn, f32 minSpeed', '', None),
    (409, 'void', 'MDF* dyn, f32 minTraction', '', None),
    (410, 'void', 'MDF* dyn, f32 timeToStop', '', None),
    (411, 'void', 'MDF* dyn, const Gear::Vec3* friction', '', None),
    (413, 'void', 'MDF* dyn, const Gear::Vec3* gravity', '', None),
    (415, 'i64', 'MDF* dyn', 'a ground report in the last apply (0 or 1)', None),
    (416, 'i64', 'MDF* dyn', 'a wall report in the last apply (0 or 1: its report flags +0x40 & 1)', None),
    (420, 'void', 'MDF* dyn, i64 count', 'the collision passes per apply', None),
    (422, 'void', 'MDF* dyn, f32 maxStep', '', None),
    (425, 'i64', 'MDF* dyn, i64 n, i64 typeMask, i64 field',
     "an integer field of the n-th kept report of that type (1 wall, 2 ground; 0x7BA2E0): 200 its flags, 201 / 202 its "
     "layer-0 / layer-1 material's id / sound id, 203..205 the layer-0 material's two parameters and crossable mask, "
     "206 its COB's modifier, 207 its shape's index; 0 when there's none", None),
    (426, 'void', 'MDF* dyn, i64 n, i64 typeMask, i64 field, Gear::Vec3* out',
     "a vector field of the n-th kept report of that type (1 wall, 2 ground); out untouched when there's none", None),
    (429, 'void', 'MDF* dyn, Gear::Vec3* speed', '', None),
    (430, 'void', 'MDF* dyn, const Gear::Vec3* speed', '', None),
    (431, 'void', 'MDF* dyn, Gear::Vec3* traction', "the DYN's traction (+0x2F0)", '0x7B4E20'),
    (432, 'void', 'MDF* dyn, const Gear::Vec3* traction', '', None),
    (433, 'void', 'MDF* dyn, OBJ* object',
     "the DYN stops colliding with the object's COBs, and the object's DYN with the DYN's owner (lists +0x2AC)", None),
    (434, 'void', 'MDF* dyn, OBJ* object', 'undoes DYN_UnColAdd', None),
    (436, 'void', 'MDF* dyn, f32 wallCos', '', '0x007b5510'),
    (439, 'i64', 'MDF* dyn, i64 zdm', "a shape's flags (byte 1 of its record), -1 past the last", '0x007b5ae0'),
    (440, 'void', 'MDF* dyn, i64 zdm, i64 set, i64 clear', "a shape's flags |= set, &= ~clear", None),
    (441, 'void', 'MDF* dyn, i64 zdm, Gear::Vec3* position',
     "a shape's centre in the world (its object's rotation, then its position); out untouched past the last", None),
    (442, 'void', 'MDF* dyn, i64 zdm, Gear::Vec3* center', "a shape's centre, object space; out untouched past the last", None),
    (443, 'void', 'MDF* dyn, i64 zdm, const Gear::Vec3* center', "a shape's centre, object space", None),
    (444, 'f32', 'MDF* dyn, i64 zdm',
     "a shape's size: a sphere's radius, a box's largest extent, an ellipsoid's largest radius; -1 past the last", None),
    (445, 'void', 'MDF* dyn, i64 zdm, const Gear::Vec3* size', '', None),
    (447, 'i64', 'MDF* dyn, i64 zdm', "the ZDM's shape type (byte 0 of its 0x28-byte record), -1 past the last", None),
    (582, 'i64', 'i64 virtualKey', 'the key went down since the last frame', None),
    (583, 'i64', 'i64 virtualKey', 'the key went up since the last frame', '0x006bdcc0'),
    (584, 'i64', 'i64 virtualKey', 'the key is held (a Windows virtual key)', '0x006bdd80'),
    (585, 'i64', 'i64 buttonMask', 'the mouse button went down since the last frame', None),
    (586, 'i64', 'i64 buttonMask', 'the mouse button went up since the last frame', None),
    (589, 'i64', 'i64 buttonMask', 'the mouse button is held (1 left, 2 right, 4 middle; 8 the wheel up, 16 down: 0x45F0F0)', None),
    (591, 'void', 'Gear::Vec3* move', "the mouse's move since the last frame, in counts (x right, y down)", None),
    (603, 'void', 'i64 ratio', "the render's ratio (DAT_00D93F68 +4), the integer's low word", None),
    (612, 'i64', 'MDF* light', "the light modifier's .lig type byte (+0xC0)", None),
    (620, 'i64', 'MDF* visual, i64 sub',
     "the material animation instance of the visual's .mat entry `sub` (0x4D0B30): the one registered, else a new one "
     "(0x4EB000: the .mta's layers and its libraries' appended) registered by the render list; 0 when no element takes it", None),
    (621, 'f32', 'i64 inst, i64 level, i64 param',
     "a layer's float parameter (0x499C30: the class's vt+0x68; SplashRabbids 0x1C the clock, 0x1D the threshold, 0x1E the "
     "opacity), -1 without an instance", None),
    (622, 'i64', 'i64 inst, i64 level, i64 param',
     "a layer's integer parameter (0x499D00: 0x10000001 active, 0x10000002 the layer count, else the class's vt+0x78), "
     "-1 without an instance", None),
    (625, 'void', 'i64 inst, i64 level, i64 param, f32 value',
     "a layer's (-1: every layer's) float parameter, through the render list (command 4, 0x4997B0)", None),
    (628, 'void', 'i64 inst, i32 level, i64 param, i32 value',
     "0x10000001: a layer (-1: every layer) on or off, else the class's integer parameter, through the render list "
     "(command 7, 0x499850)", None),
    (649, 'i64', 'MAT* mat', "how many entries the .mat has (+0xA)", None),
    (652, 'void', 'MDF* modifier, i64 apply', "the modifier's apply flag 2 set or cleared (its vt+0x9C on a change)", None),
    (653, 'void', 'MDF* modifier, i64 render',
     "the modifier's render flag 8 set or cleared (its vt+0xA0 on a change while its object renders)", '0x00752be0'),
    (655, 'i64', 'MDF* modifier', "the modifier's component class (+0x10)", None),
    (656, 'f32', 'MDF* modifier, i64 param, i64 index',
     "a modifier's float parameter (vt+0x8C with param | index << 16; a light's 1: its multiplier)", None),
    (657, 'i64', 'MDF* modifier, i64 param, i64 index',
     "a modifier's integer parameter (vt+0x88 with param | index << 16; a PAR modifier's 0x32: its sub-system count, "
     "0x33: a sub-system, the sub-FX handle)", '0x007531d0'),
    (659, 'i64', 'MDF* modifier', "the modifier's ID (+0x14, its header's mu16_ID)", None),
    (661, 'i64', 'MDF* modifier', "the modifier's apply flag (+0xC & 2)", '0x007536e0'),
    (665, 'OBJ*', 'MDF* modifier', "the modifier's object (+0x20)", None),
    (668, 'void', 'MDF* modifier, i64 param, i64 index, f32 value',
     "sets a modifier's float parameter (vt+0x80; a light's 1: its multiplier)", None),
    (669, 'void', 'MDF* modifier, i64 param, i64 index, i64 value',
     "sets a modifier's integer parameter (vt+0x7C; a light's 2 / 3: enable / disable)", None),
    (671, 'void', 'MDF* modifier, i64 param, i64 index, const Gear::Vec3* value',
     "sets a modifier's vector parameter (vt+0x84; EFF forwards to 0x531930)", '0x007545e0'),
    (743, 'f32', 'f32 x', '|x| (ANDPS with the sign mask 0xC6A7C0)', None),
    (744, 'f32', 'f32 a, f32 b, f32 t', 'a + (b − a) × t, t clamped to 0..1', None),
    (745, 'f32', 'f32 x', 'cos(x) (__libm_sse2_cosf)', None),
    (746, 'f32', 'MathCurve* curve, f32 x', 'the curve at x (k3d::Curve::evaluate, 0xB61450)', None),
    (748, 'f32', 'MathCurve* curve', "the curve's last x", None),
    (749, 'f32', 'MathCurve* curve', "the curve's largest y", None),
    (750, 'f32', 'MathCurve* curve', "the curve's first x", None),
    (757, 'f32', 'f32 a, f32 b', 'b when a − b < 0, else a', None),
    (759, 'f32', 'f32 a, f32 b', 'b when b − a < 0, else a', None),
    (761, 'i64', 'f32 value', '1 when |value| <= 0.0001 (0xC94B14), else 0', None),
    (778, 'i64', 'i64 a, i64 b', 'the larger of the two (signed)', None),
    (779, 'i64', 'i64 a, i64 b', 'the smaller of the two (a signed 64-bit compare: b when b < a, or equal high halves '
                                 'and b <= a in the low halves, else a)', None),
    (826, 'i64', 'const Gear::Vec3* v', '1 when each component is within 0.0001 (0xC94B14) of 0 (0x498CB0), else 0', None),
    (764, 'f32', 'f32 min, f32 max', "min + (max - min) × the engine's random table's next value (Gear::randomTable)", None),
    (777, 'i64', 'i64 value', "the low half's absolute value (CDQ, XOR, SUB), sign-extended", None),
    (781, 'i64', 'i64 min, i64 max',
     "the engine's shared generator's next value (DAT_00D91CC0 stepped) modulo |max - min|, plus min (the low halves)",
     None),
    (782, 'i64', 'i64 min, i64 max',
     "the seeded generator's next value modulo (max - min), plus min (mth::randomSeed, DAT_00D91EB8 vt+0x2C)", None),
    (805, 'void', 'i64 seed',
     "the seeded generator seeded with the low word (mth::randomSeed, DAT_00D91EB8 vt+0x10, 0xB92C10)", None),
    (789, 'void', 'const Gear::Vec3* axis, f32 angle, Gear::Mat4* out',
     "the rotation of the angle about the unit axis as a matrix (0xB62C90: through its quaternion)", None),
    (812, 'void', 'const Gear::Vec3* from, const Gear::Vec3* to, f32 t, Gear::Vec3* out',
     "from turned toward to by t of the angle between them (0xB6C220 -> 0xB6BE70, t clamped to 0..1), its length "
     "the lerp of theirs", None),
    (814, 'f32', 'Gear::Vec3* a, Gear::Vec3* b', "the distance: a − b's length (single precision, 0x478EA0's (x² + y²) + z², then its square root)", None),
    (823, 'f32', 'Gear::Vec3* v', "the vector's length (0x478EA0: (x² + y²) + z², then its square root)", None),
    (927, 'i64', 'MDF* network, i32* out, i64 capacity, i64 options, i64 start, i64 end', '', None),
    (918, 'void', 'MDF* network, i64 rank, Gear::Vec3* out', '', None),
    (917, 'OBJ*', 'MDF* network, i64 rank', '', None),
    (905, 'i64', 'MDF* network', 'node count (+0x38)', None),
    (1052, 'i64', 'OBJ* object', 'mu8_ApplyPrio, the rank the object pass runs it at', None),
    (1053, 'void', 'OBJ* object, i64 rank', '', None),
    (1055, 'void', 'OBJ* object, Gear::Vec3* out',
     "the centre of the object's bounding volume (0x631930's +0; [I] zero for an object without one here: the run-time objects')", None),
    (1057, 'void', 'OBJ* object, Gear::Vec3* out',
     "the object's bounding box's max corner, its own axes from its position (0x631930's +0x18; [I] zero for an object without one here)", None),
    (1058, 'void', 'OBJ* object, Gear::Vec3* out',
     "the object's bounding box's min corner (0x631930's +0xC; [I] as OBJ_BVMaxGet)", None),
    (1059, 'i64', 'OBJ* object, i64 viewport, Gear::Vec3* min, Gear::Vec3* max',
     "the object's bounding box (0x631930) projected into the viewport's view (0x48AEA0): the 2D box around its eight "
     "corners (x, y from 0 to 1, z the depth); 1 when a corner is on screen, else 0", None),
    (1061, 'void', 'OBJ* object, Gear::Vec3* out',
     "the initial transform's banking (+0x60 of 0x633B70's block: the copy kept with control flag 0x80, else the current)", None),
    (1062, 'void', 'OBJ* object, const Gear::Vec3* banking, const Gear::Vec3* sight',
     "the object's axes from a banking and a sight (0xB63390: Z the banking, Y the sight, X = Y x Z, Y = Z x X), its position kept "
     "(0x62FA40)", None),
    (1145, 'void', 'OBJ* object, f32 x, f32 y, f32 z',
     "the object's scale (its script 0x6D2900): with a scale already, or one neither 0 nor 1, the drawn matrix "
     "diag(x, y, z) times the rotation, which the rotation sets keep (0x62FB10 -> 0x62FD60; within 1e-4 of 1 the "
     "scale goes)", '0x6D2AC0'),
    (1066,'void', 'OBJ* object, i64 apply', 'the object applies or not (control bit 8)', None),
    (1068, 'void', 'OBJ* object, i64 on', 'the object keeps an old transform (run-time control bit 0x100, 0x62E600)', None),
    (1069, 'void', 'OBJ* object, i64 render', 'the object renders or not (control bit 0x20, 0x63E620)', None),
    (1070, 'void', 'OBJ* object, i64 set, i64 clear',
     'the run-time control flags |= set, &= ~clear, then the applied and rendered bits (0x632BA0, 0x632D10)', None),
    (1072, 'i64', 'OBJ* object', "the object's custom bits (+0x20, from mu32_CustomBitsInit)", None),
    (1074, 'void', 'OBJ* object, i64 set, i64 clear', "the object's custom bits (+0x20) |= set, then &= ~clear", None),
    (1080, 'OBJ*', 'OBJ* model', 'a new object in the world, copied from a model object with its modifiers', None),
    (1088, 'OBJ*', 'OBJ* object', "the object's father in its hierarchy (+0xC's +8), null for none", None),
    (1090, 'void', 'OBJ* object', "the object out of its father's hierarchy (0x62F1D0 with none)", None),
    (1091, 'void', 'OBJ* object, OBJ* father', "the object follows `father` from where it is (0x62F1D0)", None),
    (1096, 'i64', 'OBJ* object', "the object applies (run-time control flag 0x400)", None),
    (1097, 'i64', 'OBJ* object', "the object is a copy OBJ_Duplicate made (+0x18 & 0x10000000)", None),
    (1098, 'i64', 'OBJ* object', "the object is being destroyed (+0x18 & 2)", None),
    (1099, 'i64', 'OBJ* object', "the object renders (run-time control flag 0x40)", None),
    (1105, 'MDF*', 'OBJ* object, i64 type, i64 index',
     'the index-th modifier of that type (component class: 6 SKL, 15 action kit, 21 DYN, 69 AI), null if none', None),
    (1106, 'MDF*', 'OBJ* object, i64 type, i64 id',
     "the modifier of that type with that ID (its header's mu16_ID, 0x633930), null if none", '0x00754830'),
    (1109, 'MDF*', 'OBJ* object, i64 rank', "the object's modifier at that rank (+0x28), null past the last", None),
    (1110, 'i64', 'OBJ* object', "how many modifiers the object has (+0x2C)", None),
    (1115, 'OBJRef*', 'OBJ* object', "a reference to the object (+0x5C, made once), which resolves to null once it's destroyed", None),
    (1116, 'void', 'OBJ* object, Gear::Vec3* out', "the old transform's position (0x633B20 +0x80)", None),
    (1118, 'void', 'OBJ* object, Gear::Vec3* out', "the transform's position (+0x80, the block brought up to date first)", '0x006d0510'),
    (1119, 'void', 'OBJ* object, Gear::Vec3* out', "the initial transform's position (+0x80)", None),
    (1121, 'void', 'OBJ* object, const Gear::Vec3* position', 'placed, not moved: the DYN sweeps from here next time', None),
    (1123, 'void', 'OBJ* object, OBJ* to', "the object moved to `to`'s position (zd_OBJ_SetPosition(+0x80, 1, 1), `to`'s block brought up to date first)", None),
    (1124, 'void', 'OBJ* object, OBJ* to', "the object takes `to`'s transform (0x62F880 with its block)", None),
    (1125, 'i64', 'OBJ* object', "mu8_ApplyAlwaysPrio (+0x25), the render rank", None),
    (1126, 'void', 'OBJ* object, i64 rank', "mu8_ApplyAlwaysPrio (+0x25), the render rank", None),
    (1153, 'void', 'OBJ* object, Gear::Vec3* out', "the transform's sight (+0x50, the block brought up to date first)", None),
    (1154, 'void', 'OBJ* object, Gear::Vec3* out', "the initial transform's sight (+0x50)", None),
    (1210, 'i64', 'i64 subFx, i64 param, i64 index',
     "a sub-system's parameter (0x84A030: 0xE its emission over without particles, or dead)", '0x007ee3f0'),
    (1212, 'void', 'i64 subFx, i64 param, i64 index, f32 value', '', None),
    (1213, 'void', 'i64 subFx, i64 param, i64 index, i64 value',
     "sets a sub-system's parameter (0x84A950: 0x3A emitting, 0x3D stop)", '0x007ee810'),
    (1329, 'void', 'i64 filter, i64 a, i64 b, i64 c, i64 d',
     "a filter queued in the world's query context for the next zone or ray query (0x63C7C0)", None),
    (1381, 'OBJ*', 'OBJRef* ref', "the object a reference names (0x606D50), null once it's destroyed", None),
    (1473, 'void', 'MDF* skeleton, i64 joint, Gear::Mat4* out',
     "a bone's world matrix (0x6379F0) without its translation; the object's world matrix for an unknown bone", None),
    (1474, 'void', 'MDF* skeleton, i64 joint, const Gear::Mat4* m',
     "a bone's world rotation: its local's 3x3 becomes m against its parent's world matrix (the object's for a "
     "root) inverted, its translation kept; its children follow", None),
    (1477, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out',
     "a bone's world translation (0x6379F0); the object's position for an unknown bone", None),
    (1478, 'void', 'MDF* skeleton, i64 joint, const Gear::Vec3* t', "a bone's world translation: its local's translation becomes t through its parent's world matrix (the object's for a root) inverted, its rotation kept; its children follow", None),
    (1499, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out',
     "a bone's translation in the object's space; 0 for an unknown bone", None),
    (1500, 'void', 'MDF* skeleton, i64 joint, const Gear::Vec3* t',
     "a bone's translation in the object's space (its local's, against its parent's); its children follow", None),
    (1517, 'i64', 'i64 instance', "the instance's state: 0 none or ended, 1 playing, 3, 5, 8 (slib::ai vt+0x74)", None),
    (1522, 'void', 'i64 instance, i64 id, f32 value',
     "ids 0x6E..0x7D: the instance's parameter id - 0x6E; ids 0x96..0xB5: global parameter id - 0x96 (slib::ai vt+0x88)", None),
    (1525, 'i64', 'MDF* kit, i64 item',
     "plays item `item` of the kit's bank 0 with no owner (0x812720(kit, 0, item, 0, 1): SND_Play's with flags 0); the instance",
     None),
    (1528, 'void', 'i64 instance', 'stops the instance (slib::ai vt+0x68; its fade-out inserts run)', None),
    (1538, 'i64', 'MDF* kit, i64 item, OBJ* owner, i64 flags',
     "plays item `item` of the kit's bank 0 (0x812720; flags bit 1: SLib's play flag 2), the kit its switch owner, "
     "following `owner`; the instance", None),
    (1547, 'void', 'MDF* kit, i64 item, OBJ* owner, i64 flags',
     "the instances of the kit's bank 0 item that follow `owner` (none: those that follow nothing) stopped "
     "(0x812880(kit, 0, item, owner) -> slib::ai vt+0x14; their fade-out inserts run); the flags unread. Registered "
     "with its name at 0x80CE61", '0x812470'),
    (1605, 'void', 'MDF* table, i64 shape',
     "the table's shape (0x69EC70 with shape + 1): its objects copied and linked to their bones; -1 none", None),
    (1613, 'i64', 'f32 since, f32 duration', 'the game clock is at least `duration` past `since`', None),
    (1616, 'f32', '', 'the game clock, seconds (DAT_00D93A58: + dt each frame)', None),
    (1617, 'f32', '', "the frame's dt (DAT_00D93A64)", None),
    (1692, 'u32', 'MDF* visual', "the visual instance's draw mask (vi +0x18)", '0x007da590'),
    (1693, 'void', 'MDF* visual, i64 set, i64 clear', "the visual instance's draw mask (vi +0x18) |= set, &= ~clear", None),
    (1752, 'void', 'MDF* visual, u32 rgba', "the render instance's packed RGBA colour (0x4D3300)", '0x007db1e0'),
    (1756, 'void', 'MDF* visual, f32 x, f32 y, f32 z', "the render instance's extra colour/vector (vi +0xD8)", '0x007db7b0'),
    (1758, 'MAT*', 'MDF* visual', "the visual's .mat: the .vii's own (vi +0x94), else its visual's (+0x98 +0x14)",
     '0x007db960'),
    (1798, 'i64', '', "the world table's count (PTR_DAT_00D32724 +0x10)", None),
    (1813, 'MDF*', 'i64 world, i64 type, i64 index',
     "world `world`'s Nth own modifier of that class (u16), null for none (0x6A2980)", None),
    (1812, 'MDF*', 'i64 type, i64 id',
     "the worlds' own modifier of that class (u16) and ID, the worlds from the last one (0x6CC350 -> 0x6A2900), null for none",
     None),
    (1815, 'void', 'i64 level, i64 unused, i64 now, i64 flag',
     "the world's pause of level 0 or 1 (0x601720: its objects out of the pass, the physics stopped), at once when "
     "now or flag, else at the end of the world's frame (+0x7608)", None),
    (1822, 'void', '', "the world's reinit at the end of its frame (+0x7600; 0x601880: its own modifiers' vt+0x1C and "
     "vt+0xCC)", None),
    (1825, 'void', 'i64 level, i64 unused, i64 now, i64 flag', "the unpause, as WOR_PauseApply (0x6021F0, +0x760C)", None),
    (1829, 'i64', 'MDF* zde', "the zone's custom bits (+0x38)", '0x007e1490'),
    (1830, 'void', 'MDF* zde, i64 set, i64 clear', "the zone's custom bits |= set, then &= ~clear", None),
    (1833, 'void', 'MDF* zde, Gear::Vec3* out', "the zone's box max, from its centre (0x75D150; a sphere's: its radius, 0, 0)",
     '0x00809c80'),
    (1834, 'void', 'MDF* zde, Gear::Vec3* out', "the zone's box min, from its centre (0x75D240; a sphere's: its radius, 0, 0)",
     '0x00809dc0'),
    (1838, 'void', 'MDF* zde, Gear::Vec3* out', "the zone's centre in the world (0x75CFA0)", '0x00809f00'),
    (1839, 'void', 'MDF* zde, Gear::Vec3* out', "the zone's centre, the object's space (0x75D090)", None),
    (1842, 'f32', 'MDF* zde', "a sphere's radius, a box's largest extent (0x75D390)", None),
    (1848, 'i64', 'MDF* zde', "the zone's shape (+0x32: 0 a sphere, 1..3 a box; [I] 0 without a zone, which the exe reads through)", None),
    (1843, 'void', 'MDF* zde, const Gear::Vec3* size',
     "the zone's size (0x75E150: a sphere's radius size.x; a box's corners the centre -/+ size / 2), its body's shape rebuilt", None),
    (1845, 'void', 'MDF* zde, i64 layer', "the zone's layer (+0x30; its body moved to it, 0x75E5D0)", None),
    (1886, 'i64', 'MDF* skeleton, i64 joint', "the skeleton has the bone (0x635660 != -1)", None),
    (1888, 'void', 'MDF* skeleton, i64 joint, Gear::Mat4* out',
     "a bone's local matrix (against its parent), the identity for an unknown bone", '0x00717460'),
    (1890, 'void', 'MDF* skeleton, i64 joint, Gear::Mat4* out',
     "a bone's matrix in the object's space (joint: the bone name's hash)", '0x00719480'),
    (1891, 'void', 'MDF* skeleton, i64 joint, Gear::Mat4* out', "a bone's world matrix", '0x007158e0'),
    (1892, 'void', 'MDF* skeleton, i64 joint, const Gear::Mat4* m',
     "a bone's local matrix; the owners recomputed at the next access, so its children follow", None),
    (1893, 'void', 'MDF* skeleton, i64 joint, const Gear::Mat4* m',
     "a bone's matrix in the object's space; its children follow", None),
    (1949, 'void', 'OBJ* object, const Gear::Vec3* v, Gear::Vec3* out',
     "a vector through the object's matrix, without its translation (scale included)", None),
    (1950, 'void', 'OBJ* object, const Gear::Vec3* v, Gear::Vec3* out',
     "a vector into the object's axes: through its rotation transposed (0x478360), without its translation", None),
    (1954, 'i64', 'MDF* kit, i64 action, i64 item', "the item's u16_CustomFlags", None),
    (1956, 'f32', 'MDF* kit, i64 action, i64 item',
     "an action's length, every item's (-1) or one's: its repeats x its track list's span / its speed (0x8071F0, 0x8367B0)", None),
    (1957, 'i64', 'MDF* kit, i64 action', 'the kit has that action (0 or 1)', None),
    (1960, 'i64', 'MDF* kit, i64 action', "the action's item count", None),
    (1965, 'void', 'MDF* kit, i64 node', "the component's current action node (+0x10B4)", None),
    (2004, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out',
     "a bone's world X axis (its world matrix's first row), zero for an unknown bone", None),
    (2005, 'void', 'MDF* skeleton, i64 joint, Gear::Vec3* out',
     "a bone's world Y axis, its sight (its world matrix's second row), zero for an unknown bone", None),
    (2250, 'void', 'OBJ* object, OBJ* from, i64 type, i64 id',
     "a copy of from's modifier of that class and ID inserted among the object's by class order (0x631C70)", None),
    (2272, 'void', 'MDF* kit, i64 tree, i64 key, f32 value', "a tree variable's value", None),
    (2328, 'i64', 'MDF* kit, i64 list', 'how many signals of the list the anims crossed (0 without the list)', None),
    (2329, 'i64', 'MDF* kit, i64 list, i64 index', "a crossed type-0 signal's id", None),
    (2330, 'i64', 'MDF* kit, i64 list, i64 index', "a crossed signal's type (0 an id, 1 a sound)", None),
    (2331, 'f32', 'MDF* kit, i64 list, i64 index', "a crossed signal's weight (its anim's share of the pose)", None),
    (2333, 'f32', 'MDF* kit, i64 list, i64 index', "a crossed signal's length (s)", None),
    (2334, 'i64', 'MDF* kit, i64 list, i64 index', "a crossed signal's flags (1 in, 2 out, 4 cut)", None),
    (2336, 'i64', 'MDF* kit, i64 list, i64 index', "the action a crossed signal's anim plays for", None),
    (2344, 'i64', 'MDF* table, i64 channel, OBJ* object',
     "the object linked to the bone (0x6A0580: skinned on the table's skeleton when it has a skinned visual and no skeleton, else rigid); the link's serial", '0x0073a010'),
    (2345, 'void', 'MDF* table, i64 link', 'the link undone (0x6A09F0), its object kept', None),
    (2346, 'void', 'MDF* table, i64 link, const Gear::Mat4* offset', "the link's offset from its bone (its +0x14)", None),
    (2376, 'OBJ*', 'OBJ* object', "the object's owner (+0x58's first word: a table link's owner), null for none", None),
    (2386, 'void', 'MDF* kit, i64 tree, i64 node, Gear::Vec3* out',
     "the node's magic-box move over its last goForward (its +0x50's T row, +0x80)", None),
    (2401, 'i64', 'MDF* zde, OBJ** out, i64 max',
     "the objects the zone's body overlaps in the sweep-and-prune pairs whose position is inside the zone (through the "
     "queued filters), at most max; how many", None),
    (2402, 'i64', 'MDF* zde, OBJ** out, i64 max',
     "the objects the zone's body overlaps in the sweep-and-prune pairs (through the queued filters), at most max; how many",
     None),
    (2404, 'i64', 'MDF* zde, MDF** out, i64 max',
     "the zone modifiers the zone's body overlaps in the sweep-and-prune pairs (through the queued filters), at most max; how many",
     None),
    (2406, 'i64', 'MDF* zde, const Gear::Vec3* position',
     'the zone is active and the world point is inside it (0x775D90: its body vt+0x94)', None),
    (2409, 'void', 'OBJ* object, i64 v0, i64 v1',
     "each of the object's modifiers' vt+0x5C(v0, v1) (0x632B40): the visual's queues render command 0x45 "
     "for its instance (0x756450), most others do nothing (0xBC68D0)", None),
    (2411, 'OBJ*', 'OBJ* model, const Gear::Vec3* position',
     "OBJ_Duplicate with the model's transform at that position (0x633320 with the block)", None),
    (2413, 'void', 'i64 on, u32 colour',
     "the screen's uncovered part cleared (0x479180: +0x2E4 on unless both words are 0) with the colour (+0x2E8)", None),
    (2414, 'void', 'OBJ* object', 'the object destroyed (0x6CDCF0 with 1)', None),
    (2426, 'void', 'i64 offset', "the levels of detail's offset (DAT_00D9717C, a byte)", None),
    (2429, 'OBJ*', 'MDF* table, i64 channel, i64 id',
     "the object the table links to that bone (its name's hash) with that id (0x6A0D50), null for none", '0x0073ac20'),
    (2458, 'i64', 'MDF* skeleton, i64 joint', "the bone's index in the skeleton (0x635660), -1 for none", None),
    (2476, 'i64', 'MDF* kit, i64 tree, i64 node', "the action node's action has ended (+0xAB)", None),
    (2478, 'i64', 'OBJ* object, i64 type', 'how many modifiers of that type the object has (0x633F00)', None),
    (2485, 'void', 'i64 inst, i64 level, i32 owner, const Gear::Vec3* direction, const Gear::Vec3* position, f32 size, '
     'i64 a, i64 b, i32 c',
     "nothing: on PC the native is an empty function (0x829D80, shared with EVE_Skip); the DLL's one call "
     "(Shape_Manager 0x10274020, the holes' flush) pushes its +0x1C, a world direction and position, the hole's size "
     "and 0, 0xB0008, 0", None),
    (2608, 'OBJ*', 'i64 key', "the world's object of that key (DAT_00DB9258 vt+0x28), null when it has none", None),
    (2645, 'i64', 'MDF* par', "every sub-system of the PAR modifier is dead (its generator's state 5)", None),
    (2692, 'i64', 'MDF* table', "the table's shape count (0x6A0DF0)", None),
    (2693, 'i64', 'MDF* table', "how many objects the table's shape links hold (0x6A0E10)", None),
    (2694, 'i64', 'MDF* table, OBJ** out, i64 count', "the shape links' objects into out (zeroed first), at most count; how many", None),
    (2695, 'i64', 'MDF* kit, i64 tree, i64 node', 'the action node plays a transition action (+0xAA)', None),
    (2696, 'i64', 'MDF* kit, i64 tree, i64 node',
     "the action pending after the transition action (+0xA8), 0xFFFF for none", None),
    (2698, 'i64', 'MDF* kit, i64 action, i64 item, f32 time, i64 bone, Gear::Mat4* out',
     "the bone's own transform (its channels, by hash) in the item's track list at `time` past its start; 1 for a "
     "track-list item, 0 otherwise", None),
    (2699, 'i64', 'MDF* visual, i64 sub, i64 level',
     "the group (+0x14) of level `level` of the instance the .mat entry `sub` would have (0x4D2610: the .mta's layers, then "
     "its libraries'), 0 for none", '0x007d5880'),
    (2701, 'i64', 'MDF* kit, i64 list, i64 index',
     "a crossed sound signal stops when it's left (m_flags & 2)", None),
    (2702, 'i64', 'MDF* kit, i64 list, i64 index',
     "a crossed sound signal's m_mdfRank (the sound kit's rank)", None),
    (2703, 'i64', 'MDF* table, i64 link', 'the link exists', None),
    (2705, 'i64', 'MDF* kit, i64 list, i64 index', 'm_channel', ''),
    (2706, 'void', 'i64 inst, i64 level, const TextureProjectorDesc* desc, i64 rank, u64 attach',
     "a projection added to a layer (the render list's command 12, 0x7D4910 -> 0x4EAF80 -> 0x499A30: a level past "
     "the last is refused, the layer's vt+0x8C, which only K3D_material_Projector has, 0x4FD980: four slots, the "
     "oldest replaced, the projector's matrix taken into the bone `rank`'s space with attach); the rank and attach "
     "read as 32-bit", None),
    (2711, 'i64', 'MDF* kit, i64 tree, i64 key', 'the tree has that variable (0 or 1)', None),
    (2715, 'i64', 'MDF* visual, i64 sub, const MaterialRef* material',
     "the visual's material animation for one element, copied from the specified .mta (0x4D0C90)", '0x007d5420'),
    (2718, 'i64', 'MDF* kit, i64 list, i64 index', "a crossed sound signal's m_soundBank (the kit's bank)", None),
    (2720, 'i64', 'MDF* visual, i64 inst, i64 level', "the group (+0x14) of the instance's level `level` (0x4D2710), 0 past the last",
     None),
    (2724, 'OBJ*', 'MDF* table, i64 channel, i64 id, Gear::Mat4* bind',
     "a copy of the table's shape object of that bone and id (0x6A0D50; 0x633320(1, 0, 1), 0x632560), placed by the inverse of "
     "the bone's bind matrix (the .skn's, its object space, into `bind`) composed with its own transform; null without one", None),
    (2725, 'i64', 'i64 level, i64 second', "the world's pause of level 0 (0, 0) or 1 (1, 0) is on (+8 & 0x1000 / 0x2000)", None),
]


def main():
    abi = {int(r['index']): r for r in csv.DictReader(open(ROOT / 'data/abi_map.csv'))}
    count = max(abi) + 1
    lines = [
        '#pragma once',
        '',
        '// The generator lays this file out (one entry per line, its comment after it): clang-format leaves it alone.',
        '// clang-format off',
        '',
        '#include <cstddef>',
        '',
        '#include "Abi/Handles.h"',
        '#include "Gear/Math/Math.h"',
        '',
        '// The AI function table (docs/recon.md, Engine <-> gamecode contract): the engine\'s functions the',
        '// gamecode calls, at the indices of AIFunctionsMapping.txt (data/abi_map.csv). The DLL gets it from',
        '// ai::EngineInterface (vt+0xC) at start, keeps it in its global 0x1035C308 and calls through it:',
        '// `mov reg,[0x1035C308]; call [reg + index*4]`, which Ghidra shows as',
        '// `g_AIFunctionTable->DYN_SpeedSet(dyn, &v)`. This struct is that array: each function the engine',
        '// implements is a member at its ABI index, every other slot is null (the `unused<from>To<to>` padding).',
        '// Generated by tools/abi_table.py; entries in index order.',
        '//',
        '// Types as the DLL pushes them: the AI\'s integers are 64-bit (two pushes, results in EDX:EAX),',
        '// floats are 32-bit, vectors and matrices go by pointer. Each comment gives the ABI index and the',
        '// exe\'s native entry (the plain cdecl function the DLL calls; its script wrapper is in abi_map.csv).',
        'namespace ai {',
        '',
        'struct AIFunctionTable {',
    ]
    prev = 0
    for idx, ret, params, what, native in sorted(ENTRIES, key=lambda e: e[0]):
        row = abi[idx]
        if idx > prev:
            lines.append('    void* unused%dTo%d[%d];' % (prev, idx - 1, idx - prev))
        nat = row['exe_native'] if native is None else native
        if native == '':  # '' marks an entry whose comment names no native
            comment = '// %d' % idx
        else:
            comment = '// %d, exe %s' % (idx, ' -> '.join('0x' + h[2:].upper().lstrip('0') for h in nat.split(' -> ')) if nat else '?')
        if what:
            comment += ': ' + what
        lines.append('    %s (*%s)(%s);  %s' % (ret, row['name'], params, comment))
        prev = idx + 1
    lines.append('    void* unused%dTo%d[%d];' % (prev, count - 1, count - prev))
    lines += [
        '};',
        '',
        '// The table has a slot for every index of AIFunctionsMapping.txt.',
        'constexpr size_t kAIFunctionCount = %d;' % count,
        'static_assert(sizeof(AIFunctionTable) == kAIFunctionCount * sizeof(void*));',
    ]
    for idx, *_ in sorted(ENTRIES, key=lambda e: e[0]):
        lines.append('static_assert(offsetof(AIFunctionTable, %s) == %d * sizeof(void*));' % (abi[idx]['name'], idx))
    # The members' names and indices, which the engine checks AIFunctionsMapping.txt against at the start
    # (LyN/AiNative/Engine.cpp, Engine::verifyFunctionsMapping)
    lines += [
        '',
        "// The members' names at their indices, in index order: what the engine compares AIFunctionsMapping.txt with at the",
        '// start (LyN/AiNative/Engine.cpp, Engine::verifyFunctionsMapping).',
        'struct FunctionIndex {',
        '    const char* name;',
        '    int index;',
        '};',
        '',
        'inline constexpr FunctionIndex kFunctionIndices[] = {',
    ]
    for idx, *_ in sorted(ENTRIES, key=lambda e: e[0]):
        lines.append('    {"%s", %d},' % (abi[idx]['name'], idx))
    lines += [
        '};',
        '',
        'inline constexpr size_t kFunctionIndexCount = sizeof(kFunctionIndices) / sizeof(kFunctionIndices[0]);',
    ]
    lines += ['', '}  // namespace ai', '']
    OUT.write_text('\n'.join(lines))


def coverage(prefix=None):
    """How much of what the DLL calls the engine implements: functions and call sites."""
    rows = list(csv.DictReader(open(ROOT / 'data/abi_map.csv')))
    done = {idx for idx, *_ in ENTRIES}
    used = [r for r in rows if int(r['dll_call_sites'] or 0) > 0]
    if prefix:
        mine = [r for r in used if r['name'].split('_')[0] == prefix]
        for r in sorted(mine, key=lambda r: -int(r['dll_call_sites'])):
            mark = 'x' if int(r['index']) in done else ' '
            print('[%s] %4s  %-40s %5s call sites' % (mark, r['index'], r['name'], r['dll_call_sites']))
        return
    by = defaultdict(lambda: [0, 0, 0, 0])  # functions used, implemented, call sites, covered
    for r in used:
        b = by[r['name'].split('_')[0]]
        n = int(r['dll_call_sites'])
        b[0] += 1
        b[2] += n
        if int(r['index']) in done:
            b[1] += 1
            b[3] += n
    total = [sum(b[i] for b in by.values()) for i in range(4)]
    print('%-10s %9s %12s' % ('module', 'functions', 'call sites'))
    for name, b in sorted(by.items(), key=lambda kv: -kv[1][2]):
        print('%-10s %4d / %-4d %5d / %-5d' % (name, b[1], b[0], b[3], b[2]))
    print('%-10s %4d / %-4d %5d / %-5d' % ('total', total[1], total[0], total[3], total[2]))


if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == '--coverage':
        coverage(sys.argv[2] if len(sys.argv) > 2 else None)
    else:
        main()
