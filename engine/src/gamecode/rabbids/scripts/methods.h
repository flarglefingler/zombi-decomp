#pragma once

#include <span>

#include "abi/reflx.h"
#include "rabbids/interfaces.h"
#include "rabbids/scripts/trigger.h"
#include "reflx/reflection.h"

// The script methods' common parts (docs/gameplay/flow/scripts.md 2): their registration with the
// class registrator right after their class (vt+0x28 with a static record {name, hash(name), 0,
// function}: sharedLib::TriggerExec's 0x10027890), and what their bodies share: the parameters' view
// and the object references they name.
namespace rabbids {

// The records registered for the class (their hashes filled in first): the registrator keeps
// pointers to them, so they're static. [I] Only the methods the gamecode mirrors are registered: a
// trigger naming another stays unbound (its run -2: a test never true, an exec never run;
// docs/deviations.md)
void methodsRegister(const char* className, std::span<reflx::zd_Method> methods);

// The trigger's parameters (m_fileBuffer's tree) for a method's view; an invalid view without one
// (a method's "no parameters" path: it returns 0)
const reflx::View* methodParams(const reflx::zd_MethodParams* p);
// 0x6688B0 passes SCR calls as a 140-byte struct of class 0xA423B612, instead of a Trigger.
std::span<const u8> methodStock(const reflx::zd_MethodParams* p);
u32 stockWord(std::span<const u8> stock, size_t offset);

// An object a parameter names (a key: the world's object of it, ai::EngineInterface's
// zd_LevelObjectGet), null when it names none or the world has none (the handle's test: +8 > 0, +4)
zd_OBJ* paramObject(const reflx::View& v, const char* name);
// An array of object keys' objects (m_objects): every element, null for one the world doesn't have
std::vector<zd_OBJ*> paramObjects(const reflx::View& v, const char* name);

}  // namespace rabbids
