#ifndef PLATFORMOGL_H
#define PLATFORMOGL_H

// If you don't wanna use glad for your platform,
// define ECD_GL_HEADER to the path of some other header
// that pulls in the necessary OpenGL declarations.
// Make sure to include quotes or angle brackets as needed,
// and that all targets get the same ECD_GL_HEADER definition.

#ifndef ECD_GL_HEADER
#define ECD_GL_HEADER "\"frontend/glad/glad.h\""
#endif

#include ECD_GL_HEADER

#endif
