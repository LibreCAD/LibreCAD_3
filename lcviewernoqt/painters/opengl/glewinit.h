#pragma once

// This header includes glew.h, so only Qt-free translation units may include
// it. lcUI reaches it through glewsupport.cpp, which exists to keep GLEW's
// macros away from Qt's OpenGL headers; the other users are the OpenGL
// painters, the CLI renderer and the rendering test.
#include <GL/glew.h>

#include <string>

namespace lc {
namespace viewer {
namespace opengl {

/**
 * Initialise GLEW and verify the OpenGL version the painters need.
 *
 * Distribution GLEW builds for Unix are normally compiled for GLX only. Under
 * Wayland Qt creates an EGL context: GLEW loads the GL entry points from that
 * context correctly, then fails while probing GLX support because there is no
 * GLX display. That specific failure is not fatal here -- none of the painters
 * use GLX -- so it is accepted once the context reports OpenGL 2.1. Any other
 * GLEW error, or a context that did not initialise, still fails.
 *
 * Returns true on success. On failure `error` carries a message ready to log.
 *
 * Deliberately inline: GLEW's function pointers are module-local on Windows,
 * where "GLEW context is not shared between libraries", so every module has to
 * initialise its own copy rather than call a shared implementation.
 */
inline bool initialiseGlew(std::string& error) {
    const GLenum result = glewInit();

    if (result == GLEW_OK) {
        if (GLEW_VERSION_2_1) {
            return true;
        }
        error = "OpenGL version 2.1 is not available";
        return false;
    }

#ifdef GLEW_ERROR_NO_GLX_DISPLAY
    if (result == GLEW_ERROR_NO_GLX_DISPLAY) {
        if (GLEW_VERSION_2_1) {
            // Wayland/EGL session: the GL context is usable, only GLX is absent.
            return true;
        }
        error = "GLEW could not initialise the OpenGL context (no GLX display)";
        return false;
    }
#endif

    error = "GLEW Error: ";
    error += reinterpret_cast<const char*>(glewGetErrorString(result));
    return false;
}

}
}
}
