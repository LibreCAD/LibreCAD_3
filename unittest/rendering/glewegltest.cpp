#include <painters/opengl/glewinit.h>

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <string>

// A GLX-only GLEW, the usual distribution build, returns
// GLEW_ERROR_NO_GLX_DISPLAY from glewInit() on any current context that is not
// a GLX one: Qt or GLFW on Wayland, or EGL on X11. This asks GLFW for an EGL
// context, so the case runs on the X server CI already uses, without a Wayland
// compositor. It fails if initialiseGlew() rejects that result again.
TEST(GlewEglContextTest, InitialisesGlewOnAnEglContext) {
    ASSERT_EQ(glfwInit(), GLFW_TRUE) << "GLFW could not be initialised";

    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(16, 16, "LibreCAD GLEW EGL test", nullptr, nullptr);
    if (window == nullptr) {
        glfwTerminate();
        GTEST_SKIP() << "GLFW could not create an EGL context";
    }
    glfwMakeContextCurrent(window);

    // lcUI leaves glewExperimental off; set it explicitly because the rendering
    // test in the same process turns it on.
    glewExperimental = GL_FALSE;
    std::string error;
    const bool initialised = lc::viewer::opengl::initialiseGlew(error);

    glfwMakeContextCurrent(nullptr);
    glfwDestroyWindow(window);
    glfwDefaultWindowHints();
    glfwTerminate();

    EXPECT_TRUE(initialised) << error;
    EXPECT_TRUE(error.empty()) << error;
}
