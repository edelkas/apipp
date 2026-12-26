// The svar store (libRsblsbShared's Svars, as compiled into libnpp.so).
#include "Svars.h"

#include <cstdlib>
#include <cstring>
#include <string.h>

#include "GccSort.h"


namespace rsblsb {

// The empty String (libRsblsbShared's global). RECON: defined here, its first user.
const String EMPTY_STRING;

namespace {
// strdup.
char* copyText(const char* text)
{
#ifdef _MSC_VER
	return ::_strdup(text);
#else
	return ::strdup(text);
#endif
}

// 0x04cc7b30 (rizin)
const char* const STATE_VAR_TYPE_NAMES[16] = {
	"None", "bool", "int", "r32", "Vec2", "Vec3", "Vec4", "Colour", "String", "Unused9", "Unused10", "Unused11",
	"Unused12", "Unused13", "Unused14", "Unused15",
};

const int kKeysBytes = 0x4000;
const int kNamesBytes = 0x10000;
const int kValuesBytes = 0x18000;
const int kMaxNameLength = 31;

int slotOf(unsigned int flags) { return static_cast<int>(flags & 0xffff); }
SvarType_Enum typeOf(unsigned int flags) { return static_cast<SvarType_Enum>((flags >> 16) & 0xf); }
int lengthOf(unsigned int flags) { return static_cast<int>((flags >> 20) & 0x1f); }
bool lockedFor(unsigned int stored, unsigned int flags)
{
	return (flags & SVAR_FLAG_FORCE) == 0 && (stored & (SVAR_FLAG_LOCKED << 25)) != 0;
}

// A String svar's value: the text and its capacity (4 slots; the binary
// stores them unaligned, as 8 + 4 bytes).
char* stringText(const void* value)
{
	char* text;
	std::memcpy(&text, value, sizeof(text));
	return text;
}
void setStringValue(void* value, char* text, int capacity)
{
	std::memcpy(value, &text, sizeof(text));
	std::memcpy(static_cast<unsigned char*>(value) + 8, &capacity, sizeof(capacity));
}
int stringCapacity(const void* value)
{
	int capacity;
	std::memcpy(&capacity, static_cast<const unsigned char*>(value) + 8, sizeof(capacity));
	return capacity;
}

// std::sort for SortSvarHashKey (by hash), libstdc++'s way (GccSort.h): the
// order of equal hashes depends on the algorithm. The binary's
// instantiations: 0x04b42ac0 __introsort_loop, 0x04b42bf0
// __final_insertion_sort, 0x04b42d60 partial_sort, 0x04b42e80 __heap_select.
void sortKeys(SvarKeyHash* first, SvarKeyHash* last)
{
	gccSort(first, last, [](const SvarKeyHash& a, const SvarKeyHash& b) { return a.hash < b.hash; });
}
} // namespace

const char* getSvarTypeName(SvarType_Enum type) { return STATE_VAR_TYPE_NAMES[type & 0xf]; }

Svars::Svars()
{
	keys = static_cast<SvarKeyHash*>(std::malloc(kKeysBytes));
	names = static_cast<char(*)[32]>(std::malloc(kNamesBytes));
	values = static_cast<unsigned int*>(std::malloc(kValuesBytes));
	count = 0;
	nextSlot = 0;
}

Svars::~Svars()
{
	for (int i = 0; i < count; i++) {
		unsigned int flags = keys[i].flags;
		if (typeOf(flags) == SVAR_TYPE_STRING) {
			const char* name = names[slotOf(flags)];
			std::free(stringText(getValByHash(hashName(name), name, nullptr, nullptr)));
		}
	}
	std::free(names);
	std::free(keys);
	std::free(values);
	loadedFiles.freeData();
}

const void* Svars::getValByHash(int hash, const char* name, unsigned int* flags, int* index) const
{
	int total = count;
	int low = 0;
	int high = total; // RECON: one past the last entry, as the binary
	while (low <= high) {
		int mid = (high - low) / 2 + low;
		int found = keys[mid].hash;
		if (hash < found) {
			high = mid - 1;
			continue;
		}
		if (hash > found) {
			low = mid + 1;
			continue;
		}
		int length = static_cast<int>(std::strlen(name));
		unsigned int stored = keys[mid].flags;
		int slot = slotOf(stored);
		bool sameAsPrevious = mid != 0 && keys[mid - 1].hash == hash;
		bool sameAsNext = mid != total - 1 && keys[mid + 1].hash == hash;
		if (!sameAsPrevious && !sameAsNext) {
			if (flags != nullptr) {
				*flags = stored;
			}
			if (index != nullptr) {
				*index = mid;
			}
			return values + slot;
		}
		__RSBLSB_LOG_WARNING("SVARS: HASH COLLISION DETECTION HAS NEVER BEEN TESTED!!!! TEST IT NOW1!!!!!shift+one");
		if (length > kMaxNameLength) {
			break;
		}
		// RECON: the binary compares `length` characters (so a stored name
		// that the lookup is a prefix of matches), here without checking the
		// stored length; the scans below do check it, never look at entry 0,
		// and report `mid`'s flags and index for what they find.
		int match = -1;
		if (std::strncmp(names[slot], name, length) == 0) {
			match = slot;
		}
		for (int k = mid - 1; match < 0 && k > 0 && keys[k].hash == hash; k--) {
			if (lengthOf(keys[k].flags) == length && std::strncmp(names[slotOf(keys[k].flags)], name, length) == 0) {
				match = slotOf(keys[k].flags);
			}
		}
		for (int k = mid + 1; match < 0 && k < count && keys[k].hash == hash; k++) {
			if (lengthOf(keys[k].flags) == length && std::strncmp(names[slotOf(keys[k].flags)], name, length) == 0) {
				match = slotOf(keys[k].flags);
			}
		}
		if (match < 0) {
			break;
		}
		if (flags != nullptr) {
			*flags = keys[mid].flags;
		}
		if (index != nullptr) {
			*index = mid;
		}
		return values + match;
	}
	if (flags != nullptr) {
		*flags = 0;
	}
	if (index != nullptr) {
		*index = -1;
	}
	return nullptr;
}

void* Svars::insertNewVal(const char* name, unsigned int flags, SvarType_Enum type, unsigned int* outFlags, int* outIndex)
{
	int length = static_cast<int>(std::strlen(name));
	if (length > kMaxNameLength) {
		__RSBLSB_LOG_ERROR("SVARS: Unable to create a new value.  Name too long: %s", name);
		return nullptr;
	}
	int entry = count;
	count++;
	int slot = nextSlot;
	void* value = values + slot;
	int size = 0;
	switch (type) {
	case SVAR_TYPE_NONE: size = 0; break;
	case SVAR_TYPE_BOOL:
	case SVAR_TYPE_INT:
	case SVAR_TYPE_REAL:
	case SVAR_TYPE_COLOUR: size = 1; break;
	case SVAR_TYPE_VEC2: size = 2; break;
	case SVAR_TYPE_VEC3: size = 3; break;
	case SVAR_TYPE_VEC4:
	case SVAR_TYPE_STRING: size = 4; break;
	default: __RSBLSB_LOG_ERROR("SVARS: insertNewVal received unrecognized type: %d", type); break;
	}
	nextSlot += size;
	keys[entry].hash = hashName(name);
	// RECON: names are kept by value slot (past 2048 slots, beyond the names'
	// allocation, as in the binary).
	std::strcpy(names[slot], name);
	unsigned int stored = ((flags ^ 0xffffffc0u) << 25) | ((static_cast<unsigned int>(length) << 20) & 0x1f00000) |
		((static_cast<unsigned int>(type) & 0xf) << 16) | (static_cast<unsigned int>(slot) & 0xffff);
	keys[entry].flags = stored;
	if (outFlags != nullptr) {
		*outFlags = stored;
	}
	if (outIndex != nullptr) {
		*outIndex = entry;
	}
	sortKeys(keys, keys + count);
	return value;
}

bool Svars::getBool(const char* name) const
{
	unsigned int flags;
	const void* value = getValByHash(hashName(name), name, &flags, nullptr);
	if (value == nullptr) {
		__RSBLSB_LOG_WARNING("SVAR: %s not found (looking for bool)", name);
		return false;
	}
	if (typeOf(flags) != SVAR_TYPE_BOOL) {
		__RSBLSB_LOG_WARNING("SVAR: Unable to get %s as bool.  original type: %s", name, getSvarTypeName(typeOf(flags)));
		return false;
	}
	return *static_cast<const int*>(value) != 0;
}

int Svars::getInt(const char* name) const
{
	unsigned int flags;
	const void* value = getValByHash(hashName(name), name, &flags, nullptr);
	if (value == nullptr) {
		__RSBLSB_LOG_WARNING("SVAR: %s not found (looking for int)", name);
		return 0;
	}
	switch (typeOf(flags)) {
	case SVAR_TYPE_REAL: return static_cast<int>(*static_cast<const float*>(value));
	case SVAR_TYPE_INT: return *static_cast<const int*>(value);
	default:
		__RSBLSB_LOG_WARNING("SVAR: Unable to get %s as int. original type: %s", name, getSvarTypeName(typeOf(flags)));
		return 0;
	}
}

float Svars::getReal(const char* name) const
{
	unsigned int flags;
	const void* value = getValByHash(hashName(name), name, &flags, nullptr);
	if (value == nullptr) {
		__RSBLSB_LOG_WARNING("SVAR: %s not found (looking for Real)", name);
		return 0.0f;
	}
	switch (typeOf(flags)) {
	case SVAR_TYPE_INT: return static_cast<float>(*static_cast<const int*>(value));
	case SVAR_TYPE_REAL: return *static_cast<const float*>(value);
	default:
		__RSBLSB_LOG_WARNING("SVAR: Unable to get %s as Real. original type: %s", name, getSvarTypeName(typeOf(flags)));
		return 0.0f;
	}
}

Vec2 Svars::getVec2(const char* name) const
{
	unsigned int flags;
	const void* value = getValByHash(hashName(name), name, &flags, nullptr);
	if (value == nullptr) {
		__RSBLSB_LOG_WARNING("SVAR: %s not found (looking for Vec2)", name);
		return Vec2{0.0f, 0.0f}; // ZERO_VEC2
	}
	SvarType_Enum type = typeOf(flags);
	if (type == SVAR_TYPE_VEC2 || type == SVAR_TYPE_VEC3 || type == SVAR_TYPE_VEC4) {
		Vec2 v;
		std::memcpy(&v, value, sizeof(v));
		return v;
	}
	__RSBLSB_LOG_WARNING("SVAR: %s is not a Vec2 (or Vec3 or Vec4).  It's a: %s", name, getSvarTypeName(type));
	return Vec2{0.0f, 0.0f};
}

// -- set* --------------------------------------------------------------------
// Each: an existing svar of an accepted type is overwritten unless locked; a
// missing one is created (the value written into its fresh slots).

void* Svars::findForSet(const char* name, unsigned int& stored, int& index) const
{
	return const_cast<void*>(getValByHash(hashName(name), name, &stored, &index));
}

int Svars::setInt(const char* name, int value, unsigned int flags)
{
	unsigned int stored;
	int index;
	void* slot = findForSet(name, stored, index);
	if (slot == nullptr) {
		slot = insertNewVal(name, flags, SVAR_TYPE_INT, nullptr, nullptr);
		if (slot == nullptr) {
			return SVAR_SET_FAILED;
		}
		std::memcpy(slot, &value, sizeof(value));
		return SVAR_SET_CREATED;
	}
	SvarType_Enum type = typeOf(stored);
	if (type != SVAR_TYPE_INT && type != SVAR_TYPE_REAL) {
		__RSBLSB_LOG_WARNING("SVAR: Unable to set variable: %s to int. It already exists as type: %s", name, getSvarTypeName(type));
		return SVAR_SET_WRONG_TYPE;
	}
	if (lockedFor(stored, flags)) {
		return SVAR_SET_LOCKED;
	}
	std::memcpy(slot, &value, sizeof(value));
	if (type != SVAR_TYPE_INT) {
		// RECON: ORs the int type in, which leaves a Real a Real (holding the
		// int's bits).
		keys[index].flags |= static_cast<unsigned int>(SVAR_TYPE_INT) << 16;
	}
	return SVAR_SET_CHANGED;
}

int Svars::setReal(const char* name, float value, unsigned int flags)
{
	unsigned int stored;
	int index;
	void* slot = findForSet(name, stored, index);
	if (slot == nullptr) {
		slot = insertNewVal(name, flags, SVAR_TYPE_REAL, nullptr, nullptr);
		if (slot == nullptr) {
			return SVAR_SET_FAILED;
		}
		std::memcpy(slot, &value, sizeof(value));
		return SVAR_SET_CREATED;
	}
	SvarType_Enum type = typeOf(stored);
	if (type != SVAR_TYPE_INT && type != SVAR_TYPE_REAL) {
		__RSBLSB_LOG_WARNING("SVAR: Unable to set variable: %s to Real. It already exists as type: %s", name, getSvarTypeName(type));
		return SVAR_SET_WRONG_TYPE;
	}
	if (lockedFor(stored, flags)) {
		return SVAR_SET_LOCKED;
	}
	std::memcpy(slot, &value, sizeof(value));
	if (type != SVAR_TYPE_REAL) {
		keys[index].flags |= static_cast<unsigned int>(SVAR_TYPE_REAL) << 16; // an int becomes a Real
	}
	return SVAR_SET_CHANGED;
}

namespace {
// The exact-type setters' pattern (bool, vectors, colour).
template <typename T>
int setExact(Svars& svars, void* slot, unsigned int stored, SvarType_Enum type, const char* name, const T& value,
	unsigned int flags, const char* wrongType)
{
	if (typeOf(stored) != type) {
		__RSBLSB_LOG_WARNING(wrongType, name, getSvarTypeName(typeOf(stored)));
		return SVAR_SET_WRONG_TYPE;
	}
	if (lockedFor(stored, flags)) {
		return SVAR_SET_LOCKED;
	}
	std::memcpy(slot, &value, sizeof(value));
	return SVAR_SET_CHANGED;
}
} // namespace

#define SVARS_SET_EXACT(Method, T, TYPE, STORE, WRONG)                                    \
	int Svars::Method(const char* name, T value, unsigned int flags)                       \
	{                                                                                      \
		unsigned int stored;                                                               \
		int index;                                                                         \
		void* slot = findForSet(name, stored, index);                                      \
		STORE                                                                              \
		if (slot == nullptr) {                                                             \
			slot = insertNewVal(name, flags, TYPE, nullptr, nullptr);                      \
			if (slot == nullptr) {                                                         \
				return SVAR_SET_FAILED;                                                    \
			}                                                                              \
			std::memcpy(slot, &raw, sizeof(raw));                                          \
			return SVAR_SET_CREATED;                                                       \
		}                                                                                  \
		return setExact(*this, slot, stored, TYPE, name, raw, flags, WRONG);               \
	}

// RECON: a bool is stored as an int (0 / 1); setBool's warning says "int".
SVARS_SET_EXACT(setBool, bool, SVAR_TYPE_BOOL, unsigned int raw = value ? 1u : 0u;,
	"SVAR: Unable to set variable: %s to int. It already exists as type: %s")
SVARS_SET_EXACT(setVec2, Vec2, SVAR_TYPE_VEC2, Vec2 raw = value;,
	"SVAR: Unable to set variable: %s to Vec2. It already exists as type: %s")
SVARS_SET_EXACT(setColour, Colour, SVAR_TYPE_COLOUR, Colour raw = value;,
	"SVAR: Unable to set variable: %s to Colour. It already exists as type: %s")
SVARS_SET_EXACT(setVec3, Vec3, SVAR_TYPE_VEC3, Vec3 raw = value;,
	"SVAR: Unable to set variable: %s to Vec3. It already exists as type: %s")
SVARS_SET_EXACT(setVec4, Vec4, SVAR_TYPE_VEC4, Vec4 raw = value;,
	"SVAR: Unable to set variable: %s to Vec4. It already exists as type: %s")
#undef SVARS_SET_EXACT

int Svars::setString(const char* name, const char* value, unsigned int flags)
{
	unsigned int stored;
	int index;
	void* slot = findForSet(name, stored, index);
	if (slot == nullptr) {
		slot = insertNewVal(name, flags, SVAR_TYPE_STRING, nullptr, nullptr);
		if (slot == nullptr) {
			return SVAR_SET_FAILED;
		}
		setStringValue(slot, copyText(value), static_cast<int>(std::strlen(value)));
		return SVAR_SET_CREATED;
	}
	if (typeOf(stored) != SVAR_TYPE_STRING) {
		__RSBLSB_LOG_WARNING("SVAR: Unable to set variable: %s to String. It already exists as type: %s", name,
			getSvarTypeName(typeOf(stored)));
		return SVAR_SET_WRONG_TYPE;
	}
	if (lockedFor(stored, flags)) {
		return SVAR_SET_LOCKED;
	}
	int length = static_cast<int>(std::strlen(value));
	char* text = stringText(slot);
	if (length < stringCapacity(slot)) {
		std::memcpy(text, value, length);
		text[length] = '\0';
	} else {
		std::free(text);
		setStringValue(slot, copyText(value), length);
	}
	return SVAR_SET_CHANGED;
}

// -- the engine's default svars ---------------------------------------------
// RECON: setDefaultStateVars sits before setInt in the binary (0x04b3fa90),
// loadBakedSystemVars after setVec2 (0x04b408c0): one translation unit.

namespace {
// Whether the svar is a positive power of two (read once, then twice).
bool isPowerOfTwo(const Svars* svars, const char* name)
{
	if (svars->getInt(name) < 1) {
		return false;
	}
	int value = svars->getInt(name);
	int less = svars->getInt(name) - 1;
	return (value & less) == 0;
}
} // namespace

void setDefaultStateVars()
{
	Svars* svars = shared::getSvars();
	svars->setInt("con_debug_console", 0x60, 0);
	svars->setInt("in_repeat_delay_frame", 10, 0);
	svars->setInt("in_repeat_delay_frame_initial", 20, 0);
	svars->setInt("con_num_lines", 25, 0x40);
	svars->setReal("con_line_spacing", 15.0f, 0x40);
	svars->setReal("con_font_scale", 1.0f, 0x40);
	svars->setReal("con_cursor_flash_rate", 0.2f, 0x40);
	svars->setBool("con_log_vset", true, 0x40);
	svars->setBool("con_log_vget", true, 0x40);
	svars->setReal("in_key_repeat_rate", 0.25f, 0x40);
	svars->setReal("in_key_initial_repeat_time", 0.5f, 0x40);
	svars->setInt("in_mwheel_up_button_id", 4, 0x40);
	svars->setInt("in_mwheel_down_button_id", 5, 0x40);
	svars->setBool("net_use_network", false, 0x44);
	svars->setInt("net_port", 22653, 0x48);
	svars->setInt("net_port_search_range", 16, 0x40);
	svars->setInt("net_ip", 0, 0x48);
	svars->setString("net_socks_server_ip_str", "192.168.0.1", 0x40);
	IPAddress socksServer = String("192.168.0.1").getAsIPAddress();
	int socksServerValue;
	std::memcpy(&socksServerValue, &socksServer, sizeof(socksServerValue));
	svars->setInt("net_socks_server_ip", socksServerValue, 0x40);
	svars->setInt("net_socks_port", 1080, 0x48);
	svars->setBool("net_use_socks", false, 0x48);
	svars->setInt("net_socks_buffer_size", 0x1000, 0x48);
	svars->setBool("net_socks_use_authentication", false, 0x48);
	svars->setString("net_socks_username", "username", 0x48);
	svars->setString("net_socks_password", "password", 0x48);
	svars->setInt("net_max_message_size", 0x8000, 0x40);
	svars->setInt("net_max_download_frames", 16, 0x40);
	svars->setInt("net_udp_packet_size", 0x10000, 0x40);
	svars->setInt("net_udp_packet_send_buffer_size", 4, 0x40);
	svars->setInt("net_udp_packet_recv_buffer_size", 8, 0x40);
	svars->setBool("net_udp_force_specified_size", false, 0x40);
	svars->setBool("net_udp_enable_checksum", false, 0x40);
	svars->setBool("net_dbl_buff_recv_packets", false, 0x40);
	svars->setInt("r_windowwidth", 800, 0x40);
	svars->setInt("r_windowheight", 600, 0x40);
	svars->setInt("r_screenwidth", 800, 0x40);
	svars->setInt("r_screenheight", 600, 0x40);
	svars->setVec2("r_screen_window_delta", Vec2{0, 0}, 0x44);
	svars->setInt("r_letterbox_offset_x", 0, 0x44);
	svars->setInt("r_letterbox_offset_y", 0, 0x44);
	svars->setBool("r_lock_ratio", true, 0x48);
	svars->setInt("r_lock_ratio_h", 16, 0x48);
	svars->setInt("r_lock_ratio_v", 9, 0x48);
	svars->setBool("r_use_mrt", true, 0x40);
	svars->setBool("r_use_font_sub_pixel_aa", true, 0x48);
	svars->setInt("r_sub_pixel_aa_type", 0, 0x48);
	svars->setBool("r_video_restart", false, 0x44);
	svars->setBool("r_take_screenshot", false, 0x40);
	svars->setBool("r_debug_mark_render_nodes", true, 0x42);
	svars->setBool("r_debug_print_render_insts", true, 0x42);
	svars->setString("r_debug_render_instruction_file", "RenderInstructions.txt", 0x42);
	svars->setBool("r_thread_renderer", true, 0x48);
	svars->setBool("r_no_vsync", false, 0x44);
	svars->setInt("sv_fps", 60, 8);
	svars->setInt("sv_port", 18765, 0x40);
	svars->setInt("sv_msg_pump_rate", 60, 0x44);
	svars->setBool("sys_print_frame_number_from_log", false, 0x40);
	svars->setBool("sys_dump_events", false, 0x40);
	svars->setBool("sys_write_to_console", false, 0x40);
	svars->setBool("sys_write_to_log", false, 0x40);
	svars->setBool("sys_allow_multi_binds", true, 0x40);
	svars->setBool("sys_warn_on_multi_bind", true, 0x40);
	svars->setBool("sys_cheats_enabled", false, 0x44);
	svars->setBool("sys_debug_enabled", false, 0x44);
	svars->setBool("sys_thread_renderer", true, 0x48);
	// The baked list (forced) then overrides most of the above.
	loadBakedSystemVars();
	if (svars->getBool("sys_ignore_variable_constraints")) {
		return;
	}
	if (svars->getInt("sv_fps") < 1) {
		svars->setInt("sv_fps", 60, 0);
	}
	if (!isPowerOfTwo(svars, "net_max_message_size")) {
		__RSBLSB_LOG_ERROR("SVAR: Unable to set net_max_message_size to: %d, must be a power of 2.  using default: 32768",
			svars->getInt("net_max_message_size"));
		svars->setInt("net_max_message_size", 0x8000, 0);
	}
	if (svars->getInt("net_max_message_size") > 0x20000) {
		__RSBLSB_LOG_ERROR("SVAR: net_max_message size is too big: %d.  Must be smaller than: %d",
			svars->getInt("net_max_message_size"), 0x20000);
		svars->setInt("net_max_message_size", 0x8000, 0);
	}
	if (!isPowerOfTwo(svars, "net_max_download_frames")) {
		// RECON: the message names 32768, the default set is 16.
		__RSBLSB_LOG_ERROR(
			"SVAR: Unable to set net_max_download_frames to: %d, must be a power of 2.  using default: 32768",
			svars->getInt("net_max_download_frames"));
		svars->setInt("net_max_download_frames", 16, 0);
	}
	// (the binary reads each pair left to right)
	int messageSize = svars->getInt("net_max_message_size");
	int downloadFrames = svars->getInt("net_max_download_frames");
	if (messageSize <= downloadFrames) {
		messageSize = svars->getInt("net_max_message_size");
		downloadFrames = svars->getInt("net_max_download_frames");
		__RSBLSB_LOG_ERROR("SVAR: net_max_message_size must be a multiple of net_max_download_frames.  %d < %d",
			messageSize, downloadFrames);
		svars->setInt("net_max_message_size", 0x8000, 0);
		svars->setInt("net_max_download_frames", 16, 0);
	}
}

// The baked system vars, all forced (0x40). RECON: generated from a vars
// file by a text replace of "set" with "svars->set" that also hit three
// names: "con_log_vsvars->set" (con_log_vset) and
// "r_letterbox_offsvars->set_x" / "_y" (r_letterbox_offset_x / _y) are
// the binary's strings.
void loadBakedSystemVars()
{
	Svars* svars = shared::getSvars();
	svars->setBool("sys_enable_debug", false, 0x40);
	svars->setBool("sys_enable_cheats", false, 0x40);
	svars->setInt("con_num_lines", 50, 0x40);
	svars->setReal("con_line_spacing", 15.0f, 0x40);
	svars->setReal("con_font_scale", 1.0f, 0x40);
	svars->setReal("con_cursor_flash_rate", 0.333f, 0x40);
	svars->setBool("con_log_vsvars->set", true, 0x40);
	svars->setBool("con_log_vget", true, 0x40);
	svars->setBool("font_cache_enabled", false, 0x40);
	svars->setInt("font_cache_num_faces", 4, 0x40);
	svars->setInt("font_cache_num_sizes", 32, 0x40);
	svars->setInt("font_cache_size", 0x2000000, 0x40);
	svars->setReal("in_key_repeat_rate", 0.025f, 0x40);
	svars->setReal("in_key_initial_repeat_time", 0.55f, 0x40);
	svars->setInt("in_mwheel_up_button_id", 4, 0x40);
	svars->setInt("in_mwheel_down_button_id", 5, 0x40);
	svars->setBool("in_mwheel_ignore_down_event", false, 0x40);
	svars->setBool("in_mwheel_ignore_up_event", true, 0x40);
	svars->setBool("net_use_network", false, 0x40);
	svars->setInt("net_port", 22653, 0x40);
	svars->setInt("net_port_search_range", 32, 0x40);
	svars->setInt("net_ip_index", 0, 0x40);
	svars->setString("net_ip_str", "192.168.0.1", 0x40);
	svars->setBool("net_use_socks", false, 0x40);
	svars->setString("net_socks_server_ip_str", "192.168.0.1", 0x40);
	svars->setInt("net_socks_port", 1024, 0x40);
	svars->setBool("net_use_socks", false, 0x40);
	svars->setInt("net_socks_buffer_size", 0x1000, 0x40);
	svars->setBool("net_socks_use_authentication", false, 0x40);
	svars->setString("net_socks_username", "username", 0x40);
	svars->setString("net_socks_password", "password", 0x40);
	svars->setInt("net_max_message_size", 0x8000, 0x40);
	svars->setInt("net_max_download_frames", 16, 0x40);
	svars->setInt("net_udp_packet_size", 0x10000, 0x40);
	svars->setInt("net_udp_packet_send_buffer_size", 4, 0x40);
	svars->setInt("net_udp_packet_recv_buffer_size", 8, 0x40);
	svars->setBool("net_udp_force_specified_size", false, 0x40);
	svars->setBool("net_udp_enable_checksum", false, 0x40);
	svars->setBool("net_dbl_buff_recv_packets", false, 0x40);
	svars->setInt("net_http_max_post_size", 0x10000, 0x40);
	svars->setInt("net_http_timeout_time", 5, 0x40);
	svars->setInt("net_http_receive_buffer_size", 0x100000, 0x40);
	svars->setInt("r_windowwidth", 1920, 0x40);
	svars->setInt("r_windowheight", 1080, 0x40);
	svars->setInt("r_screenwidth", 1920, 0x40);
	svars->setInt("r_screenheight", 1080, 0x40);
	svars->setInt("r_letterbox_offsvars->set_x", 0, 0x40);
	svars->setInt("r_letterbox_offsvars->set_y", 0, 0x40);
	svars->setBool("r_lock_ratio", false, 0x40);
	svars->setInt("r_lock_ratio_h", 16, 0x40);
	svars->setInt("r_lock_ratio_v", 9, 0x40);
	svars->setBool("r_use_mrt", true, 0x40);
	svars->setBool("r_use_font_sub_pixel_aa", false, 0x40);
	svars->setBool("r_debug_mark_render_nodes", false, 0x40);
	svars->setBool("r_debug_print_render_insts", false, 0x40);
	svars->setString("r_debug_render_instruction_file", "RenderInstructions.txt", 0x40);
	svars->setInt("sv_fps", 60, 0x40);
	svars->setInt("sv_msg_pump_rate", 30, 0x40);
	svars->setInt("sv_port", 18765, 0x40);
	svars->setBool("sys_write_to_console", true, 0x40);
	svars->setBool("sys_dump_events", false, 0x40);
	svars->setBool("sys_print_frame_number_from_log", true, 0x40);
	svars->setBool("sys_ignore_variable_constraints", false, 0x40);
	svars->setBool("sys_timedemo", false, 0x40);
	svars->setBool("sys_allow_multi_binds", true, 0x40);
	svars->setBool("sys_warn_on_multi_binds", true, 0x40);
	svars->setBool("sys_auto_reload_resources", false, 0x40);
	svars->setBool("sys_thread_renderer", false, 0x40);
}

} // namespace rsblsb
