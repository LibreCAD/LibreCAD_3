#pragma once
#include <GL/glew.h>
#include <cstdint>

namespace lc { namespace cli {
// Call immediately after a successful glewInit, before any painter GL work.
inline bool clearGlewProbeError() {
    const auto error=glGetError();
    const auto extra=glGetError();
    return (error==GL_NO_ERROR || error==GL_INVALID_ENUM) && extra==GL_NO_ERROR;
}
// Read tight bottom-left BGR rows, preserving the caller's read/pack state.
// The caller owns a buffer of at least 3*width*height bytes.
inline bool readTightBgr(int width, int height, std::uint8_t* pixels, GLenum buffer=GL_FRONT) {
    if (!pixels || width<=0 || height<=0 || glGetError()!=GL_NO_ERROR) return false;
    GLint alignment=0,rowLength=0,skipRows=0,skipPixels=0,packBuffer=0,readBuffer=0;
    glGetIntegerv(GL_PACK_ALIGNMENT,&alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH,&rowLength);
    glGetIntegerv(GL_PACK_SKIP_ROWS,&skipRows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&skipPixels);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&packBuffer);
    glGetIntegerv(GL_READ_BUFFER,&readBuffer);
    if (glGetError()!=GL_NO_ERROR) return false;
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glPixelStorei(GL_PACK_SKIP_ROWS,0);
    glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    glReadBuffer(buffer);
    const auto setupError=glGetError();
    if (setupError==GL_NO_ERROR) glReadPixels(0,0,width,height,GL_BGR,GL_UNSIGNED_BYTE,pixels);
    const auto readError=glGetError();
    glReadBuffer(GLenum(readBuffer));
    glPixelStorei(GL_PACK_ALIGNMENT,alignment);
    glPixelStorei(GL_PACK_ROW_LENGTH,rowLength);
    glPixelStorei(GL_PACK_SKIP_ROWS,skipRows);
    glPixelStorei(GL_PACK_SKIP_PIXELS,skipPixels);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,GLuint(packBuffer));
    const auto restoreError=glGetError();
    return setupError==GL_NO_ERROR && readError==GL_NO_ERROR && restoreError==GL_NO_ERROR;
}
}}
