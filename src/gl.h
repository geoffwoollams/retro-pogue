// The parts of OpenGL 3.3 that are used, found when there is a context.
#pragma once

#include <GL/gl.h>
#include <GL/glext.h>

#define POGUE_GL(X) \
  X(PFNGLACTIVETEXTUREPROC, ActiveTexture) X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLBINDBUFFERPROC, BindBuffer) \
  X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) X(PFNGLBINDSAMPLERPROC, BindSampler) X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) \
  X(PFNGLCOMPILESHADERPROC, CompileShader) X(PFNGLCREATEPROGRAMPROC, CreateProgram) X(PFNGLCREATESHADERPROC, CreateShader) \
  X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLDELETESHADERPROC, DeleteShader) \
  X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) \
  X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) \
  X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X(PFNGLLINKPROGRAMPROC, LinkProgram) \
  X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLUNIFORM1FPROC, Uniform1f) X(PFNGLUNIFORM1IPROC, Uniform1i) \
  X(PFNGLUNIFORM2FPROC, Uniform2f) X(PFNGLUSEPROGRAMPROC, UseProgram)

// Those of OpenGL 1.1: linked they would keep the program from starting where there is no OpenGL, even for its other commands
#define POGUE_GL_FIRST(X) \
  X(BindTexture) X(Clear) X(ClearColor) X(ColorMask) X(DeleteTextures) X(Disable) X(DrawArrays) X(Enable) X(GenTextures) \
  X(GetString) X(PixelStorei) X(PolygonMode) X(ReadPixels) X(Scissor) X(TexImage2D) X(TexParameteri) X(TexSubImage2D) X(Viewport)

namespace pogue::gl {
#define X(name) extern decltype(&::gl##name) name;
POGUE_GL_FIRST(X)
#undef X
#define X(type, name) extern type name;
POGUE_GL(X)
#undef X
// Whether all of them are there
bool Find(void* (*find)(const char* name));
} // namespace pogue::gl
