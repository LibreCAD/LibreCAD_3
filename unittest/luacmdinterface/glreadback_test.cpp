#include <gtest/gtest.h>
#include "luacmdinterface/glreadback.h"
#include "painters/opengl/checkedfactory_p.h"
#include "painters/lcpainter.h"
#include <memory>
#include <stdexcept>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

TEST(CliGlReadbackTest, TightOddRowsAndAllPackStateAreRestored) {
    ASSERT_TRUE(glfwInit());
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,2);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT,GL_TRUE);
#endif
    GLFWwindow* window=glfwCreateWindow(5,3,"readback test",nullptr,nullptr);
    if (!window) { glfwTerminate();FAIL() << "Could not create OpenGL test context"; }
    glfwMakeContextCurrent(window);
    glewExperimental=GL_TRUE;
    if (glewInit()!=GLEW_OK) { glfwDestroyWindow(window);glfwTerminate();FAIL() << "GLEW initialization failed"; }
    EXPECT_TRUE(lc::cli::clearGlewProbeError());
    glReadBuffer(GLenum(0xffffffffu)); // The known GLEW probe error is accepted.
    EXPECT_TRUE(lc::cli::clearGlewProbeError());
    glBindBuffer(GL_ARRAY_BUFFER,0);glBufferData(GL_ARRAY_BUFFER,8,nullptr,GL_STREAM_DRAW);
    EXPECT_FALSE(lc::cli::clearGlewProbeError()); // Other initialization errors fail.
    glDrawBuffer(GL_BACK);glEnable(GL_SCISSOR_TEST);
    for (int y=0;y<3;++y) for (int x=0;x<5;++x) {
        glScissor(x,y,1,1);glClearColor(float(x%2),float(y%2),float((x+y)%2),1);glClear(GL_COLOR_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);glFinish();
    GLuint pbo=0;glGenBuffers(1,&pbo);glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER,512,nullptr,GL_STREAM_READ);
    glPixelStorei(GL_PACK_ALIGNMENT,8);glPixelStorei(GL_PACK_ROW_LENGTH,11);
    glPixelStorei(GL_PACK_SKIP_ROWS,2);glPixelStorei(GL_PACK_SKIP_PIXELS,3);
    glReadBuffer(GL_FRONT);
    EXPECT_EQ(GL_NO_ERROR,glGetError());
    constexpr std::size_t guard=16,bytes=5*3*3;
    std::vector<std::uint8_t> data(guard+bytes+guard,0xa5);
    EXPECT_TRUE(lc::cli::readTightBgr(5,3,data.data()+guard,GL_BACK));
    EXPECT_TRUE(std::all_of(data.begin(),data.begin()+guard,[](std::uint8_t c){return c==0xa5;}));
    EXPECT_TRUE(std::all_of(data.end()-guard,data.end(),[](std::uint8_t c){return c==0xa5;}));
    for (int y=0;y<3;++y) for (int x=0;x<5;++x) {
        const auto pos=guard+std::size_t(y*5+x)*3;
        EXPECT_EQ((x+y)%2 ? 255 : 0,data[pos]);
        EXPECT_EQ(y%2 ? 255 : 0,data[pos+1]);
        EXPECT_EQ(x%2 ? 255 : 0,data[pos+2]);
    }
    const auto checkState=[&] {
        GLint value=0;glGetIntegerv(GL_PACK_ALIGNMENT,&value);EXPECT_EQ(8,value);
        glGetIntegerv(GL_PACK_ROW_LENGTH,&value);EXPECT_EQ(11,value);
        glGetIntegerv(GL_PACK_SKIP_ROWS,&value);EXPECT_EQ(2,value);
        glGetIntegerv(GL_PACK_SKIP_PIXELS,&value);EXPECT_EQ(3,value);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&value);EXPECT_EQ(GLint(pbo),value);
        glGetIntegerv(GL_READ_BUFFER,&value);EXPECT_EQ(GL_FRONT,GLenum(value));
        EXPECT_EQ(GL_NO_ERROR,glGetError());
    };
    checkState();
    std::fill(data.begin(),data.end(),0xa5);
    EXPECT_FALSE(lc::cli::readTightBgr(5,3,data.data()+guard,GLenum(0xffffffffu)));
    EXPECT_TRUE(std::all_of(data.begin(),data.end(),[](std::uint8_t c){return c==0xa5;}));
    checkState();
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);glDeleteBuffers(1,&pbo);
    glfwDestroyWindow(window);glfwTerminate();
}

TEST(CliGlReadbackTest, PainterRejectsEarlierErrorAndRecoversOnCleanContext) {
    ASSERT_TRUE(glfwInit());
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
#ifdef __APPLE__
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,2);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
#else
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,0);
#endif
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT,GL_TRUE);
    GLFWwindow* window=glfwCreateWindow(5,3,"painter boundary test",nullptr,nullptr);
    if (!window) { glfwTerminate();FAIL() << "Could not create OpenGL test context"; }
    glfwMakeContextCurrent(window);glewExperimental=GL_TRUE;
    if (glewInit()!=GLEW_OK) { glfwDestroyWindow(window);glfwTerminate();FAIL() << "GLEW initialization failed"; }
    ASSERT_TRUE(lc::cli::clearGlewProbeError());
    auto painter=std::unique_ptr<lc::viewer::LcPainter>(lc::viewer::createCheckedOpenGLPainter(5,3));
    glReadBuffer(GLenum(0xffffffffu)); // GL_INVALID_ENUM predates the second initialization.
    EXPECT_THROW(painter->create_resources(),std::runtime_error);
    EXPECT_EQ(GL_NO_ERROR,glGetError()); // Error was reported, not silently ignored.
    EXPECT_NO_THROW(painter->create_resources());
    EXPECT_EQ(GL_NO_ERROR,glGetError());
    painter.reset();glfwDestroyWindow(window);glfwTerminate();
}
