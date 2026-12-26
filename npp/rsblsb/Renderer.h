#pragma once

#include "SharedApi.h"

// The renderer interface (rsblsb::Renderer, the base of the renderer
// libraries' classes), its shader-side types and the custom vertex
// formats. Renderer.cpp has the base class's own code,
// RendererVertexDefinitions.cpp the VertexDefinitions.txt parser.
// docs/engine.md, docs/vertexdefinitions.md.
#include <map>

#include "Dictionary.h"
#include "List.h"
#include "String.h"

namespace rsblsb {
class Token;
class TGA;
struct FontData;
struct ShaderAttribute;
struct ShaderResource;
struct TextureResource;
struct FontResource;

// The shader stages ("stages": "Vertex|Fragment"; getShaderStageByName).
enum ShaderStage_Enum {
	SHADER_STAGE_VERTEX = 0x01,
	SHADER_STAGE_FRAGMENT = 0x02,
	SHADER_STAGE_GEOMETRY = 0x04,
	SHADER_STAGE_HULL = 0x08,
	SHADER_STAGE_DOMAIN = 0x10,
	SHADER_STAGE_COMPUTE = 0x20,
	SHADER_STAGE_INVALID = 0x21, // getShaderStageByName's answer for anything else
};
// A texture as the renderer finds it: the texture lookup's value and a font
// size's texture (FontData, which the renderer fills). RECON: only the index
// is known; ResourceManager sets only it (the rest is uninitialized there).
struct TextureLookup {
	unsigned int textureIndex;
	unsigned int unknown4;
	unsigned int unknown8;
};

// A shader constant block a resource file declares (Global.json's
// "ShaderBuffers"), handed to the renderer as parsed. RECON: names from the
// keys.
struct ShaderBuffer {
	unsigned int stages;     // +0x00 "shaderType": Vertex 1, Fragment 2, Geometry 4, Compute 0x20
	String name;             // +0x08
	String type;             // +0x48 e.g. "ProjectionMatrix"
	String usage;            // +0x88 e.g. "ortho.m"
	unsigned int id;         // +0xc8 0..0x400
	unsigned int gpuId;      // +0xcc "gpuid"
	unsigned int offset;     // +0xd0
	unsigned int numElements; // +0xd4
	unsigned int dataType;   // +0xd8 Real 0, Int 1, Byte 2
};

// VertexDefinitions.txt (docs/vertexdefinitions.md): custom vertex formats
// by name, each a list of attributes. RECON: names, after the file's keys.

// What the next value sets (the key before its '=').
enum CustomVertexDefinitionSetting_Enum {
	CUSTOM_VERTEX_SETTING_NONE = 0,
	CUSTOM_VERTEX_SETTING_FORMAT_ID = 1,      // VertexFormat's id
	CUSTOM_VERTEX_SETTING_FORMAT_NAME = 2,    // VertexFormat's name
	CUSTOM_VERTEX_SETTING_ATTRIBUTE_ID = 3,   // attribute's id: also its slot
	CUSTOM_VERTEX_SETTING_SEMANTIC = 4,
	CUSTOM_VERTEX_SETTING_DATA_TYPE = 5,
	CUSTOM_VERTEX_SETTING_NUM_ELEMENTS = 6,
	CUSTOM_VERTEX_SETTING_PAD = 7,
	CUSTOM_VERTEX_SETTING_ATTRIBUTE_NAME = 8,
};

// One attribute (0xa0 bytes).
struct CustomVertexAttribute {
	unsigned int id = 0;           // +0x00
	unsigned int semantic = 0;     // +0x04 the generic attribute index (Cg's aliases: POSITION 0, TEXCOORD0 8, ...)
	unsigned int dataType = 0;     // +0x08 Real 0, int 1, Byte 2
	unsigned int numElements = 0;  // +0x0c
	unsigned int pad = 0;          // +0x10 in 4-byte words
	String name;                   // +0x18 e.g. "IN.position4"
	String semanticName;           // +0x58 as written, e.g. "TEXCOORD0"
	unsigned int semanticIndex = 0; // +0x98 RECON: nothing sets it (0)
};

// One VertexFormat (0xa48 bytes). Its constructor (0x04b01850),
// destructor (0x04b01c00) and move constructor (0x04b01ec0) are the
// implicit ones, emitted for Dictionary::insert. RECON: the binary's
// constructor builds the Strings only, leaving the ints uninitialized
// (no member initializers); the `= 0`s here make them deterministic.
struct CustomVertexDefinition {
	static const int kMaxAttributes = 16;
	CustomVertexAttribute attributes[kMaxAttributes]; // +0x000 by id
	unsigned int numAttributes = 0; // +0xa00 the highest attribute slot + 1
	unsigned int id = 0;            // +0xa04
	String name;                    // +0xa08

	// RECON: the binary memsets the whole struct, Strings included (leaking
	// their heap text); the same values.
	void clear();
};

// Applies `token`'s value to `definition` per `setting` (`attribute` is the
// current attribute's slot; ATTRIBUTE_ID moves it). Logs and returns false
// for an unknown semantic or data type. 0x04afff40
bool setCustomVertexDefinition(CustomVertexDefinitionSetting_Enum setting, const Token& token,
	CustomVertexDefinition& definition, unsigned int& attribute);

// A render buffer's buffers (OpenGLRenderer's handling). RECON: names.
enum RenderBufferBufferType_Enum : int {
	RENDER_BUFFER_TYPE_NONE = 0,
	RENDER_BUFFER_TYPE_COLOUR = 1,        // a colour texture, the next draw target
	RENDER_BUFFER_TYPE_DEPTH = 2,
	RENDER_BUFFER_TYPE_STENCIL = 3,       // "not yet supported" by the GL renderer
	RENDER_BUFFER_TYPE_DEPTH_STENCIL = 4,
	RENDER_BUFFER_TYPE_COLOUR_5 = 5,      // a colour texture to createRenderBuffer too
};
// A texture's component type (GLES_TEXTURE_DATA_TYPE's order). RECON: names.
enum TextureDataType_Enum : int {
	TEXTURE_DATA_TYPE_UNSIGNED_BYTE = 0,
	TEXTURE_DATA_TYPE_BYTE = 1,
	TEXTURE_DATA_TYPE_UNSIGNED_SHORT = 2,
	TEXTURE_DATA_TYPE_SHORT = 3,
	TEXTURE_DATA_TYPE_UNSIGNED_INT = 4,
	TEXTURE_DATA_TYPE_INT = 5,
	TEXTURE_DATA_TYPE_FLOAT = 6,
};

// A render target (0x14 bytes, passed by value). RECON: names; the size
// fields from createSoftwareRenderBuffer (width * 4 * height bytes).
struct RenderBufferLookup {
	int id = -1;          // +0x00 the slot (0..127), -1 for none
	int width = 0;        // +0x04
	int height = 0;       // +0x08
	int unknown0c = 1;    // +0x0c
	int unknown10;        // +0x10 left by the constructors (NPPGame, NPPCache)
};

// The renderer's viewport (OpenGLRenderer: RENDER_TO_BUFFER sets {0, width,
// 0, height}; the final blit's rectangle is {x, x + w, y, y + h}). RECON:
// names; the GL renderer passes (left, top, right, bottom) to glViewport.
struct RenderViewport {
	int left;   // +0x00
	int right;  // +0x04
	int top;    // +0x08
	int bottom; // +0x0c
};

// A CPU-side render buffer (Renderer +0x48, 128 of them): _setupFrame
// copies `cpuData` into `mappedData` each frame. RECON: names.
struct SoftwareRenderBuffer {
	RenderBufferLookup lookup;  // +0x00
	unsigned char* cpuData = nullptr;    // +0x18
	unsigned char* mappedData = nullptr; // +0x20
	unsigned int size = 0;      // +0x28 bytes
};
const int kMaxSoftwareRenderBuffers = 0x80;

class GraphicsBody;

// The renderer interface: a shared library ("lib<renderer>.so",
// libOpenGLRenderer.so) exports getRenderer (BaseGame.h). Slots from the
// executable's rsblsb::Renderer vtable (all pure) and OpenGLRenderer's
// names. RECON: return types the engine does not use.
class Renderer {
public:
	Renderer();          // 0x04b006f0
	virtual ~Renderer(); // 0x04b007e0
	virtual bool init(GraphicsBody& body) = 0;              // +0x10 Engine::main, once
	virtual bool restart(GraphicsBody& body) = 0;           // +0x18
	virtual void shutdown() = 0;                            // +0x20
	virtual void render(const GraphicsBody& body) = 0;      // +0x28 the frame's render nodes
	virtual void setupFrame(GraphicsBody& body) = 0;        // +0x30
	virtual void endFrame(GraphicsBody& body) = 0;          // +0x38
	// Builds a shader from its file (ResourceManager::incrementalProcess);
	// the files' newest modification time (the GL renderer's answer).
	virtual long long loadShaderFromResource(const ShaderResource& shader, const String& path) = 0; // +0x40
	virtual bool createTexture(const TGA& image, const TextureResource& texture) = 0;       // +0x48
	// Uploads a font size's glyphs; sets data.texture.
	virtual bool createFontTexture(FontData& data, const FontResource& font) = 0;           // +0x50
	virtual void freeTexture(unsigned int index) = 0;                                       // +0x58
	virtual RenderBufferLookup createRenderBuffer(int width, int height, RenderBufferBufferType_Enum type,
		TextureDataType_Enum dataType, int count) = 0;                                      // +0x60
	virtual bool addBufferToRenderBuffer(RenderBufferLookup& buffer, RenderBufferBufferType_Enum type,
		TextureDataType_Enum dataType, int count) = 0;                                      // +0x68
	virtual void freeRenderBuffer(RenderBufferLookup buffer) = 0;                           // +0x70
	virtual void registerShaderBuffer(const ShaderBuffer& buffer) = 0;                      // +0x78

	// Empty. 0x04b008e0
	void setupDimensions() {}
	// setupFrame, then each software buffer's CPU copy into its mapping.
	// 0x04b008f0
	void _setupFrame(GraphicsBody& body);
	// endFrame. 0x04b00940
	void _endFrame(GraphicsBody& body) { endFrame(body); }
	// (Re)allocates software buffer `buffer.id` (both copies, width * 4 *
	// height bytes) and returns it; null, after a printf, past slot 127.
	// RECON: id -1 writes over the binary's +0x18..+0x40 (the vertex
	// formats' map header); a file-scope buffer stands in for it here. 0x04b01650
	SoftwareRenderBuffer* createSoftwareRenderBuffer(RenderBufferLookup buffer);
	// Frees a software buffer's copies (printf past slot 127). 0x04b01750
	void freeSoftwareRenderBuffer(RenderBufferLookup buffer);
	// createRenderBuffer at r_screenwidth x r_screenheight. 0x04b017d0
	RenderBufferLookup createFullscreenRenderBuffer(RenderBufferBufferType_Enum type, TextureDataType_Enum dataType,
		int count);

	// Reads the custom vertex formats from `path` (VertexDefinitions.txt;
	// Engine::main). False, after a log, on the first syntax error (the
	// formats closed before it are kept); true when the file does not open.
	// 0x04b00950
	bool parseVertexDefinitionFile(const String& path);
	// Fills `attributes` from the custom vertex format `name`: offsets in
	// order, each attribute's element size in `stride`. Returns the
	// attribute count, 0 when there is no such format. 0x04b014e0
	unsigned int setCustomShaderAttributes(ShaderAttribute* attributes, const String& name);

	// +0x08 RECON: name. When false, the CPU copies of uploaded textures
	// and fonts are freed. True after construction.
	bool keepLoadMemory = true;
	// +0x10 the formats by name.
	Dictionary<String, CustomVertexDefinition> customVertexDefinitions;
	int unknown40 = 3;          // +0x40 RECON
	bool initialized = false;   // +0x44 set by init (Engine::main waits for it)
	SoftwareRenderBuffer softwareBuffers[kMaxSoftwareRenderBuffers]; // +0x48
	// The constructor's memset (+0x48..+0x1858) zeroes the three below; the
	// platform's renderer sets maxRenderTargets.
	int unknown1848 = 0; // +0x1848 RECON
	// +0x184c how many render targets a pass can draw into at once (MRT):
	// below 2, NPPGame::setupRenderVars turns r_use_mrt off. RECON: name.
	int maxRenderTargets = 0;
	int maxFragmentTextureUnits = 0; // +0x1850 RECON: names (the GL renderer's init)
	int maxVertexTextureUnits = 0;   // +0x1854
	// +0x1858 the shader folder under Shaders/ (e.g. "glsl"). RECON: name.
	String shaderFolder;
	RenderViewport viewport;              // +0x1898 not set by the constructor
	List<RenderViewport> viewportStack;   // +0x18a8 PUSH / POP_VIEWPORT
};
// Offsets as libnpp.so's Renderer (the module boundary: npp.dll reads
// maxRenderTargets, the renderer library derives from this class).
NPP_LAYOUT_ASSERT(offsetof(Renderer, keepLoadMemory) == 0x08, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, customVertexDefinitions) == 0x10, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, unknown40) == 0x40, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, initialized) == 0x44, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, softwareBuffers) == 0x48, "Renderer layout");
NPP_LAYOUT_ASSERT(sizeof(SoftwareRenderBuffer) == 0x30, "SoftwareRenderBuffer size");
NPP_LAYOUT_ASSERT(offsetof(Renderer, maxRenderTargets) == 0x184c, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, shaderFolder) == 0x1858, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, viewport) == 0x1898, "Renderer layout");
NPP_LAYOUT_ASSERT(offsetof(Renderer, viewportStack) == 0x18a8, "Renderer layout");
NPP_LAYOUT_ASSERT(sizeof(Renderer) == 0x18c0, "Renderer size");

namespace shared {
extern RSBLSB_SHARED_API Renderer* global_renderer; // _ZN6rsblsb6shared15global_rendererE
} // namespace shared
} // namespace rsblsb
