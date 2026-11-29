#include "glewsupport.h"

// Deliberately the only Qt-free translation unit that touches GLEW.  Do not add
// a Qt OpenGL include here: Qt's qopengl.h warns and undefines GLEW's macros
// when glew.h precedes it, and glew.h refuses to compile when gl.h precedes it.
#include <painters/opengl/glewinit.h>

namespace lc {
namespace ui {

bool initialiseGlew(std::string& error) {
    return lc::viewer::opengl::initialiseGlew(error);
}

}
}
