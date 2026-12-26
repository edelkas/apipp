// stb_image's implementation, compiled once, as C++ like the game's (its
// statics have C++ linkage in libnpp.so). Without asserts, as libnpp.so was
// built (it imports no __assert_fail); stb_image 1.46 asserts on some corrupt
// input (stbi__zbuild_huffman's code-length check).
#ifndef NDEBUG
#define NDEBUG
#endif
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
