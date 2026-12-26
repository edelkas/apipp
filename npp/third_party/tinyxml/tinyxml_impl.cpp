// TinyXML 2.6.2 as one translation unit, without asserts (libnpp.so imports
// no __assert_fail) and without TIXML_USE_STL (libnpp.so has TiXmlString and
// no std::string overloads).
#ifndef NDEBUG
#define NDEBUG
#endif
#include "tinyxml.cpp"
#include "tinyxmlparser.cpp"
#include "tinyxmlerror.cpp"
#include "tinystr.cpp"
