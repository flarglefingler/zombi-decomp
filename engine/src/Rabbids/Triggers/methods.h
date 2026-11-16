#pragma once

#include <span>

#include "Abi/Reflection.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/Reflection/Reflection.h"

// The script methods' common parts (docs/gameplay/flow/scripts.md 2): their registration with the
// class registrator right after their class (vt+0x28 with a static record {name, hash(name), 0,
// function}: sharedLib::TriggerExec's 0x10027890), and what their bodies share: the parameters' view
// and the object references they name.
namespace rabbids {

// The records registered for the class (their hashes filled in first): the registrator keeps
// pointers to them, so they're static. [I] Only the methods the gamecode mirrors are registered: a
// trigger naming another stays unbound (its run -2: a test never true, an exec never run;
// docs/deviations.md)
void methodsRegister(const char* className, std::span<reflx::Method> methods);

// The trigger's parameters (m_fileBuffer's tree) for a method's view; an invalid view without one
// (a method's "no parameters" path: it returns 0)
const reflx::View* methodParams(const reflx::MethodParams* p);

// 0x6688B0 passes SCR calls as a 140-byte struct of class 0xA423B612, instead of a Trigger.
std::span<const u8> methodStock(const reflx::MethodParams* p);

// The same stock for a method that writes its results into it (Exec_ZombieInfoGet, 0x1023CE50):
// the SCR caller reads them back from its own stock after the call.
std::span<u8> methodStockOut(const reflx::MethodParams* p);
u32 stockWord(std::span<const u8> stock, size_t offset);
f32 stockFloat(std::span<const u8> stock, size_t offset);
void stockWordSet(std::span<u8> stock, size_t offset, u32 value);

// An object field of the stock (an OBJ* on PC, 0x1000B810's handle on it): null without one
// (ai::EngineInterface's scrObjectGet, docs/deviations.md T108)
OBJ* stockObject(std::span<const u8> stock, size_t offset);
void stockObjectSet(std::span<u8> stock, size_t offset, OBJ* object);

// An object a parameter names (a key: the world's object of it, ai::EngineInterface's
// levelObjectGet), null when it names none or the world has none (the handle's test: +8 > 0, +4)
OBJ* paramObject(const reflx::View& v, const char* name);

// An array of object keys' objects (m_objects): every element, null for one the world doesn't have
std::vector<OBJ*> paramObjects(const reflx::View& v, const char* name);

}  // namespace rabbids
