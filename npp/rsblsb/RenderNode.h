#pragma once

#include "../NppVersion.h"

#include "SharedApi.h"

// The render command stream: the game records each frame's drawing into
// RenderNodes (command words in the GraphicsBody's instruction pool), the
// GraphicsBody sorts the nodes by layer and depth and merges their
// commands, and the renderer library executes them. docs/rendering.md has
// the command codes. RECON: names unless the symbols give them.
#include <cstddef>

#include "Log.h"
#include "Matrix4.h"
#include "Mutex.h"
#include "Renderer.h"
#include "String.h"
#include "VertexFormats.h"

namespace rsblsb {

// A vertex array being filled, and where it sits in the graphics body's
// caches.
template<class V>
struct VertexInfo {
	unsigned int numVerts;    // +0x00
	unsigned int numIndices;  // +0x04
	V* verts;                 // +0x08
	unsigned int* indices;    // +0x10
	unsigned int vertexStart; // +0x18 byte offset in the vertex cache
	unsigned int indexStart;  // +0x1c index offset in the index cache
	unsigned int maxVerts;    // +0x20 the vertices reserved
};

// The primitive a draw command uses. RECON: only 0 (indexed triangles) is
// seen here.
enum Shape_Enum {
	SHAPE_TRIANGLES = 0,
};

// How a texture is sampled. RECON: only 0 is seen here.
enum SamplerState_Enum {
	SAMPLER_STATE_DEFAULT = 0,
};

// Blend and depth-test settings: passed through to the renderer as numbers.
// RECON: the values' meanings are the renderer library's.
enum BlendState_Enum : int;
enum GraphicTest_Enum : int;


// The command codes a RenderNode writes (the first word of each command;
// the arguments follow). RECON: names after the methods that write them.
enum RenderCommand_Enum : unsigned int {
	RENDER_COMMAND_SKIP1 = 1,                      // one word the GL renderer skips (RECON: name)
	RENDER_COMMAND_CLEAR_SCREEN = 2,               // target, r, g, b, a
	RENDER_COMMAND_CLEAR_DEPTH = 3,                // depth
	RENDER_COMMAND_CLEAR_COLOUR_DEPTH = 4,         // r, g, b, a, depth
	RENDER_COMMAND_CLEAR_STENCIL = 5,              // stencil
	RENDER_COMMAND_CLEAR_DEPTH_STENCIL = 6,        // depth, stencil
	RENDER_COMMAND_CLEAR_ALL = 7,                  // r, g, b, a, depth, stencil
	RENDER_COMMAND_DRAW = 8,                       // shape, first, count, vertex start, stride, attributes, (offset, size, type)... (RECON: name)
	RENDER_COMMAND_DRAW_INDEXED = 9,               // see drawIndexShape
	RENDER_COMMAND_LINE_WIDTH = 10,                // width
	RENDER_COMMAND_ENABLE_CULLING = 11,
	RENDER_COMMAND_DISABLE_CULLING = 12,
	RENDER_COMMAND_COLOUR_WRITE = 13,              // target, r, g, b, a (0/1)
	RENDER_COMMAND_RENDER_TO_BUFFER = 14,          // render buffer id
	RENDER_COMMAND_END_RENDER_TO_BUFFER = 15,
	RENDER_COMMAND_RENDER_TO_SCREEN = 16,
	RENDER_COMMAND_END_RENDER_TO_SCREEN = 17,
	RENDER_COMMAND_USE_SHADER = 18,                // shader
	RENDER_COMMAND_TEXTURE = 20,                   // shader, slot, texture, sampler, stage
	RENDER_COMMAND_RENDER_BUFFER_TEXTURE = 21,     // shader, slot, buffer id, index, sampler, stage
	RENDER_COMMAND_UNIFORM_FLOAT1 = 22,            // shader, slot, stage, then the values
	RENDER_COMMAND_UNIFORM_FLOAT2 = 23,
	RENDER_COMMAND_UNIFORM_FLOAT3 = 24,
	RENDER_COMMAND_UNIFORM_FLOAT4 = 25,
	RENDER_COMMAND_UNIFORM_INT1 = 26,
	RENDER_COMMAND_UNIFORM_INT2 = 27,
	RENDER_COMMAND_UNIFORM_INT3 = 28,
	RENDER_COMMAND_UNIFORM_INT4 = 29,
	RENDER_COMMAND_UNIFORM_MATRIX4 = 30,
	RENDER_COMMAND_SHADER_BUFFER = 31,             // buffer, count, 4 (bytes each), then the values
	RENDER_COMMAND_BLEND_STATE = 32,               // target, state
	RENDER_COMMAND_DISABLE_DEPTH_TEST = 33,
	RENDER_COMMAND_ENABLE_DEPTH_TEST = 34,         // write (0/1), test
	RENDER_COMMAND_DISABLE_DEPTH_WRITE = 35,
	RENDER_COMMAND_ENABLE_DEPTH_WRITE = 36,
	RENDER_COMMAND_ENABLE_BLENDING = 37,           // target (disableBlending writes it too)
	RENDER_COMMAND_DISABLE_BLENDING = 38,          // target: the GL renderer's glDisablei (RECON: name)
	RENDER_COMMAND_SAVE_BLEND_STATE = 39,          // target
	RENDER_COMMAND_RESTORE_BLEND_STATE = 40,       // target
	RENDER_COMMAND_PUSH_VIEWPORT = 43,
	RENDER_COMMAND_POP_VIEWPORT = 44,
	RENDER_COMMAND_VIEWPORT = 45,                  // x, y, width, height
};

class GraphicsBody;

// A vertex type a node keeps arrays for (RenderNode +0x18, 8 of them, 0x28
// bytes each; x86: +0x10, 0x1c each): the game's vertex writers
// (setCapsuleVertsNoStroke(node, ...)) write into `verts`. RECON: names;
// nothing in libRsblsbShared sets the vertex fields. Seven fields: the x86
// renderer (OpenGLRenderer.dll's setupRenderInstructionsFromNodes,
// 0x10012ff0) puts the node's frameState at +0xf0, so on x86-64 the last
// four bytes are padding.
struct RenderNodeVertexType {
	// Offsets: x86-64 (x86).
	void* verts;                   // +0x00
	unsigned int vertexStart;      // +0x08 (+0x04) RECON: name (drawIndexShape by type draws from it)
	unsigned int maxVerts;         // +0x0c (+0x08) getMaxVertsForVertexID
	unsigned int* staticIndices;   // +0x10 (+0x0c) allocateStaticIndices: in the index cache
	unsigned int staticIndexStart; // +0x18 (+0x10) the first one's index in the cache
	unsigned int maxIndices;       // +0x1c (+0x14) how many
	unsigned int vertexSize;       // +0x20 (+0x18) getVertexSize
};
NPP_LAYOUT_ASSERT(sizeof(RenderNodeVertexType) == 0x28, "RenderNodeVertexType size");
const int kMaxRenderNodeVertexTypes = 8;

// One layer of drawing: a command stream (0x1b8 bytes in the binary).
class RenderNode {
public:
	bool isActive() const { return active; }           // 0x04afec50
	void setActive(bool value) { active = value; }     // 0x04afece0
	void activate() { active = true; }                 // 0x04afecf0
	void deactivate() { active = false; }              // 0x04afed00
	void setLayer(int value) { layer = value; }        // 0x04afec60
	int getLayer() const { return layer; }             // 0x04afec80
	void setDepth(float value) { depth = value; }      // 0x04afec70
	float getDepth() const { return depth; }           // 0x04afec90
	unsigned int getNumVertexTypes() const { return numVertexTypes; }                              // 0x04afeca0
	unsigned int getVertexSize(unsigned int type) const { return vertexTypes[type].vertexSize; }  // 0x04afecb0
	unsigned int getMaxVertsForVertexID(unsigned int type) const { return vertexTypes[type].maxVerts; } // 0x04afecc0
	unsigned int getMaxIndicesForVertexID(unsigned int type) const { return vertexTypes[type].maxIndices; } // 0x04afecd0
	// Hands the node back (GraphicsBody::freeRenderNode, which does
	// nothing). 0x04afed10
	void free();

	// Reserves `count` indices of the graphics body's index cache for
	// vertex type `type`, for the whole frame (no overflow check).
	// 0x04afed70
	bool allocateStaticIndices(unsigned int count, unsigned int type);
	// Static index `index` of `type` (both 0x04afed30 / 0x04afed50).
	unsigned int* getStaticIndex(unsigned int which, unsigned int type)
	{
		return vertexTypes[type].staticIndices + which;
	}
	unsigned int* getStaticIndices(unsigned int first, unsigned int type)
	{
		return vertexTypes[type].staticIndices + first;
	}

	// The commands (RenderNode.cpp; none checks the room left).
	void clearScreen(Colour colour, unsigned int target);                  // 0x04afedb0
	void clearDepthBuffer(float value);                                     // 0x04afee40
	void clearColourDepthBuffer(Colour colour, float depthValue);                // 0x04afee60
	void clearStencilBuffer(int stencil);                                   // 0x04afeef0
	void clearDepthStencilBuffer(float depthValue, int stencil);                 // 0x04afef10
	void clearAll(Colour colour, float depthValue, int stencil);                 // 0x04afef40
	void setLineWidth(float width);                                         // 0x04afefd0
	void enableCulling();                                                   // 0x04afeff0
	void disableCulling();                                                  // 0x04aff010
	void startRenderToBuffer(const RenderBufferLookup& buffer);             // 0x04aff030
	void endRenderToBuffer();                                               // 0x04aff050
	void renderToScreen();                                                  // 0x04aff070
	void endRenderToScreen();                                               // 0x04aff090
	void setBlendState(BlendState_Enum state, unsigned int target);         // 0x04aff0b0
	void saveBlendState(unsigned int target);                               // 0x04aff0e0
	void restoreBlendState(unsigned int target);                            // 0x04aff100
	void setDefaultBlendState(unsigned int target);                         // 0x04aff120 state 0
	void enableDepthTest(bool write, GraphicTest_Enum test);                // 0x04aff150
	void disableDepthTest();                                                // 0x04aff180
	void enableDepthWrite();                                                // 0x04aff1a0
	void disableDepthWrite();                                               // 0x04aff1c0
	void enableBlending(unsigned int target);                               // 0x04aff1e0
	// RECON: writes enableBlending's code (37), as the binary does.
	void disableBlending(unsigned int target);                              // 0x04aff200
	void setColourWriteFlag(bool r, bool g, bool b, bool a, int target);    // 0x04aff220
	void useShader(unsigned int shader);                                    // 0x04aff280
	void setShaderUniform(unsigned int shader, unsigned int slot, float x, ShaderStage_Enum stage); // 0x04aff2a0
	void setShaderUniform(unsigned int shader, unsigned int slot, float x, float y, ShaderStage_Enum stage); // 0x04aff2f0
	void setShaderUniform(unsigned int shader, unsigned int slot, float x, float y, float z,
		ShaderStage_Enum stage); // 0x04aff350
	void setShaderUniform(unsigned int shader, unsigned int slot, float x, float y, float z, float w,
		ShaderStage_Enum stage); // 0x04aff3b0
	void setShaderUniform(unsigned int shader, unsigned int slot, Vec4 value, ShaderStage_Enum stage); // 0x04aff420
	void setShaderUniform(unsigned int shader, unsigned int slot, Vec3 value, ShaderStage_Enum stage); // 0x04aff4a0
	void setShaderUniform(unsigned int shader, unsigned int slot, Vec2 value, ShaderStage_Enum stage); // 0x04aff510
	// The colour as four floats (channel / 255).
	void setShaderUniform(unsigned int shader, unsigned int slot, Colour colour, ShaderStage_Enum stage); // 0x04aff570
	void setShaderUniform(unsigned int shader, unsigned int slot, int x, ShaderStage_Enum stage); // 0x04aff620
	void setShaderUniform(unsigned int shader, unsigned int slot, int x, int y, ShaderStage_Enum stage); // 0x04aff670
	void setShaderUniform(unsigned int shader, unsigned int slot, int x, int y, int z,
		ShaderStage_Enum stage); // 0x04aff6d0
	void setShaderUniform(unsigned int shader, unsigned int slot, int x, int y, int z, int w,
		ShaderStage_Enum stage); // 0x04aff740
	void setShaderUniform(unsigned int shader, unsigned int slot, Matrix4 matrix, ShaderStage_Enum stage); // 0x04aff890
	void setTexture(unsigned int shader, unsigned int slot, SamplerState_Enum sampler, TextureLookup texture,
		ShaderStage_Enum stage); // 0x04aff7c0
	void setTexture(unsigned int shader, unsigned int slot, SamplerState_Enum sampler, RenderBufferLookup buffer,
		unsigned int bufferIndex, ShaderStage_Enum stage); // 0x04aff820
	void setShaderBuffer(unsigned int buffer, Colour colour);              // 0x04aff9c0
	void setShaderBuffer(unsigned int buffer, Vec4 value);                 // 0x04affa70
	void setShaderBuffer(unsigned int buffer, Vec3 value);                 // 0x04affaf0
	void setShaderBuffer(unsigned int buffer, Vec2 value);                 // 0x04affb60
	void setShaderBuffer(unsigned int buffer, float x, float y, float z, float w); // 0x04affbc0
	void setShaderBuffer(unsigned int buffer, float x, float y, float z);  // 0x04affc20
	void setShaderBuffer(unsigned int buffer, float x, float y);           // 0x04affc80
	void setShaderBuffer(unsigned int buffer, float x);                    // 0x04affcd0
	void setShaderBuffer(unsigned int buffer, Matrix4 matrix);             // 0x04affd20
	void setShaderBuffer(unsigned int buffer, const float* values, unsigned int count); // 0x04affe50
	void pushViewport();                                                    // 0x04affec0
	void popViewport();                                                     // 0x04affee0
	void setViewPort(float x, float y, float width, float height);          // 0x04afff00

	// Draws `info`'s indices (header templates; the binary has one copy per
	// vertex type, e.g. Position2 0x04833940, Position2TexCoord 0x049710e0):
	// the command, the shape, the first index, the count, the arrays'
	// cache offsets and the vertex layout. Nothing when there are no indices.
	template<class V>
	void drawIndexShape(Shape_Enum shape, VertexInfo<V> info)
	{
		drawIndexShape(shape, info.numIndices, info, 0);
	}
	template<class V>
	void drawIndexShape(Shape_Enum shape, unsigned int count, VertexInfo<V> info, unsigned int firstIndex)
	{
		if (count == 0) {
			return;
		}
		commands[numCommands++] = RENDER_COMMAND_DRAW_INDEXED;
		commands[numCommands++] = shape;
		commands[numCommands++] = firstIndex;
		commands[numCommands++] = count;
		commands[numCommands++] = info.vertexStart;
		commands[numCommands++] = info.indexStart;
		commands[numCommands++] = info.maxVerts;
		commands[numCommands++] = sizeof(V);
		commands[numCommands++] = VertexDefinition<V>::num_attribs;
		for (unsigned int a = 0; a < VertexDefinition<V>::num_attribs; a++) {
			commands[numCommands++] = VertexDefinition<V>::vertex_offsets[a];
			commands[numCommands++] = VertexDefinition<V>::vertex_sizes[a];
			commands[numCommands++] = VertexDefinition<V>::vertex_types[a];
		}
	}
	// The same from the node's own vertices of `type` (written by the
	// setCapsuleVerts... node overloads) and their static indices; call with
	// the vertex type named. VertexVectorCapsuleNoStroke 0x04a48020.
	template<class V>
	void drawIndexShape(Shape_Enum shape, unsigned int count, unsigned int type, unsigned int firstIndex)
	{
		if (count == 0) {
			return;
		}
		const RenderNodeVertexType& vertices = vertexTypes[type];
		commands[numCommands++] = RENDER_COMMAND_DRAW_INDEXED;
		commands[numCommands++] = shape;
		commands[numCommands++] = firstIndex;
		commands[numCommands++] = count;
		commands[numCommands++] = vertices.vertexStart;
		commands[numCommands++] = vertices.staticIndexStart;
		commands[numCommands++] = vertices.maxVerts;
		commands[numCommands++] = sizeof(V);
		commands[numCommands++] = VertexDefinition<V>::num_attribs;
		for (unsigned int a = 0; a < VertexDefinition<V>::num_attribs; a++) {
			commands[numCommands++] = VertexDefinition<V>::vertex_offsets[a];
			commands[numCommands++] = VertexDefinition<V>::vertex_sizes[a];
			commands[numCommands++] = VertexDefinition<V>::vertex_types[a];
		}
	}

	// Offsets: x86-64 (x86; 0x144 bytes, OpenGLRenderer.dll 0x10012ff0).
	unsigned int* commands = nullptr;   // +0x00 in the body's instruction pool
	unsigned int numCommands = 0;       // +0x08 (+0x04)
	unsigned int maxCommands = 0;       // +0x0c (+0x08) reserved by getNewRenderNode (not enforced)
	unsigned int numVertexTypes = 0;    // +0x10 (+0x0c)
	RenderNodeVertexType vertexTypes[kMaxRenderNodeVertexTypes] = {}; // +0x18 (+0x10)
	// +0x158 (+0xf0) RECON: 64 bytes cleared after each frame's merge
	// (setupRenderInstructionsFromNodes, in two halves); nothing here sets
	// them. Not 64-bit words: the x86 node is 0x144 bytes, 4-byte aligned.
	unsigned int frameState[16] = {};
	bool active = false;                // +0x198 (+0x130)
	float depth = 0.0f;                 // +0x19c (+0x134)
	int layer = 0;                      // +0x1a0 (+0x138)
	GraphicsBody* body = nullptr;       // +0x1a8 (+0x13c)
	unsigned int index = 0;             // +0x1b0 (+0x140) in the body's pool
};
NPP_LAYOUT_ASSERT(offsetof(RenderNode, vertexTypes) == 0x18, "RenderNode layout");
NPP_LAYOUT_ASSERT(offsetof(RenderNode, active) == 0x198, "RenderNode layout");
NPP_LAYOUT_ASSERT(offsetof(RenderNode, index) == 0x1b0 && sizeof(RenderNode) == 0x1b8, "RenderNode layout");
NPP_LAYOUT_ASSERT_X86(offsetof(RenderNode, frameState) == 0xf0 && sizeof(RenderNode) == 0x144, "RenderNode x86 layout");

// The node order: active nodes first, then by layer, then by depth within
// a layer. RECON: a NaN depth makes a node less than itself (the sort can
// then run off the array, as in the binary). 0x04afe9e0
struct RenderNodeLess {
	bool operator()(const RenderNode* a, const RenderNode* b) const;
};

// The game's render budgets (GameExportAPI::graphicsBody; GraphicsBody::init
// copies it to +0x50). RECON: names, from what init allocates.
struct GraphicsBodyConfig {
	unsigned int numRenderInstructions; // +0x00 (+0x20: 4 bytes each)
	unsigned int numRenderNodes;        // +0x04 (+0x48: 0x1b8 bytes each, +0x40 their pointers)
	unsigned int vertexCacheSize;       // +0x08 bytes
	unsigned int indexCacheSize;        // +0x0c indices
};

// The frame's render state: the nodes, their command pool, the merged
// command list the renderer reads, and the vertex and index caches (0x98
// bytes in the binary). Its constructor (0x04afe260) only sets the lock and
// the two fields after it.
class GraphicsBody {
public:
	// Allocates the caches and node pools for `config` and empties them.
	// RECON: no allocation is checked. 0x04afe290
	void init(const GraphicsBodyConfig& config);
	// Frees what init allocated. RECON: the binary delete[]s the two node
	// arrays it malloc'd; free here. 0x04afe7e0
	void shutdown();
	// The next node of the pool, with `numCommands` words of the command
	// pool (not checked against its size), active or not, on `layer`.
	// Null, after a warning, when the pool is used up. 0x04afe380
	RenderNode* getNewRenderNode(unsigned int numCommands, bool active, int layer);
	void freeRenderNode(RenderNode*) {} // 0x04afe430 (empty)
	// Sorts the node pointers (RenderNodeLess, libstdc++'s std::sort), then
	// recounts the active ones. RECON: only when the last node is
	// inactive, and then as numNodes - 1. 0x04afe440
	void sortNodeList();
	// Copies the first numActiveNodes nodes' commands, in order, into the
	// merged list, then empties every node and the caches for the next
	// frame. 0x04afe6c0
	void setupRenderInstructionsFromNodes();

	// Reserves `numVerts` vertices and `numIndices` indices for `info`
	// (empty, with a null array when a cache is full). Inline in the
	// binary's callers.
	template<class V>
	void allocDynamicVerts(VertexInfo<V>& info, unsigned int numVerts, unsigned int numIndices)
	{
		const unsigned int vertexStart = vertexCacheUsed;
		const unsigned int indexStart = indexCacheUsed;
		info.numVerts = 0;
		info.numIndices = 0;
		const unsigned int vertexEnd = vertexStart + numVerts * static_cast<unsigned int>(sizeof(V));
		if (vertexEnd > vertexCacheSize) {
			__RSBLSB_LOG_ERROR("Overflow of vertex cache, requesting %d but there isn't enough room in the cache.",
				numVerts);
			info.verts = nullptr;
		}
		else {
			info.verts = reinterpret_cast<V*>(vertexCache + vertexStart);
			vertexCacheUsed = vertexEnd;
		}
		if (indexStart + numIndices > indexCacheSize) {
			__RSBLSB_LOG_ERROR("Overflow of index cache, requesting %d but there isn't enough room in the cache.",
				numIndices);
			info.indices = nullptr;
		}
		else {
			info.indices = indexCache + indexStart;
			indexCacheUsed = indexStart + numIndices;
		}
		info.vertexStart = vertexStart;
		info.indexStart = indexStart;
		info.maxVerts = numVerts;
	}

	unsigned int numNodes = 0;                 // +0x00 handed out this frame
	unsigned int vertexCacheUsed = 0;          // +0x04 bytes
	unsigned int indexCacheUsed = 0;           // +0x08 indices
	unsigned char* vertexCache = nullptr;      // +0x10
	unsigned int* indexCache = nullptr;        // +0x18
	unsigned int* commandPool = nullptr;       // +0x20 the nodes' command words
	unsigned int* renderInstructions = nullptr; // +0x28 the merged list (pool + 2 words a node)
	unsigned int commandPoolUsed = 0;          // +0x30
	unsigned int numRenderInstructions = 0;    // +0x34 in renderInstructions
	unsigned int numActiveNodes = 0;           // +0x38
	unsigned int commandPoolSize = 0;          // +0x3c
	RenderNode** sortedNodes = nullptr;        // +0x40 into nodePool
	RenderNode* nodePool = nullptr;            // +0x48
	// +0x50 init's GraphicsBodyConfig, copied.
	unsigned int configNumRenderInstructions = 0; // +0x50
	unsigned int maxNodes = 0;                 // +0x54
	unsigned int vertexCacheSize = 0;          // +0x58 bytes
	unsigned int indexCacheSize = 0;           // +0x5c indices
	// +0x60 (x86 +0x44) RECON: unused here. The constructor's byte at +0x88
	// is its flag (0x04afe260).
	Mutex lock;
#if !NPP_2026
	float unknown90 = 1.0f;                    // +0x90 the screen scale option (NPPGame::update: 0.91..1)
#endif
	// 2026: the screen scale is gone (npp.dll's NPPGame::update 0x10505070
	// no longer applies it); the object ends with the mutex (RsblsbShared.dll
	// clearSharedMemory 0x1000a6bd destroys it at +0x44, deletes 0x4c bytes).
};
#if NPP_PTHREADS && !NPP_2026
NPP_LAYOUT_ASSERT(offsetof(GraphicsBody, unknown90) == 0x90 && sizeof(GraphicsBody) == 0x98, "GraphicsBody layout");
#endif
NPP_LAYOUT_ASSERT_X86(!NPP_PTHREADS || !NPP_2026 || (offsetof(GraphicsBody, lock) == 0x44 && sizeof(GraphicsBody) == 0x4c),
	"GraphicsBody 2026 x86 size");
// x86: OpenGLRenderer.dll's render (0x1000df90) and
// setupRenderInstructionsFromNodes (0x10012ff0).
NPP_LAYOUT_ASSERT_X86(offsetof(GraphicsBody, renderInstructions) == 0x18 &&
		offsetof(GraphicsBody, numRenderInstructions) == 0x20 && offsetof(GraphicsBody, numActiveNodes) == 0x24 &&
		offsetof(GraphicsBody, sortedNodes) == 0x2c && offsetof(GraphicsBody, nodePool) == 0x30,
	"GraphicsBody x86 layout");

namespace shared {
extern RSBLSB_SHARED_API GraphicsBody* global_graphics_body; // _ZN6rsblsb6shared20global_graphics_bodyE
} // namespace shared
} // namespace rsblsb
