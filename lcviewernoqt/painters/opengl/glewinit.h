#pragma once

// This header includes glew.h, so only Qt-free translation units may include
// it. lcUI reaches it through glewsupport.cpp, which exists to keep GLEW's
// macros away from Qt's OpenGL headers; the other users are the OpenGL
// painters, the CLI renderer and the unit tests.
#include <GL/glew.h>

#include <cstring>
#include <string>

namespace lc {
namespace viewer {
namespace opengl {

/**
 * Decide whether a glewInit() result leaves a context the painters can use.
 *
 * `result` is what glewInit() returned, `hasOpenGl21` is GLEW_VERSION_2_1 read
 * after that call, `glVersion` is glGetString(GL_VERSION) for the context, and
 * `glewErrorText` is glewGetErrorString(result).
 *
 * Distribution GLEW builds for Unix are normally compiled for GLX only.
 * glewInit() first loads the GL entry points from the current context and sets
 * the GLEW_VERSION_x flags, and only then looks for a GLX display. On an EGL
 * context -- Qt or GLFW under Wayland, or EGL on X11 -- there is none, so GLEW
 * returns GLEW_ERROR_NO_GLX_DISPLAY (reported as "Unknown error" before GLEW
 * 2.3) although everything the painters need is loaded; none of them use GLX.
 * That result is treated as GLEW_OK, so the same checks apply to both. Any
 * other GLEW error still fails.
 *
 * The context must be desktop OpenGL. GLEW reads "OpenGL ES 3.2" as version
 * 3.2 and sets GLEW_VERSION_2_1, but the painters' shaders are desktop GLSL and
 * do not compile on OpenGL ES, so the canvas would stay blank, the failure only
 * logged.
 * Qt 6.5.3 and later create OpenGL ES contexts on NVIDIA's EGL unless desktop
 * OpenGL is requested, so this is what NVIDIA users get under Wayland, and a Qt
 * built for OpenGL ES makes only OpenGL ES contexts. Every OpenGL ES version
 * string starts with "OpenGL ES" (ES 1.x adds -CM or -CL); desktop ones start
 * with the version number.
 *
 * Kept apart from glewInit() so that the rule can be tested without an OpenGL
 * context.
 */
static inline bool acceptGlewInitResult(GLenum result, bool hasOpenGl21, const char* glVersion,
                                        const char* glewErrorText, std::string& error) {
#ifdef GLEW_ERROR_NO_GLX_DISPLAY
    if (result == GLEW_ERROR_NO_GLX_DISPLAY) {
        result = GLEW_OK;
    }
#endif

    if (result != GLEW_OK) {
        error = "GLEW Error: ";
        error += glewErrorText != nullptr ? glewErrorText : "no description";
        error += " (code " + std::to_string(result) + ")";
        return false;
    }

    if (glVersion != nullptr && std::strncmp(glVersion, "OpenGL ES", 9) == 0) {
        error = "Desktop OpenGL is required, but the context is ";
        error += glVersion;
        return false;
    }

    if (!hasOpenGl21) {
        error = "OpenGL version 2.1 is not available";
        return false;
    }

    return true;
}

/**
 * Initialise GLEW for the current OpenGL context and check that the context is
 * desktop OpenGL with the OpenGL 2.1 entry points loaded.
 *
 * Returns true on success. On failure `error` carries a message ready to log.
 *
 * Internal linkage on purpose. When GLEW is linked statically, as the Conan
 * build does on Windows, every module has its own copy of GLEW's function
 * pointers and has to initialise that copy itself. An inline function with
 * external linkage can be merged across shared libraries, and a module could
 * then end up initialising another module's GLEW.
 */
static inline bool initialiseGlew(std::string& error) {
    const GLenum result = glewInit();
    // Separate statements: glewInit() sets the flag that is read here. It also
    // asks for GL_VERSION itself before anything else, so asking again here is
    // safe whenever glewInit() has returned.
    const bool hasOpenGl21 = GLEW_VERSION_2_1 != GL_FALSE;
    const char* glVersion = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    return acceptGlewInitResult(result, hasOpenGl21, glVersion,
                                reinterpret_cast<const char*>(glewGetErrorString(result)), error);
}

}
}
}
