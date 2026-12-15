// The OpenGL 3.3 core functions Scarab itself uses, loaded through SDL.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#ifdef _WIN32
#include <windows.h>
#endif
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>

namespace scarab::gl
{
#ifndef APIENTRYP
#define APIENTRYP APIENTRY *
#endif
// OpenGL 1.0 / 1.1 functions have no pointer types in glext.h.
typedef void(APIENTRYP PFN_GenTextures)(GLsizei, GLuint *);
typedef void(APIENTRYP PFN_DeleteTextures)(GLsizei, const GLuint *);
typedef void(APIENTRYP PFN_BindTexture)(GLenum, GLuint);
typedef void(APIENTRYP PFN_TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void(APIENTRYP PFN_TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
typedef void(APIENTRYP PFN_TexParameteri)(GLenum, GLenum, GLint);
typedef void(APIENTRYP PFN_PixelStorei)(GLenum, GLint);
typedef void(APIENTRYP PFN_ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
typedef void(APIENTRYP PFN_Viewport)(GLint, GLint, GLsizei, GLsizei);
typedef void(APIENTRYP PFN_Scissor)(GLint, GLint, GLsizei, GLsizei);
typedef void(APIENTRYP PFN_ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRYP PFN_Clear)(GLbitfield);
typedef void(APIENTRYP PFN_Enable)(GLenum);
typedef void(APIENTRYP PFN_Disable)(GLenum);
typedef void(APIENTRYP PFN_ColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
typedef void(APIENTRYP PFN_GetIntegerv)(GLenum, GLint *);
typedef const GLubyte *(APIENTRYP PFN_GetString)(GLenum);
typedef GLenum(APIENTRYP PFN_GetError)(void);
typedef void(APIENTRYP PFN_Finish)(void);
typedef void(APIENTRYP PFN_DrawElements)(GLenum, GLsizei, GLenum, const void *);
typedef void(APIENTRYP PFN_DrawArrays)(GLenum, GLint, GLsizei);
typedef void(APIENTRYP PFN_ReadBuffer)(GLenum);
typedef void(APIENTRYP PFN_DrawBuffer)(GLenum);

#define SCARAB_GL_FUNCTIONS(X)                                                                                         \
	X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers, glGenFramebuffers)                                                     \
	X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers, glDeleteFramebuffers)                                            \
	X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer, glBindFramebuffer)                                                     \
	X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D, glFramebufferTexture2D)                                      \
	X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer, glFramebufferRenderbuffer)                             \
	X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus, glCheckFramebufferStatus)                                \
	X(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers, glGenRenderbuffers)                                                  \
	X(PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers, glDeleteRenderbuffers)                                         \
	X(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer, glBindRenderbuffer)                                                  \
	X(PFNGLRENDERBUFFERSTORAGEPROC, RenderbufferStorage, glRenderbufferStorage)                                         \
	X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer, glBlitFramebuffer)                                                     \
	X(PFN_GenTextures, GenTextures, glGenTextures)                                                                 \
	X(PFN_DeleteTextures, DeleteTextures, glDeleteTextures)                                                        \
	X(PFN_BindTexture, BindTexture, glBindTexture)                                                                 \
	X(PFN_TexImage2D, TexImage2D, glTexImage2D)                                                                    \
	X(PFN_TexSubImage2D, TexSubImage2D, glTexSubImage2D)                                                           \
	X(PFN_TexParameteri, TexParameteri, glTexParameteri)                                                           \
	X(PFNGLACTIVETEXTUREPROC, ActiveTexture, glActiveTexture)                                                           \
	X(PFN_PixelStorei, PixelStorei, glPixelStorei)                                                                 \
	X(PFN_ReadPixels, ReadPixels, glReadPixels)                                                                    \
	X(PFN_Viewport, Viewport, glViewport)                                                                          \
	X(PFN_Scissor, Scissor, glScissor)                                                                             \
	X(PFN_ClearColor, ClearColor, glClearColor)                                                                    \
	X(PFN_Clear, Clear, glClear)                                                                                   \
	X(PFN_Enable, Enable, glEnable)                                                                                \
	X(PFN_Disable, Disable, glDisable)                                                                             \
	X(PFNGLBLENDEQUATIONPROC, BlendEquation, glBlendEquation)                                                           \
	X(PFNGLBLENDFUNCSEPARATEPROC, BlendFuncSeparate, glBlendFuncSeparate)                                               \
	X(PFN_ColorMask, ColorMask, glColorMask)                                                                       \
	X(PFN_GetIntegerv, GetIntegerv, glGetIntegerv)                                                                 \
	X(PFN_GetString, GetString, glGetString)                                                                       \
	X(PFN_GetError, GetError, glGetError)                                                                          \
	X(PFN_Finish, Finish, glFinish)                                                                                \
	X(PFNGLCREATESHADERPROC, CreateShader, glCreateShader)                                                              \
	X(PFNGLDELETESHADERPROC, DeleteShader, glDeleteShader)                                                              \
	X(PFNGLSHADERSOURCEPROC, ShaderSource, glShaderSource)                                                              \
	X(PFNGLCOMPILESHADERPROC, CompileShader, glCompileShader)                                                           \
	X(PFNGLGETSHADERIVPROC, GetShaderiv, glGetShaderiv)                                                                 \
	X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog, glGetShaderInfoLog)                                                  \
	X(PFNGLCREATEPROGRAMPROC, CreateProgram, glCreateProgram)                                                           \
	X(PFNGLDELETEPROGRAMPROC, DeleteProgram, glDeleteProgram)                                                           \
	X(PFNGLATTACHSHADERPROC, AttachShader, glAttachShader)                                                              \
	X(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation, glBindAttribLocation)                                            \
	X(PFNGLLINKPROGRAMPROC, LinkProgram, glLinkProgram)                                                                 \
	X(PFNGLGETPROGRAMIVPROC, GetProgramiv, glGetProgramiv)                                                              \
	X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog, glGetProgramInfoLog)                                               \
	X(PFNGLUSEPROGRAMPROC, UseProgram, glUseProgram)                                                                    \
	X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation, glGetUniformLocation)                                            \
	X(PFNGLUNIFORM1IPROC, Uniform1i, glUniform1i)                                                                       \
	X(PFNGLUNIFORM4FPROC, Uniform4f, glUniform4f)                                                                       \
	X(PFNGLUNIFORMMATRIX4FVPROC, UniformMatrix4fv, glUniformMatrix4fv)                                                  \
	X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays, glGenVertexArrays)                                                     \
	X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays, glDeleteVertexArrays)                                            \
	X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray, glBindVertexArray)                                                     \
	X(PFNGLGENBUFFERSPROC, GenBuffers, glGenBuffers)                                                                    \
	X(PFNGLDELETEBUFFERSPROC, DeleteBuffers, glDeleteBuffers)                                                           \
	X(PFNGLBINDBUFFERPROC, BindBuffer, glBindBuffer)                                                                    \
	X(PFNGLBUFFERDATAPROC, BufferData, glBufferData)                                                                    \
	X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer, glVertexAttribPointer)                                         \
	X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray, glEnableVertexAttribArray)                             \
	X(PFN_DrawElements, DrawElements, glDrawElements)                                                              \
	X(PFN_DrawArrays, DrawArrays, glDrawArrays)                                                                    \
	X(PFN_ReadBuffer, ReadBuffer, glReadBuffer)                                                                    \
	X(PFN_DrawBuffer, DrawBuffer, glDrawBuffer)

#define SCARAB_GL_DECLARE(type, name, symbol) extern type name;
SCARAB_GL_FUNCTIONS(SCARAB_GL_DECLARE)
#undef SCARAB_GL_DECLARE

// Loads every function above; returns the name of the first one missing, or null.
const char *load();
} // namespace scarab::gl
