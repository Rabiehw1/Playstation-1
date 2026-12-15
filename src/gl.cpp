// See gl.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "gl.h"

#include <SDL.h>

namespace scarab::gl
{
#define SCARAB_GL_DEFINE(type, name, symbol) type name = nullptr;
SCARAB_GL_FUNCTIONS(SCARAB_GL_DEFINE)
#undef SCARAB_GL_DEFINE

const char *load()
{
#define SCARAB_GL_LOAD(type, name, symbol)                                                                             \
	name = reinterpret_cast<type>(SDL_GL_GetProcAddress(#symbol));                                                     \
	if (!name)                                                                                                         \
		return #symbol;
	SCARAB_GL_FUNCTIONS(SCARAB_GL_LOAD)
#undef SCARAB_GL_LOAD
	return nullptr;
}
} // namespace scarab::gl
