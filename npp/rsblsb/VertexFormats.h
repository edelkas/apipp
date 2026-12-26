#pragma once

#include "../NppVersion.h"

// The engine's built-in vertex formats and the shader attributes they give
// (libRsblsbShared's renderer side). The tables are libnpp.so's
// VertexDefinition<T> data (vertex_attribs, vertex_types, ...), read from
// the binary; see VertexFormats.cpp.
#include "String.h"

namespace rsblsb {

// BUILT_IN_VERTEX_TYPE_NAMES' order (the names resource files use).
// RECON: enumerator names from the type names.
enum BuiltInVertexFormat_Enum {
	VERTEX_FORMAT_POSITION2, // 0x00
	VERTEX_FORMAT_POSITION2_TEX_COORD, // 0x01
	VERTEX_FORMAT_POSITION2_TEX_COORD2, // 0x02
	VERTEX_FORMAT_POSITION2_COLOUR, // 0x03
	VERTEX_FORMAT_POSITION2_TEX_COORD_COLOUR, // 0x04
	VERTEX_FORMAT_POSITION2_TEX_COORD_R1, // 0x05
	VERTEX_FORMAT_POSITION2_TEX_COORD_R2, // 0x06
	VERTEX_FORMAT_POSITION2_TEX_COORD_R3, // 0x07
	VERTEX_FORMAT_POSITION2_TEX_COORD_R4, // 0x08
	VERTEX_FORMAT_POSITION2_TEX_COORD_COLOUR_R1, // 0x09
	VERTEX_FORMAT_POSITION2_TEX_COORD_COLOUR_R2, // 0x0a
	VERTEX_FORMAT_POSITION2_TEX_COORD_COLOUR_R3, // 0x0b
	VERTEX_FORMAT_POSITION2_TEX_COORD_COLOUR_R4, // 0x0c
	VERTEX_FORMAT_POSITION3, // 0x0d
	VERTEX_FORMAT_POSITION3_TEX_COORD, // 0x0e
	VERTEX_FORMAT_POSITION3_TEX_COORD2, // 0x0f
	VERTEX_FORMAT_POSITION3_COLOUR, // 0x10
	VERTEX_FORMAT_POSITION3_TEX_COORD_COLOUR, // 0x11
	VERTEX_FORMAT_POSITION3_TEX_COORD_R1, // 0x12
	VERTEX_FORMAT_POSITION3_TEX_COORD_R2, // 0x13
	VERTEX_FORMAT_POSITION3_TEX_COORD_R3, // 0x14
	VERTEX_FORMAT_POSITION3_TEX_COORD_R4, // 0x15
	VERTEX_FORMAT_POSITION3_TEX_COORD_COLOUR_R1, // 0x16
	VERTEX_FORMAT_POSITION3_TEX_COORD_COLOUR_R2, // 0x17
	VERTEX_FORMAT_POSITION3_TEX_COORD_COLOUR_R3, // 0x18
	VERTEX_FORMAT_POSITION3_TEX_COORD_COLOUR_R4, // 0x19
	VERTEX_FORMAT_POSITION4, // 0x1a
	VERTEX_FORMAT_POSITION4_TEX_COORD, // 0x1b
	VERTEX_FORMAT_POSITION4_TEX_COORD2, // 0x1c
	VERTEX_FORMAT_POSITION4_COLOUR, // 0x1d
	VERTEX_FORMAT_POSITION4_TEX_COORD_COLOUR, // 0x1e
	VERTEX_FORMAT_POSITION4_TEX_COORD_R1, // 0x1f
	VERTEX_FORMAT_POSITION4_TEX_COORD_R2, // 0x20
	VERTEX_FORMAT_POSITION4_TEX_COORD_R3, // 0x21
	VERTEX_FORMAT_POSITION4_TEX_COORD_R4, // 0x22
	VERTEX_FORMAT_POSITION4_TEX_COORD_COLOUR_R1, // 0x23
	VERTEX_FORMAT_POSITION4_TEX_COORD_COLOUR_R2, // 0x24
	VERTEX_FORMAT_POSITION4_TEX_COORD_COLOUR_R3, // 0x25
	VERTEX_FORMAT_POSITION4_TEX_COORD_COLOUR_R4, // 0x26
	VERTEX_FORMAT_COUNT, // 0x27: not a built-in format (a custom one, by name)
};

// What setShaderAttribute sets up: one attribute of a custom vertex format.
// RECON: names from the attribute names and sizes.
enum BuiltInVertexAttributeType_Enum {
	VERTEX_ATTRIBUTE_POSITION2 = 0,
	VERTEX_ATTRIBUTE_POSITION3,
	VERTEX_ATTRIBUTE_POSITION4,
	VERTEX_ATTRIBUTE_TEX_COORD,
	VERTEX_ATTRIBUTE_TEX_COORD0,
	VERTEX_ATTRIBUTE_TEX_COORD1,
	VERTEX_ATTRIBUTE_COLOUR,
	VERTEX_ATTRIBUTE_COLOUR0,
	VERTEX_ATTRIBUTE_COLOUR1,
	VERTEX_ATTRIBUTE_NORMAL,
	VERTEX_ATTRIBUTE_R1,
	VERTEX_ATTRIBUTE_R2,
	VERTEX_ATTRIBUTE_R3,
	VERTEX_ATTRIBUTE_R4,
	VERTEX_ATTRIBUTE_MATRIX2,
	VERTEX_ATTRIBUTE_MATRIX3,
	VERTEX_ATTRIBUTE_MATRIX4,
	VERTEX_ATTRIBUTE_COUNT,
};

// One vertex attribute as a shader sees it (0x98 bytes; a shader has 16).
// RECON: names, after VertexDefinitions.txt's attribute fields.
struct ShaderAttribute {
	unsigned int stride;        // +0x00 the vertex's size (a custom attribute's own size)
	unsigned int offset;        // +0x04 in the vertex
	String name;                // +0x08 e.g. "IN.position2"
	String semantic;            // +0x48 e.g. "POSITION"
	unsigned int semanticIndex; // +0x88
	unsigned int dataType;      // +0x8c 0: Real (every built-in)
	unsigned int numElements;   // +0x90
	unsigned int pad;           // +0x94 always 0 here
};
NPP_LAYOUT_ASSERT(sizeof(ShaderAttribute) == 0x98, "ShaderAttribute size");
const int kMaxShaderAttributes = 16;

// The built-in vertex types (RECON: member names; each a run of floats).
struct Position2 { float position[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position2) == 8, "Position2 size");
struct Position2TexCoord { float position[2]; float texCoord[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoord) == 16, "Position2TexCoord size");
struct Position2TexCoord2 { float position[2]; float texCoord[2]; float texCoord2[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoord2) == 24, "Position2TexCoord2 size");
struct Position2Colour { float position[2]; float colour[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position2Colour) == 24, "Position2Colour size");
struct Position2TexCoordColour { float position[2]; float texCoord[2]; float colour[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordColour) == 32, "Position2TexCoordColour size");
struct Position2TexCoordR1 { float position[2]; float texCoord[2]; float r0[1]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordR1) == 20, "Position2TexCoordR1 size");
struct Position2TexCoordR2 { float position[2]; float texCoord[2]; float r0[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordR2) == 24, "Position2TexCoordR2 size");
struct Position2TexCoordR3 { float position[2]; float texCoord[2]; float r0[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordR3) == 28, "Position2TexCoordR3 size");
struct Position2TexCoordR4 { float position[2]; float texCoord[2]; float r0[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordR4) == 32, "Position2TexCoordR4 size");
struct Position2TexCoordColourR1 { float position[2]; float texCoord[2]; float colour[4]; float r0[1]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordColourR1) == 36, "Position2TexCoordColourR1 size");
struct Position2TexCoordColourR2 { float position[2]; float texCoord[2]; float colour[4]; float r0[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordColourR2) == 40, "Position2TexCoordColourR2 size");
struct Position2TexCoordColourR3 { float position[2]; float texCoord[2]; float colour[4]; float r0[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordColourR3) == 44, "Position2TexCoordColourR3 size");
struct Position2TexCoordColourR4 { float position[2]; float texCoord[2]; float colour[4]; float r0[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position2TexCoordColourR4) == 48, "Position2TexCoordColourR4 size");
struct Position3 { float position[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position3) == 12, "Position3 size");
struct Position3TexCoord { float position[3]; float texCoord[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoord) == 20, "Position3TexCoord size");
struct Position3TexCoord2 { float position[3]; float texCoord[2]; float texCoord2[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoord2) == 28, "Position3TexCoord2 size");
struct Position3Colour { float position[3]; float colour[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position3Colour) == 28, "Position3Colour size");
struct Position3TexCoordColour { float position[3]; float texCoord[2]; float colour[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordColour) == 36, "Position3TexCoordColour size");
struct Position3TexCoordR1 { float position[3]; float texCoord[2]; float r0[1]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordR1) == 24, "Position3TexCoordR1 size");
struct Position3TexCoordR2 { float position[3]; float texCoord[2]; float r0[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordR2) == 28, "Position3TexCoordR2 size");
struct Position3TexCoordR3 { float position[3]; float texCoord[2]; float r0[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordR3) == 32, "Position3TexCoordR3 size");
struct Position3TexCoordR4 { float position[3]; float texCoord[2]; float r0[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordR4) == 36, "Position3TexCoordR4 size");
struct Position3TexCoordColourR1 { float position[3]; float texCoord[2]; float colour[4]; float r0[1]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordColourR1) == 40, "Position3TexCoordColourR1 size");
struct Position3TexCoordColourR2 { float position[3]; float texCoord[2]; float colour[4]; float r0[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordColourR2) == 44, "Position3TexCoordColourR2 size");
struct Position3TexCoordColourR3 { float position[3]; float texCoord[2]; float colour[4]; float r0[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordColourR3) == 48, "Position3TexCoordColourR3 size");
struct Position3TexCoordColourR4 { float position[3]; float texCoord[2]; float colour[4]; float r0[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position3TexCoordColourR4) == 52, "Position3TexCoordColourR4 size");
struct Position4 { float position[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position4) == 16, "Position4 size");
struct Position4TexCoord { float position[4]; float texCoord[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoord) == 24, "Position4TexCoord size");
struct Position4TexCoord2 { float position[4]; float texCoord[2]; float texCoord2[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoord2) == 32, "Position4TexCoord2 size");
struct Position4Colour { float position[4]; float colour[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position4Colour) == 32, "Position4Colour size");
struct Position4TexCoordColour { float position[4]; float texCoord[2]; float colour[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordColour) == 40, "Position4TexCoordColour size");
struct Position4TexCoordR1 { float position[4]; float texCoord[2]; float r0[1]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordR1) == 28, "Position4TexCoordR1 size");
struct Position4TexCoordR2 { float position[4]; float texCoord[2]; float r0[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordR2) == 32, "Position4TexCoordR2 size");
struct Position4TexCoordR3 { float position[4]; float texCoord[2]; float r0[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordR3) == 36, "Position4TexCoordR3 size");
struct Position4TexCoordR4 { float position[4]; float texCoord[2]; float r0[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordR4) == 40, "Position4TexCoordR4 size");
struct Position4TexCoordColourR1 { float position[4]; float texCoord[2]; float colour[4]; float r0[1]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordColourR1) == 44, "Position4TexCoordColourR1 size");
struct Position4TexCoordColourR2 { float position[4]; float texCoord[2]; float colour[4]; float r0[2]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordColourR2) == 48, "Position4TexCoordColourR2 size");
struct Position4TexCoordColourR3 { float position[4]; float texCoord[2]; float colour[4]; float r0[3]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordColourR3) == 52, "Position4TexCoordColourR3 size");
struct Position4TexCoordColourR4 { float position[4]; float texCoord[2]; float colour[4]; float r0[4]; };
NPP_LAYOUT_ASSERT(sizeof(Position4TexCoordColourR4) == 56, "Position4TexCoordColourR4 size");

// A vertex type's attributes, one entry each (the binary's static members).
template <class V>
struct VertexDefinition {
	static const unsigned int num_attribs; // RECON: the arrays' length
	static const int vertex_attribs[];     // RECON: an attribute kind (unused here)
	static const int vertex_types[];       // the data type (0: Real)
	static const int vertex_sizes[];       // components
	static const int vertex_offsets[];     // bytes
	static const int vertex_attrib_semantic_indices[];
	static const char* const vertex_attrib_names[];
	static const char* const vertex_attrib_semantics[];
};

// The formats' names, in BuiltInVertexFormat_Enum order.
extern const char* const BUILT_IN_VERTEX_TYPE_NAMES[VERTEX_FORMAT_COUNT];

// The format named `name` (case-sensitive), or VERTEX_FORMAT_COUNT. 0x04b02d80
BuiltInVertexFormat_Enum getVertexFormatFromString(const String& name);
// Fills `attributes` from V's definition; returns the attribute count.
// (12 of the instances are functions in the binary, 0x04b04510..; the rest
// are inlined into setShaderAttributes.)
template <class V>
unsigned int setShaderAttributesByType(ShaderAttribute* attributes);
// Fills `attributes` for a built-in format; returns the attribute count
// (0, writing nothing, for any other value). 0x04b031a0
unsigned int setShaderAttributes(ShaderAttribute* attributes, BuiltInVertexFormat_Enum format);
// Sets up one attribute of a custom format (offset 0, stride = its size);
// any other type leaves it alone. RECON as shipped: position2 and position3
// say 4 elements. 0x04b02dc0
void setShaderAttribute(ShaderAttribute& attribute, BuiltInVertexAttributeType_Enum type);

} // namespace rsblsb
