#include <painters/opengl/glewinit.h>

#include <gtest/gtest.h>

#include <string>

// The rule that decides whether a glewInit() result is usable, without an
// OpenGL context. CI's X servers make GLX contexts, on which glewInit() returns
// GLEW_OK, so these cases are the only coverage of the EGL result on every
// platform. rendering/glewegltest.cpp checks the same rule against real EGL
// contexts on Linux.

using lc::viewer::opengl::acceptGlewInitResult;

namespace {
const char* const desktopVersion = "4.5 (Core Profile) Mesa 25.2.8";
const char* const esVersion = "OpenGL ES 3.2 Mesa 25.2.8";

// The painters' desktop GLSL shaders do not compile on OpenGL ES. Each version
// string comes with the 2.1 flag GLEW sets for it: GLEW reads "OpenGL ES 3.2"
// as 3.2, so the flag is set, and "OpenGL ES 2.0" as 2.0, so it is not. The ES
// message must win either way, since it names the real problem.
struct EsCase {
    const char* version;
    bool hasOpenGl21;
};
const EsCase esCases[] = {
    {esVersion, true},
    {"OpenGL ES 2.0 Mesa 25.2.8", false},
    {"OpenGL ES-CM 1.1", false},
};
}

TEST(GlewInitResultTest, AcceptsGlewOkWithOpenGl21) {
    std::string error;
    EXPECT_TRUE(acceptGlewInitResult(GLEW_OK, true, desktopVersion, "No error", error));
    EXPECT_TRUE(error.empty()) << error;
}

TEST(GlewInitResultTest, RejectsGlewOkWithoutOpenGl21) {
    std::string error;
    EXPECT_FALSE(acceptGlewInitResult(GLEW_OK, false, "2.0 Mesa 25.2.8", "No error", error));
    EXPECT_EQ(error, "OpenGL version 2.1 is not available");
}

// GLEW_OK means GLEW read a version string, so a missing one here leaves the
// decision to the 2.1 flag.
TEST(GlewInitResultTest, LeavesAMissingVersionStringToTheOpenGl21Flag) {
    std::string error;
    EXPECT_TRUE(acceptGlewInitResult(GLEW_OK, true, nullptr, "No error", error));
    EXPECT_TRUE(error.empty()) << error;

    EXPECT_FALSE(acceptGlewInitResult(GLEW_OK, false, nullptr, "No error", error));
    EXPECT_EQ(error, "OpenGL version 2.1 is not available");
}

TEST(GlewInitResultTest, RejectsOpenGlEsContexts) {
    for (const EsCase& c : esCases) {
        std::string error;
        EXPECT_FALSE(acceptGlewInitResult(GLEW_OK, c.hasOpenGl21, c.version, "No error", error)) << c.version;
        EXPECT_EQ(error, std::string("Desktop OpenGL is required, but the context is ") + c.version);
    }
}

#ifdef GLEW_ERROR_NO_GLX_DISPLAY // GLEW 2.1 and later
// A GLX-only GLEW on an EGL context, as under Wayland. Rejecting this left the
// canvas unusable before the Wayland/EGL fix.
TEST(GlewInitResultTest, AcceptsNoGlxDisplayWithOpenGl21) {
    std::string error;
    EXPECT_TRUE(acceptGlewInitResult(GLEW_ERROR_NO_GLX_DISPLAY, true, desktopVersion, "Unknown error", error));
    EXPECT_TRUE(error.empty()) << error;
}

// GLEW reports a missing GLX display only after it has read the context's
// version, so a context below 2.1 gets the version message, not a GLX one.
TEST(GlewInitResultTest, RejectsNoGlxDisplayWithoutOpenGl21) {
    std::string error;
    EXPECT_FALSE(acceptGlewInitResult(GLEW_ERROR_NO_GLX_DISPLAY, false, "2.0 Mesa 25.2.8", "Unknown error",
                                      error));
    EXPECT_EQ(error, "OpenGL version 2.1 is not available");
}

// A GLX-only GLEW returns the same code on an OpenGL ES context over EGL, which
// is what Qt 6.5.3+ makes on NVIDIA under Wayland.
TEST(GlewInitResultTest, RejectsNoGlxDisplayOnOpenGlEs) {
    for (const EsCase& c : esCases) {
        std::string error;
        EXPECT_FALSE(acceptGlewInitResult(GLEW_ERROR_NO_GLX_DISPLAY, c.hasOpenGl21, c.version, "Unknown error",
                                          error)) << c.version;
        EXPECT_EQ(error, std::string("Desktop OpenGL is required, but the context is ") + c.version);
    }
}
#endif

TEST(GlewInitResultTest, RejectsOtherGlewErrorsWithTheirCode) {
    struct Case {
        GLenum result;
        const char* text;
        const char* expected;
    };
    const Case cases[] = {
        {GLEW_ERROR_NO_GL_VERSION, "Missing GL version", "GLEW Error: Missing GL version (code 1)"},
        {GLEW_ERROR_GL_VERSION_10_ONLY, "GL 1.1 and up are not supported",
         "GLEW Error: GL 1.1 and up are not supported (code 2)"},
        {GLEW_ERROR_GLX_VERSION_11_ONLY, "GLX 1.2 and up are not supported",
         "GLEW Error: GLX 1.2 and up are not supported (code 3)"},
        {GLenum(42), nullptr, "GLEW Error: no description (code 42)"},
    };

    for (const Case& c : cases) {
        std::string error;
        // A GLEW error wins over the context checks, whatever the context is.
        EXPECT_FALSE(acceptGlewInitResult(c.result, true, desktopVersion, c.text, error)) << c.expected;
        EXPECT_EQ(error, c.expected);

        EXPECT_FALSE(acceptGlewInitResult(c.result, true, esVersion, c.text, error)) << c.expected;
        EXPECT_EQ(error, c.expected);
    }
}
