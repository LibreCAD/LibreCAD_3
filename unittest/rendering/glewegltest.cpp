#include <painters/opengl/glewinit.h>

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <string>

// A GLX-only GLEW, the usual distribution build, returns
// GLEW_ERROR_NO_GLX_DISPLAY from glewInit() on any current context that is not
// a GLX one: Qt or GLFW on Wayland, or EGL on X11. These cases ask GLFW for EGL
// contexts, so they run on the X server CI already uses, without a Wayland
// compositor.

namespace {

// GLFW's description of its last error, so a failure names GLFW's reason.
std::string lastGlfwError;

void recordGlfwError(int, const char* description) {
    lastGlfwError = description != nullptr ? description : "";
}

struct EglGlewResult {
    bool glfwInitialised = false;
    std::string glfwError;
    bool contextCreated = false;
    bool initialised = false;
    bool hasOpenGl21 = false;
    std::string glVersion;
    std::string error;
};

// Makes a hidden EGL context for `clientApi` (GLFW_OPENGL_API or
// GLFW_OPENGL_ES_API) current, runs initialiseGlew() on it and shuts GLFW down
// again.
EglGlewResult initialiseGlewOnEgl(int clientApi, int major, int minor) {
    EglGlewResult r;
    lastGlfwError.clear();
    glfwSetErrorCallback(recordGlfwError);
    if (glfwInit() != GLFW_TRUE) {
        r.glfwError = lastGlfwError;
        glfwSetErrorCallback(nullptr);
        return r;
    }
    r.glfwInitialised = true;

    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
    glfwWindowHint(GLFW_CLIENT_API, clientApi);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, major);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, minor);
    if (clientApi == GLFW_OPENGL_API) {
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    }

    GLFWwindow* window = glfwCreateWindow(16, 16, "LibreCAD GLEW EGL test", nullptr, nullptr);
    r.glfwError = lastGlfwError;
    if (window != nullptr) {
        r.contextCreated = true;
        glfwMakeContextCurrent(window);

        // lcUI leaves glewExperimental off; set it explicitly because the
        // rendering test in the same process turns it on.
        glewExperimental = GL_FALSE;
        r.initialised = lc::viewer::opengl::initialiseGlew(r.error);
        r.hasOpenGl21 = GLEW_VERSION_2_1 != GL_FALSE;
        const GLubyte* version = glGetString(GL_VERSION);
        r.glVersion = version != nullptr ? reinterpret_cast<const char*>(version) : "";

        glfwMakeContextCurrent(nullptr);
        glfwDestroyWindow(window);
    }

    glfwDefaultWindowHints();
    glfwTerminate();
    glfwSetErrorCallback(nullptr);
    return r;
}

}

// Fails if initialiseGlew() rejects the GLX-only GLEW result again.
TEST(GlewEglContextTest, InitialisesGlewOnAnEglContext) {
    const EglGlewResult r = initialiseGlewOnEgl(GLFW_OPENGL_API, 3, 2);
    ASSERT_TRUE(r.glfwInitialised) << "GLFW could not be initialised: " << r.glfwError;
    if (!r.contextCreated) {
        GTEST_SKIP() << "GLFW could not create an EGL OpenGL context: " << r.glfwError;
    }

    EXPECT_TRUE(r.initialised) << r.error;
    EXPECT_TRUE(r.error.empty()) << r.error;
}

// GLEW sets the 2.1 flag on OpenGL ES 3.x, so only the desktop check rejects
// this context, which the painters' desktop GLSL shaders cannot use. Qt 6.5.3+
// makes the same kind of context on NVIDIA under Wayland.
TEST(GlewEglContextTest, RejectsAnOpenGlEsContext) {
    const EglGlewResult r = initialiseGlewOnEgl(GLFW_OPENGL_ES_API, 3, 0);
    ASSERT_TRUE(r.glfwInitialised) << "GLFW could not be initialised: " << r.glfwError;
    if (!r.contextCreated) {
        GTEST_SKIP() << "GLFW could not create an EGL OpenGL ES context: " << r.glfwError;
    }

    ASSERT_EQ(r.glVersion.compare(0, 9, "OpenGL ES"), 0) << r.glVersion;
    EXPECT_TRUE(r.hasOpenGl21) << "GLEW no longer sets the 2.1 flag on " << r.glVersion;
    EXPECT_FALSE(r.initialised);
    EXPECT_EQ(r.error, "Desktop OpenGL is required, but the context is " + r.glVersion);
}
