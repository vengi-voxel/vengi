/**
 * @file
 */

#pragma once

struct lua_State;

namespace voxelformat {

const char *luaImporterMeta();
void registerLuaImportBindings(lua_State *s);

} // namespace voxelformat
