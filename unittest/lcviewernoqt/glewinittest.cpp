#include <painters/opengl/glewinit.h>

#include <gtest/gtest.h>

#include <string>

// The rule that decides whether a glewInit() result is usable, without an
// OpenGL context. CI's X servers make GLX contexts, on which glewInit() returns
// GLEW_OK, so these cases are the only coverage of the EGL result on every
// platform. rendering/glewegltest.cpp checks the same rule against a real EGL
// context on Linux.

using lc::viewer::opengl::acceptGlewInitResult;

TEST(GlewInitResultTest, AcceptsGlewOkWithOpenGl21) {
    std::string error;
    EXPECT_TRUE(acceptGlewInitResult(GLEW_OK, true, "No error", error));
    EXPECT_TRUE(error.empty()) << error;
}

TEST(GlewInitResultTest, RejectsGlewOkWithoutOpenGl21) {
    std::string error;
    EXPECT_FALSE(acceptGlewInitResult(GLEW_OK, false, "No error", error));
    EXPECT_EQ(error, "OpenGL version 2.1 is not available");
}

#ifdef GLEW_ERROR_NO_GLX_DISPLAY // GLEW 2.1 and later
// A GLX-only GLEW on an EGL context, as under Wayland. Rejecting this left the
// canvas unusable before the Wayland/EGL fix.
TEST(GlewInitResultTest, AcceptsNoGlxDisplayWithOpenGl21) {
    std::string error;
    EXPECT_TRUE(acceptGlewInitResult(GLEW_ERROR_NO_GLX_DISPLAY, true, "Unknown error", error));
    EXPECT_TRUE(error.empty()) << error;
}

// GLEW reports a missing GLX display only after it has read the context's
// version, so a context below 2.1 gets the version message, not a GLX one.
TEST(GlewInitResultTest, RejectsNoGlxDisplayWithoutOpenGl21) {
    std::string error;
    EXPECT_FALSE(acceptGlewInitResult(GLEW_ERROR_NO_GLX_DISPLAY, false, "Unknown error", error));
    EXPECT_EQ(error, "OpenGL version 2.1 is not available");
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
        EXPECT_FALSE(acceptGlewInitResult(c.result, true, c.text, error)) << c.expected;
        EXPECT_EQ(error, c.expected);
    }
}
