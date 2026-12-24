#include "gl.h"

namespace pogue::gl {

#define X(name) decltype(&::gl##name) name;
POGUE_GL_FIRST(X)
#undef X
#define X(type, name) type name;
POGUE_GL(X)
#undef X

bool Find(void* (*find)(const char* name))
{
  bool all = true;
#define X(name) all = (name = reinterpret_cast<decltype(name)>(find("gl" #name))) && all;
  POGUE_GL_FIRST(X)
#undef X
#define X(type, name) all = (name = reinterpret_cast<type>(find("gl" #name))) && all;
  POGUE_GL(X)
#undef X
  return all;
}

} // namespace pogue::gl
