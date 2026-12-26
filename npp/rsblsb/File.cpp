#include "File.h"

#include "Log.h"

#include <cstring>

namespace rsblsb {
namespace {
const char* const kClosed = "Unable to %s file: %s. File is closed";
const char* const kNotForWriting = "Unable to write to file: %s, in function: %s";
const char* const kNotForReading = "Unable to read from file: %s, in function: %s";
} // namespace

// RECON: the binary leaves access, length and the chunk and time fields
// uninitialised here.
File::File()
	: fileSystem(nullptr), handle(nullptr), platformHandle(nullptr), access(FILE_ACCESS_READ), length(0),
	  buffer(nullptr), chunkSize(0), chunkPos(0), lastModifiedTime(0), lastAccessTime(0)
{
}

File::File(const String& path, FileAccess_Enum access, FileSystem* fileSystem)
	: fileSystem(nullptr), handle(nullptr), platformHandle(nullptr), access(access), length(0), buffer(nullptr),
	  chunkSize(0), chunkPos(0), lastModifiedTime(0), lastAccessTime(0)
{
	fileSystem->openFile(*this, path, access);
}

File::~File()
{
	close();
}

bool File::isOpen() const
{
	return fileSystem != nullptr && fileSystem->isFileOpen(*this);
}

bool File::canWrite() const { return access == FILE_ACCESS_WRITE; }
bool File::canRead() const { return access == FILE_ACCESS_READ; }
unsigned int File::getLength() const { return length; }
char* File::getBuffer() const { return buffer; }
const String& File::getFilename() const { return filename; }
const String& File::getFullPath() const { return fullPath; }
time_t File::getLastModifiedTime() const { return lastModifiedTime; }
time_t File::getLastAccessTime() const { return lastAccessTime; }

void File::close()
{
	if (isOpen()) {
		fileSystem->closeFile(*this);
	}
	freeBuffer();
}

void File::freeBuffer()
{
	delete[] buffer;
	buffer = nullptr;
	chunkSize = 0;
	chunkPos = 0;
}

// Whether the file is open; warns that it is closed otherwise.
bool File::checkOpen(const char* action) const
{
	if (isOpen()) {
		return true;
	}
	__RSBLSB_LOG_WARNING(kClosed, action, fullPath.c_str());
	return false;
}

unsigned int File::write(const void* data, unsigned int size)
{
	if (!checkOpen("write to")) {
		return 0;
	}
	if (access != FILE_ACCESS_WRITE) {
		__RSBLSB_LOG_WARNING(kNotForWriting, fullPath.c_str(), "write");
		return 0;
	}
	return fileSystem->writeFile(*this, data, size);
}

unsigned int File::writeFlush(const void* data, unsigned int size)
{
	if (!checkOpen("write to")) {
		return 0;
	}
	if (access != FILE_ACCESS_WRITE) {
		__RSBLSB_LOG_WARNING(kNotForWriting, fullPath.c_str(), "write");
		return 0;
	}
	unsigned int written = write(data, size);
	flush();
	return written;
}

int File::flush()
{
	if (!checkOpen("flush")) {
		return 0;
	}
	return fileSystem->flushFile(*this);
}

unsigned int File::read(void* out, unsigned int size)
{
	if (!checkOpen("read from")) {
		return 0;
	}
	if (access != FILE_ACCESS_READ) {
		__RSBLSB_LOG_WARNING(kNotForReading, fullPath.c_str(), "read");
		return 0;
	}
	return fileSystem->readFile(*this, out, size);
}

int File::seek(unsigned int offset, unsigned int origin)
{
	if (!checkOpen("seek")) {
		return 0;
	}
	return fileSystem->seekFile(*this, offset, origin);
}

void File::rewind()
{
	if (checkOpen("rewind")) {
		fileSystem->rewindFile(*this);
	}
}

unsigned int File::getPos()
{
	if (!checkOpen("getPos")) {
		return 0;
	}
	return fileSystem->getFilePos(*this);
}

int File::fprintf(const char* format, ...)
{
	if (!checkOpen("fprintf")) {
		return 0;
	}
	va_list args;
	va_start(args, format);
	int result = fileSystem->fvsprintf(*this, format, args);
	va_end(args);
	return result;
}

int File::getError()
{
	// RECON: inverted in the binary, and without the null check.
	if (fileSystem->isFileOpen(*this)) {
		return -1;
	}
	return fileSystem->getFileError(*this);
}

char* File::readEntireFileIntoBuffer()
{
	bool open = isOpen();
	freeBuffer();
	if (!open) {
		return nullptr;
	}
	unsigned int size = length;
	buffer = new char[size + 1];
	read(buffer, size);
	buffer[size] = 0;
	return buffer;
}

void File::readEntireFileIntoBuffer(char* out)
{
	if (!isOpen()) {
		return;
	}
	unsigned int size = length;
	read(out, size);
	out[size] = 0;
}

char* File::readChunkIntoBuffer(unsigned int size)
{
	if (isOpen()) {
		if (buffer != nullptr) {
			__RSBLSB_LOG_ERROR(
				"Unable to File::readChunkIntoBuffer, buffer and chunksize already setup for filename: %s",
				filename.c_str());
			return nullptr;
		}
		buffer = new char[size + 1];
		chunkPos = 0;
		chunkSize = size;
		read(buffer, size);
	}
	return buffer;
}

char* File::readNextChunk()
{
	if (chunkPos == 0 || chunkPos >= chunkSize) {
		return buffer;
	}
	// The unread rest to the front, then the next bytes behind it.
	unsigned int rest = chunkSize - chunkPos;
	char* copy = new char[rest];
	std::memcpy(copy, buffer + chunkPos, rest);
	std::memcpy(buffer, copy, rest);
	read(buffer + rest, chunkSize - rest);
	delete[] copy;
	chunkPos = 0;
	return buffer;
}

char* File::getChunk()
{
	// RECON: the binary tests the carry of chunkSize + chunkPos, so in
	// practice it always refills.
	unsigned int end = chunkSize + chunkPos;
	if (end < chunkPos) {
		char* chunk = buffer + chunkPos;
		chunkPos = end;
		return chunk;
	}
	readNextChunk();
	return buffer;
}

char* File::getChunk(unsigned int size)
{
	unsigned int end = chunkPos + size;
	if (end < chunkSize) {
		char* chunk = buffer + chunkPos;
		chunkPos = end;
		return chunk;
	}
	readNextChunk();
	return buffer;
}

bool File::hasFinishedReadingChunks() const
{
	return chunkPos >= chunkSize;
}
} // namespace rsblsb
