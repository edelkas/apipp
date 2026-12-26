#pragma once

#include <cstdio>

#include "SharedApi.h"

#include "List.h"
#include "String.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <ctime>

// The file times are time_t: 8 bytes in libnpp.so (LP64), 4 bytes in the x86
// Windows modules, which are built with 32-bit time_t (_USE_32BIT_TIME_T:
// N++.exe imports _time32, _stat32 and _fstat32; its openRawFile, 0x0041f510,
// stores the two times at File+0xa0 and +0xa4, and getFileLastModifiedTime,
// 0x00412a90, returns in eax alone). CMakeLists.txt defines it for the x86
// game build; File crosses the module boundary (the renderer's shader files).

namespace rsblsb {
// The developer's file layer (gamelib/System/FileSystem.cc, statically in
// libnpp.so): File is an open file and its buffer; FileSystem does the I/O
// (stdio) and the path rules. The platform derives from FileSystem
// (FileSystem_Linux in libCommonPlatform.so) to find the folders and walk
// directories. Layouts from the constructors and accessors
// (0x04aec010..0x04aecbb0, 0x04b31980..0x04b32b80). RECON: member names.

// The fopen modes of FILEACCESS_TEXT: "rb", "wb", "ab".
enum FileAccess_Enum {
	FILE_ACCESS_READ = 0,
	FILE_ACCESS_WRITE = 1,
	FILE_ACCESS_APPEND = 2,
};

class FileSystem;

class File {
public:
	File(); // 0x04aec0a0
	// Opens `path` under the game folder (FileSystem::openFile). 0x04aec010
	File(const String& path, FileAccess_Enum access, FileSystem* fileSystem);
	~File(); // 0x04aec220

	bool isOpen() const;   // 0x04aec0f0 (asks the file system)
	bool canWrite() const; // 0x04aec110
	bool canRead() const;  // 0x04aec120
	unsigned int getLength() const;              // 0x04aec130 bytes
	char* getBuffer() const;                     // 0x04aec140
	const String& getFilename() const;           // 0x04aec150 the path as opened
	const String& getFullPath() const;           // 0x04aec160
	time_t getLastModifiedTime() const;          // 0x04aec200
	time_t getLastAccessTime() const;            // 0x04aec210
	// Closes the file and frees the buffer. 0x04aec2b0
	void close();
	void freeBuffer(); // 0x04aec300

	// The I/O, through the file system. They warn and return 0 when the file
	// is closed or open the other way. RECON: return types (what the file
	// system returns: fwrite's and fread's counts of whole blocks, ...).
	unsigned int write(const void* data, unsigned int size);      // 0x04aec330
	unsigned int writeFlush(const void* data, unsigned int size); // 0x04aec3d0
	int flush();                                                  // 0x04aec540
	unsigned int read(void* out, unsigned int size);              // 0x04aec5a0
	int seek(unsigned int offset, unsigned int origin);           // 0x04aec640
	void rewind();                                                // 0x04aec6b0
	unsigned int getPos();                                        // 0x04aec710
	int fprintf(const char* format, ...);                         // 0x04aec770
	// RECON: -1 when the file is open, else asks the file system (a binary
	// bug: the test is inverted). 0x04aec870
	int getError();

	// The whole file, terminated, into `out` (getLength() + 1 bytes).
	// 0x04aec9c0
	void readEntireFileIntoBuffer(char* out);
	// The same into the file's own buffer (freed with it); null when the
	// file is closed. 0x04aec8b0
	char* readEntireFileIntoBuffer();

	// Reading in chunks through the buffer: readChunkIntoBuffer reads the
	// first `chunkSize` bytes; getChunk hands out the next piece, and
	// readNextChunk moves the unread rest to the front and refills.
	char* readChunkIntoBuffer(unsigned int chunkSize); // 0x04aeca90
	char* readNextChunk();                             // 0x04aecbb0
	char* getChunk();                                  // 0x04aec170 RECON: hands out everything left
	char* getChunk(unsigned int size);                 // 0x04aec1b0
	bool hasFinishedReadingChunks() const;             // 0x04aec1f0

	// Offsets: x86-64 (x86).
	FileSystem* fileSystem;         // +0x00
	void* handle;                   // +0x08 (+0x04) the FILE*
	void* platformHandle;           // +0x10 (+0x08) RECON: only its address is handed out
	String filename;                // +0x18 (+0x0c)
	String fullPath;                // +0x58 (+0x4c)
	FileAccess_Enum access;         // +0x98 (+0x8c)
	unsigned int length;            // +0x9c (+0x90)
	char* buffer;                   // +0xa0 (+0x94) new[]
	unsigned int chunkSize;         // +0xa8 (+0x98)
	unsigned int chunkPos;          // +0xac (+0x9c)
	time_t lastModifiedTime;        // +0xb0 (+0xa0) seconds (fstat)
	time_t lastAccessTime;          // +0xb8 (+0xa4)

private:
	bool checkOpen(const char* action) const;
};
NPP_LAYOUT_ASSERT_X86(sizeof(File) == 0xa8 && offsetof(File, lastModifiedTime) == 0xa0, "File x86 layout");

class FileSystem {
public:
	FileSystem();          // 0x04b31eb0
	virtual ~FileSystem(); // 0x04b31ff0 (deleting: 0x04b31f90)

	// The platform's part (pure here; FileSystem_Linux's names). RECON:
	// return types.
	virtual void init(const String& path) = 0;                                                       // +0x10
	virtual void shutdown() = 0;                                                                     // +0x18
	virtual void getFilesInRawDirectory(const String& path, List<String>& files, const char* extension) = 0; // +0x20
	virtual void getSubDirectoriesInDirectory(const String& path, List<String>& directories) = 0;    // +0x28
#if NPP_2026
	// 2026: the folders in a path as given (getSubDirectoriesInDirectory
	// combines with the game folder and calls it). N++.exe slot 5.
	virtual void getSubDirectoriesInRawDirectory(const String& path, List<String>& directories) = 0;
#endif
	// Fills rootPath (and profilePath). +0x30
	virtual void calculateRootDirectory() = 0;
	virtual time_t getFileLastModifiedTime(const String& path) = 0;                                  // +0x38
	virtual void createDirectoriesInRawPath(const String& path) const = 0;                           // +0x40

	// `path` (with '/' slashes) under the game, root or profile folder.
	virtual String getFullPath(const String& path) const;                    // +0x48 0x04b32250
	virtual String getFullPathFromRoot(const String& path) const;            // +0x50 0x04b32490
	virtual String getFullPathFromProfile(const String& path) const;         // +0x58 0x04b32510
	// The same, as a directory (ending in the slash).
	virtual String getFullPathToDirectory(const String& path) const;         // +0x60 0x04b32590
	virtual String getFullPathFromRootToDirectory(const String& path) const; // +0x68 0x04b32680
	// The folder part of a path (up to and with its last slash).
	virtual String getFullRawPathToFile(const String& path) const;           // +0x70 0x04b32770
#if NPP_2026
	// 2026: fopen / freopen, overridable (FileSystem_Windows opens UTF-8
	// paths). openRawFile and Engine::init's log go through them. N++.exe
	// slots 15-16 (0x0041ec10, 0x0041ec30). RECON: names.
	virtual FILE* openFileStream(const String& path, const char* mode) const;
	virtual FILE* reopenFileStream(const String& path, const char* mode, FILE* stream) const;
#endif

	// stdio on the file's FILE*.
	virtual void closeFile(File& file) const;                                          // +0x78 0x04b31b00
	virtual unsigned int writeFile(File& file, const void* data, unsigned int size) const; // +0x80 0x04b31b30
	virtual unsigned int readFile(File& file, void* out, unsigned int size) const;     // +0x88 0x04b31b50
	virtual int seekFile(File& file, unsigned int offset, unsigned int origin) const;  // +0x90 0x04b31b70
	virtual void rewindFile(File& file) const;                                         // +0x98 0x04b31b80
	virtual unsigned int getFilePos(File& file) const;                                 // +0xa0 0x04b31b90
	virtual int fvsprintf(File& file, const char* format, va_list args) const;         // +0xa8 0x04b31bb0
	virtual int getFileError(File& file) const;                                        // +0xb0 0x04b31de0
	virtual bool isFileOpen(const File& file) const;                                   // +0xb8 0x04b31df0
	virtual int flushFile(File& file) const;                                           // +0xc0 0x04b31ba0
	// Closes and deletes the file. 0x04b31bc0
	virtual int removeFile(File& file) const;                                          // +0xc8
	// Renames the file (a bare name stays in its folder): 0, or -1 with a
	// warning. 0x04b31bf0
	virtual int renameFile(File& file, const String& name) const;                      // +0xd0
	// Opens `path` as it is (a file opened for writing gets its folders
	// first); whether it opened. 0x04b31980
	virtual bool openRawFile(File& file, const String& path, FileAccess_Enum access) const; // +0xd8
#if NPP_2026
	// 2026: N++.exe slots 30-35 (0x0041ead0, 0x0041eb50, 0x0041e800,
	// 0x0041e8b0, 0x0041e430, 0x0041e4e0). No shipped module calls them
	// (N++.exe outside these six, npp.dll, RsblsbShared.dll, the
	// renderers). The plain ones take paths under the game folder
	// (getFullPath), the raw ones as given. RECON: names.
	virtual bool fileExists(const String& path) const;
	virtual bool rawFileExists(const String& path) const; // it opens for reading
	virtual void copyFile(const String& from, const String& to, bool overwrite, bool verbose) const;
	virtual void copyRawFile(const String& from, const String& to, bool overwrite, bool verbose) const;
	virtual void copyDirectory(const String& from, const String& to, bool recursive, bool overwrite, bool verbose);
	virtual void copyRawDirectory(const String& from, const String& to, bool recursive, bool overwrite, bool verbose);
#endif

	// Names the file as `path` without opening it. 0x04b31aa0
	void setupFile(File& file, const String& path, FileAccess_Enum access) const;
	void** getFileHandlePtr(File& file) const;            // 0x04b31db0
	void** getFileHandle(File& file) const;               // 0x04b31dc0
	void* const* getFileHandle(const File& file) const;   // 0x04b31dd0
	void setFileLength(File& file, unsigned int length) const; // 0x04b31e00
	// Replaces the characters a file name cannot hold with `with`.
	// 0x04b31e10
	void fixPathString(String& path, char with) const;

	bool isInitialized() const; // 0x04b32050
	// The game folder: `path` (as given, with a trailing slash) and its full
	// path from the root. 0x04b32060
	void setGamePath(const String& path);
	void addTrailingSlashToPath(String& path) const; // 0x04b32140
	void setRawGamePath(const String& path);         // 0x04b321c0
	const String& getGamePath() const;               // 0x04b321f0
	const String& getRootPath() const;               // 0x04b32200
	const String& getDirectorySlash() const;         // 0x04b32210
	bool isGamePathSet() const;                      // 0x04b32220
	void fixDirectorySlashes(String& path) const;    // 0x04b32230
	// `second` appended to the folder `first`: leading "../" climb out of
	// it, and what precedes the first letter or digit is dropped.
	// 0x04b322d0
	String combinePaths(const String& first, const String& second) const;
	String getFilenameWithExtension(const String& path) const; // 0x04b32810
	String getFilename(const String& path) const;              // 0x04b32860 without the extension
	String getParentDirectory(const String& path) const;       // 0x04b328d0
	String getExtension(const String& path) const;             // 0x04b32950 RECON: from the '.' on

	// Open under the game, root or profile folder, or as given. RECON:
	// return types (the binary drops openRawFile's result).
	void openFile(File& file, const String& path, FileAccess_Enum access) const;           // 0x04b329a0
	void openFileFromRoot(File& file, String path, FileAccess_Enum access) const;          // 0x04b32a10
	void openFileFromProfile(File& file, String path, FileAccess_Enum access) const;       // 0x04b32a80
	bool openFileRawPath(File& file, const String& path, FileAccess_Enum access) const;    // 0x04b32af0
	void getFilesInDirectory(const String& path, List<String>& files, const char* extension);        // 0x04b32b00
	void getFilesInProfileDirectory(const String& path, List<String>& files, const char* extension); // 0x04b32b80

	bool initialized = false;  // +0x08 set by the platform's init
	String rootPath;           // +0x10
	String gamePathAsGiven;    // +0x50
	String gamePath;           // +0x90
	String unknownD0;          // +0xd0 RECON: never seen set
	String directorySlash;     // +0x110 "/"
	String profilePath;        // +0x150
	bool gamePathSet = false;  // +0x190
};
// x86: the renderer's getParentDirectory (OpenGLRenderer.dll 0x100110f0)
// reads the slash at +0x108.
NPP_LAYOUT_ASSERT_X86(offsetof(FileSystem, directorySlash) == 0x108, "FileSystem x86 layout");

namespace shared {
extern RSBLSB_SHARED_API FileSystem* global_filesystem;
}
} // namespace rsblsb
