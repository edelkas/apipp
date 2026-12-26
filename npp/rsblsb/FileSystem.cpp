#include "File.h"

#include "Log.h"

#include <cstdio>
#include <initializer_list>
#include <sys/stat.h>

namespace rsblsb {
namespace {
const char* const FILEACCESS_TEXT[] = {"rb", "wb", "ab"}; // _ZN6rsblsbL15FILEACCESS_TEXTE

FILE* fileOf(const File& file)
{
	return static_cast<FILE*>(file.handle);
}
} // namespace

FileSystem::FileSystem() : directorySlash("/") {}

FileSystem::~FileSystem() = default;

bool FileSystem::openRawFile(File& file, const String& path, FileAccess_Enum access) const
{
	if (file.handle != nullptr) {
		file.close();
		file.handle = nullptr;
	}
	file.filename = path;
	file.fullPath = path;
	file.access = access;
	file.fileSystem = const_cast<FileSystem*>(this);
	if (access == FILE_ACCESS_WRITE) {
		createDirectoriesInRawPath(path);
	}
#if NPP_2026
	FILE* f = openFileStream(path, FILEACCESS_TEXT[access]);
#else
	FILE* f = std::fopen(path.c_str(), FILEACCESS_TEXT[access]);
#endif
	file.handle = f;
	if (f != nullptr) {
		int fd = fileno(f);
		if (fd >= 0) {
			struct stat info;
			fstat(fd, &info);
			file.lastModifiedTime = info.st_mtime;
			file.lastAccessTime = info.st_atime;
		}
	}
	if (access == FILE_ACCESS_WRITE || file.handle == nullptr) {
		file.length = 0;
	}
	else {
		std::fseek(fileOf(file), 0, SEEK_END);
		file.length = static_cast<unsigned int>(std::ftell(fileOf(file)));
		std::fseek(fileOf(file), 0, SEEK_SET);
	}
	return file.handle != nullptr;
}

void FileSystem::setupFile(File& file, const String& path, FileAccess_Enum access) const
{
	file.filename = path;
	file.fullPath = path;
	file.access = access;
	file.fileSystem = const_cast<FileSystem*>(this);
	if (access == FILE_ACCESS_WRITE) {
		createDirectoriesInRawPath(path);
	}
}

void FileSystem::closeFile(File& file) const
{
	if (file.handle != nullptr) {
		std::fclose(fileOf(file));
	}
	file.handle = nullptr;
	file.freeBuffer();
}

unsigned int FileSystem::writeFile(File& file, const void* data, unsigned int size) const
{
	return static_cast<unsigned int>(std::fwrite(data, size, 1, fileOf(file)));
}

unsigned int FileSystem::readFile(File& file, void* out, unsigned int size) const
{
	return static_cast<unsigned int>(std::fread(out, size, 1, fileOf(file)));
}

int FileSystem::seekFile(File& file, unsigned int offset, unsigned int origin) const
{
	return std::fseek(fileOf(file), static_cast<long>(offset), static_cast<int>(origin));
}

void FileSystem::rewindFile(File& file) const
{
	std::rewind(fileOf(file));
}

unsigned int FileSystem::getFilePos(File& file) const
{
	return static_cast<unsigned int>(std::ftell(fileOf(file)));
}

int FileSystem::fvsprintf(File& file, const char* format, va_list args) const
{
	return std::vfprintf(fileOf(file), format, args);
}

int FileSystem::getFileError(File& file) const
{
	return std::ferror(fileOf(file));
}

bool FileSystem::isFileOpen(const File& file) const
{
	return file.handle != nullptr;
}

int FileSystem::flushFile(File& file) const
{
	return std::fflush(fileOf(file));
}

int FileSystem::removeFile(File& file) const
{
	if (file.isOpen()) {
		file.close();
	}
	return std::remove(file.fullPath.c_str());
}

int FileSystem::renameFile(File& file, const String& name) const
{
	if (file.isOpen()) {
		file.close();
	}
	// A bare name stays in the file's folder.
	String target(name);
	if (!target.contains(directorySlash)) {
		target.prepend(file.filename.getSubString(0, file.filename.findLast(directorySlash) + directorySlash.getLength()));
	}
	String source(file.filename);
	if (std::rename(source.c_str(), target.c_str()) != 0) {
		__RSBLSB_LOG_WARNING("Failed to rename file %s to %s", source.c_str(), target.c_str());
		return -1;
	}
	setupFile(file, target, file.access);
	return 0;
}

void** FileSystem::getFileHandlePtr(File& file) const { return &file.platformHandle; }
void** FileSystem::getFileHandle(File& file) const { return &file.platformHandle; }
void* const* FileSystem::getFileHandle(const File& file) const { return &file.platformHandle; }

void FileSystem::setFileLength(File& file, unsigned int length) const
{
	file.length = length;
}

void FileSystem::fixPathString(String& path, char with) const
{
	// RECON: the char goes in sign-extended (a code point past 0x7f
	// becomes 0xffffffxx, as in the binary).
	const unsigned int replacement = static_cast<unsigned int>(static_cast<int>(with));
	for (char c : {'<', '>', ':', '"', '/', '\\', '|', '?', '*'}) {
		path.replaceAll(static_cast<unsigned int>(c), replacement);
	}
}

bool FileSystem::isInitialized() const { return initialized; }

void FileSystem::setGamePath(const String& path)
{
	calculateRootDirectory();
	gamePathAsGiven = path;
	addTrailingSlashToPath(gamePathAsGiven);
	gamePath = getFullPathFromRootToDirectory(path);
	gamePathSet = true;
}

void FileSystem::addTrailingSlashToPath(String& path) const
{
	// RECON: compares all but the slash's length of characters at the end
	// with the slash (getSubString(0, -n)), so it nearly always appends.
	// combinePaths compares the end properly.
	if (path.getSubString(0, -directorySlash.getLength()) != directorySlash) {
		path.append(directorySlash);
	}
}

void FileSystem::setRawGamePath(const String& path)
{
	calculateRootDirectory();
	gamePath = path;
	gamePathSet = true;
}

const String& FileSystem::getGamePath() const { return gamePath; }
const String& FileSystem::getRootPath() const { return rootPath; }
const String& FileSystem::getDirectorySlash() const { return directorySlash; }
bool FileSystem::isGamePathSet() const { return gamePathSet; }

void FileSystem::fixDirectorySlashes(String& path) const
{
	path.replaceAll("/", directorySlash);
}

String FileSystem::getFullPath(const String& path) const
{
	String fixed(path);
	fixed.replaceAll("/", directorySlash);
	return combinePaths(gamePath, fixed);
}

String FileSystem::getFullPathFromRoot(const String& path) const
{
	String fixed(path);
	fixed.replaceAll("/", directorySlash);
	return combinePaths(rootPath, fixed);
}

String FileSystem::getFullPathFromProfile(const String& path) const
{
	String fixed(path);
	fixed.replaceAll("/", directorySlash);
	return combinePaths(profilePath, fixed);
}

String FileSystem::getFullPathToDirectory(const String& path) const
{
	String fixed(path);
	fixed.replaceAll("/", directorySlash);
	String full = combinePaths(gamePath, fixed);
	addTrailingSlashToPath(full);
	return full;
}

String FileSystem::getFullPathFromRootToDirectory(const String& path) const
{
	String fixed(path);
	fixed.replaceAll("/", directorySlash);
	String full = combinePaths(rootPath, fixed);
	addTrailingSlashToPath(full);
	return full;
}

#if NPP_2026
FILE* FileSystem::openFileStream(const String& path, const char* mode) const
{
	return std::fopen(path.c_str(), mode);
}

FILE* FileSystem::reopenFileStream(const String& path, const char* mode, FILE* stream) const
{
	return std::freopen(path.c_str(), mode, stream);
}
#endif

#if NPP_2026
bool FileSystem::fileExists(const String& path) const
{
	return rawFileExists(getFullPath(path));
}

bool FileSystem::rawFileExists(const String& path) const
{
	File file;
	openRawFile(file, path, FILE_ACCESS_READ);
	return file.handle != nullptr;
}

void FileSystem::copyFile(const String& from, const String& to, bool overwrite, bool verbose) const
{
	copyRawFile(getFullPath(from), getFullPath(to), overwrite, verbose);
}

// The whole file is read, then written. The messages go to the log as
// formats, so their '%' are taken out first.
void FileSystem::copyRawFile(const String& from, const String& to, bool overwrite, bool verbose) const
{
	if (!overwrite && rawFileExists(to)) {
		if (verbose) {
			String message("Skip copying '");
			message.append(from);
			message.append("' to '");
			message.append(to);
			message.appendFormat("': File already exists.");
			message.replaceAll("%", "");
			__RSBLSB_LOG_NORMAL(message.c_str());
		}
		return;
	}
	File source;
	File target;
	openRawFile(source, from, FILE_ACCESS_READ);
	source.readEntireFileIntoBuffer();
	const unsigned int size = source.length;
	if (verbose) {
		String message("Copying '");
		message.append(from);
		message.append("' to '");
		message.append(to);
		message.appendFormat("'. (Size: %d bytes)", size);
		message.replaceAll("%", "");
		__RSBLSB_LOG_NORMAL(message.c_str());
	}
	openRawFile(target, to, FILE_ACCESS_WRITE);
	target.write(source.buffer, size);
	source.close();
	target.close();
}

void FileSystem::copyDirectory(const String& from, const String& to, bool recursive, bool overwrite, bool verbose)
{
	copyRawDirectory(getFullPath(from), getFullPath(to), recursive, overwrite, verbose);
}

// Each file, then (recursive) each folder. RECON: as found, an entry's
// place under `to` is the parent of its first from.getLength() characters
// (a bare name shorter than `from` is kept whole), and the folders are
// appended to the same list, so the folder pass walks the files again.
void FileSystem::copyRawDirectory(const String& from, const String& to, bool recursive, bool overwrite, bool verbose)
{
	List<String> entries;
	getFilesInRawDirectory(from, entries, "*.*");
	for (int i = 0; i < entries.getLength(); i++) {
		const String source = combinePaths(from, entries[i]);
		const String target = combinePaths(to, getParentDirectory(entries[i].getSubString(0, from.getLength())));
		copyRawFile(source, target, overwrite, verbose);
	}
	if (!recursive) {
		return;
	}
	getSubDirectoriesInRawDirectory(from, entries);
	for (int i = 0; i < entries.getLength(); i++) {
		const String source = combinePaths(from, entries[i]);
		const String target = combinePaths(to, getParentDirectory(entries[i].getSubString(0, from.getLength())));
		copyRawDirectory(source, target, recursive, overwrite, verbose);
	}
}
#endif

String FileSystem::getFullRawPathToFile(const String& path) const
{
	String name = path.getSubString(path.findLast(directorySlash) + directorySlash.getLength());
	return path.getSubString(0, path.getLength() - name.getLength());
}

String FileSystem::combinePaths(const String& first, const String& second) const
{
	String rest(second);
	String result(first);
	// Each "../" takes the last folder off `first`.
	while (rest.startsWith("../")) {
		int at = result.findPrev(directorySlash, result.getLength() - 1 - directorySlash.getLength());
		if (at != -1) {
			result.subString(0, at);
		}
		rest.subString(3);
	}
	int start = 0;
	while (start < rest.getLength() && !rest.isCharAlphaNumericAt(start)) {
		start++;
	}
	if (result.getSubString(-directorySlash.getLength()) != directorySlash) {
		result.append(directorySlash);
	}
	result.append(rest.getSubString(start));
	return result;
}

String FileSystem::getFilenameWithExtension(const String& path) const
{
	return path.getSubString(path.findLast(directorySlash) + directorySlash.getLength());
}

String FileSystem::getFilename(const String& path) const
{
	int dot = path.findLast(".");
	int start = path.findLast(directorySlash) + directorySlash.getLength();
	if (dot == -1) {
		return path.getSubString(start);
	}
	return path.getSubString(start, dot);
}

String FileSystem::getParentDirectory(const String& path) const
{
	int end = path.getLength();
	if (path.endsWith(directorySlash)) {
		end = end - 1 - directorySlash.getLength();
	}
	int at = path.findPrev(directorySlash, end);
	if (at == -1) {
		return String(path);
	}
	return path.getSubString(0, at);
}

String FileSystem::getExtension(const String& path) const
{
	int dot = path.findLast('.');
	if (dot == -1) {
		return String(path); // RECON: the whole path when there is none
	}
	return path.getSubString(dot + 1);
}

void FileSystem::openFile(File& file, const String& path, FileAccess_Enum access) const
{
	openRawFile(file, getFullPath(path), access);
}

void FileSystem::openFileFromRoot(File& file, String path, FileAccess_Enum access) const
{
	openRawFile(file, getFullPathFromRoot(path), access);
}

void FileSystem::openFileFromProfile(File& file, String path, FileAccess_Enum access) const
{
	openRawFile(file, getFullPathFromProfile(path), access);
}

bool FileSystem::openFileRawPath(File& file, const String& path, FileAccess_Enum access) const
{
	return openRawFile(file, path, access);
}

void FileSystem::getFilesInDirectory(const String& path, List<String>& files, const char* extension)
{
	getFilesInRawDirectory(combinePaths(gamePath, path), files, extension);
}

void FileSystem::getFilesInProfileDirectory(const String& path, List<String>& files, const char* extension)
{
	getFilesInRawDirectory(combinePaths(profilePath, path), files, extension);
}
} // namespace rsblsb
