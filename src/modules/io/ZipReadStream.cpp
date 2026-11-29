/**
 * @file
 */

#include "ZipReadStream.h"
#include "core/Log.h"
#include "core/StandardLib.h"
#if USE_LIBDEFLATE
#include "core/collection/Buffer.h"
#include "io/external/miniz.h"
#include <libdeflate.h>
#elif USE_ZLIB
#define ZLIB_CONST
#ifndef Z_DEFAULT_WINDOW_BITS
#define Z_DEFAULT_WINDOW_BITS 15
#endif
#include <zlib.h>
#else // USE_ZLIB
#include "io/external/miniz.h"
#endif
#include "core/Assert.h"

namespace io {

#if USE_LIBDEFLATE
struct UninitializedByteBuffer {
	uint8_t *dataPtr = nullptr;
	size_t length = 0;
	size_t capacity = 0;

	~UninitializedByteBuffer() {
		reset();
	}

	void reset() {
		core_free(dataPtr);
		dataPtr = nullptr;
		length = 0;
		capacity = 0;
	}

	bool allocUninitialized(size_t size) {
		if (size == 0) {
			reset();
			return true;
		}
		if (capacity >= size && dataPtr != nullptr) {
			length = size;
			return true;
		}
		core_free(dataPtr);
		dataPtr = (uint8_t *)core_malloc(size);
		if (dataPtr == nullptr) {
			length = 0;
			capacity = 0;
			return false;
		}
		length = size;
		capacity = size;
		return true;
	}

	bool growPreserve(size_t size) {
		if (size <= capacity && dataPtr != nullptr) {
			length = size;
			return true;
		}
		uint8_t *next = (uint8_t *)core_realloc(dataPtr, size);
		if (next == nullptr) {
			return false;
		}
		dataPtr = next;
		length = size;
		capacity = size;
		return true;
	}

	void setLengthAndTrim(size_t size) {
		length = size;
		if (size == 0) {
			reset();
			return;
		}
		if (capacity > size * 2 && capacity > 256u * 1024u) {
			uint8_t *shrunk = (uint8_t *)core_realloc(dataPtr, size);
			if (shrunk != nullptr) {
				dataPtr = shrunk;
				capacity = size;
			}
		}
	}

	uint8_t *data() {
		return dataPtr;
	}
	const uint8_t *data() const {
		return dataPtr;
	}
	size_t size() const {
		return length;
	}
};

struct ZipReadLibDeflateState {
	libdeflate_decompressor *decompressor = nullptr;
	UninitializedByteBuffer uncompressedData;
	size_t uncompressedPos = 0;
	bool decompressed = false;
	CompressionType type = CompressionType::Deflate;
	int64_t compressedSize = -1;
};

#ifndef Z_DEFLATED
#define Z_DEFLATED 8
#endif
#endif

bool ZipReadStream::isZipStream(io::SeekableReadStream &readStream) {
	int64_t pos = readStream.pos();
	ZipReadStream s(readStream);
	if (s.err()) {
		readStream.seek(pos);
		return false;
	}
	uint32_t val;
	int retVal = s.readUInt32(val);
	readStream.seek(pos);
	return retVal == 0;
}

ZipReadStream::ZipReadStream(io::ReadStream &readStream, int size, CompressionType type)
	: _readStream(readStream), _size(size), _remaining(size) {
#if USE_LIBDEFLATE
	ZipReadLibDeflateState *state = new ZipReadLibDeflateState();
	state->decompressor = libdeflate_alloc_decompressor();
	state->type = type;
	state->compressedSize = size;
	_stream = state;
#else
	_stream = (z_stream *)core_malloc(sizeof(z_stream));
	core_memset(((z_stream *)_stream), 0, sizeof(z_stream));
	_buf = (uint8_t *)core_malloc(BufBytes);
	((z_stream *)_stream)->zalloc = Z_NULL;
	((z_stream *)_stream)->zfree = Z_NULL;

	int windowBits = 0;
	switch (type) {
	case CompressionType::Deflate:
	case CompressionType::Gzip:
		windowBits = -Z_DEFAULT_WINDOW_BITS;
		readStream.skipDelta(10); // skip gzip header
		break;
	case CompressionType::Zlib:
		windowBits = Z_DEFAULT_WINDOW_BITS;
		break;
	default:
		_err = true;
		break;
	}
	if (inflateInit2(((z_stream *)_stream), windowBits) != Z_OK) {
		Log::error("Failed to initialize zip stream");
		_err = true;
	}
#endif
}

ZipReadStream::ZipReadStream(io::SeekableReadStream &readStream, int size)
	: _readStream(readStream), _size(size), _remaining(size) {

	if (_remaining < 0 || readStream.remaining() < _remaining) {
		_remaining = (int)readStream.remaining();
	}
	const int64_t curPos = readStream.pos();
	uint8_t gzipHeader[2] {0, 0};
	if (readStream.readUInt8(gzipHeader[0]) == -1) {
		_err = true;
	}
	if (readStream.readUInt8(gzipHeader[1]) == -1) {
		_err = true;
	}

#if USE_LIBDEFLATE
	ZipReadLibDeflateState *state = new ZipReadLibDeflateState();
	state->decompressor = libdeflate_alloc_decompressor();
	_stream = state;

	CompressionType type = CompressionType::Deflate;
	if (gzipHeader[0] == 0x1F && gzipHeader[1] == 0x8B) {
		type = CompressionType::Gzip;
		readStream.seek(-4, SEEK_END);
		uint32_t isize = 0u;
		readStream.readUInt32(isize);
		_uncompressedSize = isize;
		readStream.seek(curPos, SEEK_SET);
	} else if ((gzipHeader[0] & 0x0F) == Z_DEFLATED && ((gzipHeader[0] >> 4) >= 7 && (gzipHeader[0] >> 4) <= 15) &&
			   ((gzipHeader[0] << 8 | gzipHeader[1]) % 31 == 0)) {
		type = CompressionType::Zlib;
		readStream.seek(curPos, SEEK_SET);
	} else {
		type = CompressionType::Deflate;
		readStream.seek(curPos, SEEK_SET);
	}
	state->type = type;

	int64_t readSize = size;
	if (readSize == -1 || readStream.remaining() < readSize) {
		readSize = readStream.remaining();
	}
	state->compressedSize = readSize;
#else
	_stream = (z_stream *)core_malloc(sizeof(z_stream));
	core_memset(((z_stream *)_stream), 0, sizeof(z_stream));
	_buf = (uint8_t *)core_malloc(BufBytes);
	((z_stream *)_stream)->zalloc = Z_NULL;
	((z_stream *)_stream)->zfree = Z_NULL;

	int windowBits = 0;
	if (gzipHeader[0] == 0x1F && gzipHeader[1] == 0x8B) {
		// gzip
		windowBits = -Z_DEFAULT_WINDOW_BITS;
		readStream.seek(-4, SEEK_END);
		uint32_t isize = 0u;
		readStream.readUInt32(isize);
		_uncompressedSize = isize;
		Log::debug("detected gzip with uncompressed size %d", _uncompressedSize);
		readStream.seek(curPos, SEEK_SET);
		// gzip header is 10 bytes long
		readStream.skip(10);
	} else if ((gzipHeader[0] & 0x0F) == Z_DEFLATED &&						// Compression method is DEFLATE
			   ((gzipHeader[0] >> 4) >= 7 && (gzipHeader[0] >> 4) <= 15) && // Valid window size
			   ((gzipHeader[0] << 8 | gzipHeader[1]) % 31 == 0)) {
		// zlib
		Log::debug("detected zlib");
		windowBits = Z_DEFAULT_WINDOW_BITS;
		readStream.seek(curPos, SEEK_SET);
	} else {
		// raw deflate
		Log::debug("Detected raw deflate");
		windowBits = -Z_DEFAULT_WINDOW_BITS;
		readStream.seek(curPos, SEEK_SET);
	}
	if (inflateInit2(((z_stream *)_stream), windowBits) != Z_OK) {
		Log::error("Failed to initialize zip stream");
		_err = true;
	}
#endif
}

ZipReadStream::~ZipReadStream() {
#if USE_LIBDEFLATE
	ZipReadLibDeflateState *state = (ZipReadLibDeflateState *)_stream;
	libdeflate_free_decompressor(state->decompressor);
	delete state;
#else
	inflateEnd(((z_stream *)_stream));
	core_free(((z_stream *)_stream));
	core_free(_buf);
#endif
}

bool ZipReadStream::eos() const {
	return _eos;
}

int ZipReadStream::uncompressedSize() const {
	return _uncompressedSize;
}

bool ZipReadStream::inflateBuffer(const void *compressed, size_t compressedBytes, void *output, size_t outputBytes) {
	if (!compressed || !output || !compressedBytes || !outputBytes)
		return false;
#if USE_LIBDEFLATE
	libdeflate_decompressor *decoder = libdeflate_alloc_decompressor();
	if (!decoder)
		return false;
	size_t actualIn = 0, actualOut = 0;
	const auto result =
		libdeflate_zlib_decompress_ex(decoder, compressed, compressedBytes, output, outputBytes, &actualIn, &actualOut);
	libdeflate_free_decompressor(decoder);
	return result == LIBDEFLATE_SUCCESS && actualIn == compressedBytes && actualOut == outputBytes;
#elif USE_ZLIB
	uLongf actual = (uLongf)outputBytes;
	return uncompress((Bytef *)output, &actual, (const Bytef *)compressed, (uLong)compressedBytes) == Z_OK &&
		   actual == outputBytes;
#else
	mz_ulong actual = (mz_ulong)outputBytes;
	return mz_uncompress((unsigned char *)output, &actual, (const unsigned char *)compressed,
						 (mz_ulong)compressedBytes) == MZ_OK &&
		   actual == outputBytes;
#endif
}

int64_t ZipReadStream::remaining() const {
	if (_size >= 0) {
		core_assert_msg(_remaining >= 0, "if size is given (%i), remaining should be >= 0 - but is %i", _size,
						_remaining);
	}
	return _remaining;
}

int64_t ZipReadStream::skip(int64_t delta) {
	int64_t bytesSkipped = 0;
	uint8_t tempBuffer[1024];
	while (bytesSkipped < delta) {
		int64_t chunk = core_min(delta - bytesSkipped, (int64_t)sizeof(tempBuffer));
		if (read(tempBuffer, chunk) < chunk) {
			_err = true;
			return -1;
		}
		bytesSkipped += chunk;
	}
	return bytesSkipped;
}

int ZipReadStream::read(void *buf, size_t size) {
	if (_err) {
		return -1;
	}
	if (_eos) {
		return 0;
	}
#if USE_LIBDEFLATE
	ZipReadLibDeflateState *state = (ZipReadLibDeflateState *)_stream;
	if (!state->decompressed) {
		state->decompressed = true;
		UninitializedByteBuffer fixedCompressed;
		core::Buffer<uint8_t> streamedCompressed;
		const uint8_t *compressedPtr = nullptr;
		size_t compressedLen = 0;
		if (state->compressedSize > 0) {
			if (!fixedCompressed.allocUninitialized((size_t)state->compressedSize)) {
				_err = true;
				return -1;
			}
			if (_readStream.read(fixedCompressed.data(), state->compressedSize) != state->compressedSize) {
				_err = true;
				return -1;
			}
			compressedPtr = fixedCompressed.data();
			compressedLen = fixedCompressed.size();
		} else if (state->compressedSize == -1) {
			uint8_t readBuf[4096];
			while (true) {
				int read = _readStream.read(readBuf, sizeof(readBuf));
				if (read < 0) {
					_err = true;
					return -1;
				}
				if (read == 0) {
					break;
				}
				const size_t newSize = streamedCompressed.size() + read;
				if (streamedCompressed.capacity() < newSize) {
					streamedCompressed.reserve(core_max(streamedCompressed.capacity() * 2, newSize));
				}
				streamedCompressed.append(readBuf, read);
			}
			compressedPtr = streamedCompressed.data();
			compressedLen = streamedCompressed.size();
		} else {
			_err = true;
			return -1;
		}

		size_t outSize = 0;
		if (_uncompressedSize > 0) {
			outSize = (size_t)_uncompressedSize;
		} else if (compressedLen == 0) {
			outSize = 1024;
		} else if (compressedLen <= 16u * 1024u * 1024u) {
			outSize = core_min(core_max(compressedLen * 32u, (size_t)(64u * 1024u)), (size_t)(256u * 1024u * 1024u));
		} else {
			outSize = core_max(compressedLen * 4u, (size_t)(256u * 1024u * 1024u));
		}

		while (true) {
			if (!state->uncompressedData.allocUninitialized(outSize)) {
				_err = true;
				return -1;
			}
			size_t actualOutSize = 0;
			libdeflate_result res;
			if (state->type == CompressionType::Gzip) {
				res = libdeflate_gzip_decompress(state->decompressor, compressedPtr, compressedLen,
												 state->uncompressedData.data(), outSize, &actualOutSize);
			} else if (state->type == CompressionType::Zlib) {
				res = libdeflate_zlib_decompress(state->decompressor, compressedPtr, compressedLen,
												 state->uncompressedData.data(), outSize, &actualOutSize);
			} else {
				res = libdeflate_deflate_decompress(state->decompressor, compressedPtr, compressedLen,
													state->uncompressedData.data(), outSize, &actualOutSize);
			}

			if (res == LIBDEFLATE_SUCCESS) {
				state->uncompressedData.setLengthAndTrim(actualOutSize);
				_uncompressedSize = (int)actualOutSize;
				_remaining = 0;
				break;
			} else if (res == LIBDEFLATE_INSUFFICIENT_SPACE) {
				if (outSize > ((size_t)-1) / 2u) {
					_err = true;
					return -1;
				}
				outSize *= 2;
			} else {
				// libdeflate requires properly terminated streams (BFINAL bit set).
				// Some applications produce streams using Z_SYNC_FLUSH
				// without a final block. Fall back to miniz streaming decompression.
				Log::debug("libdeflate failed (res=%d), falling back to streaming decompression", (int)res);
				int windowBits;
				if (state->type == CompressionType::Zlib) {
					windowBits = MZ_DEFAULT_WINDOW_BITS;
				} else {
					windowBits = -MZ_DEFAULT_WINDOW_BITS;
				}

				mz_stream mzStream;
				core_memset(&mzStream, 0, sizeof(mzStream));
				mzStream.next_in = compressedPtr;
				mzStream.avail_in = (unsigned int)compressedLen;

				if (mz_inflateInit2(&mzStream, windowBits) != MZ_OK) {
					_err = true;
					Log::error("Failed to initialize fallback decompression");
					return -1;
				}

				size_t bufSize = outSize;
				if (!state->uncompressedData.allocUninitialized(bufSize)) {
					mz_inflateEnd(&mzStream);
					_err = true;
					return -1;
				}
				mzStream.next_out = state->uncompressedData.data();
				mzStream.avail_out = (unsigned int)bufSize;

				while (true) {
					int ret = mz_inflate(&mzStream, MZ_NO_FLUSH);
					if (ret == MZ_STREAM_END) {
						break;
					}
					if (ret != MZ_OK) {
						if (mzStream.avail_in == 0) {
							break;
						}
						mz_inflateEnd(&mzStream);
						_err = true;
						Log::error("Failed to decompress zip stream");
						return -1;
					}
					if (mzStream.avail_out == 0) {
						bufSize *= 2;
						if (!state->uncompressedData.growPreserve(bufSize)) {
							mz_inflateEnd(&mzStream);
							_err = true;
							return -1;
						}
						mzStream.next_out = state->uncompressedData.data() + mzStream.total_out;
						mzStream.avail_out = (unsigned int)(bufSize - mzStream.total_out);
					}
				}

				mz_inflateEnd(&mzStream);
				state->uncompressedData.setLengthAndTrim(mzStream.total_out);
				_uncompressedSize = (int)mzStream.total_out;
				_remaining = 0;
				break;
			}
		}
	}

	size_t avail = state->uncompressedData.size() - state->uncompressedPos;
	size_t toRead = core_min(size, avail);
	if (toRead > 0) {
		core_memcpy(buf, state->uncompressedData.data() + state->uncompressedPos, toRead);
		state->uncompressedPos += toRead;
	}
	if (state->uncompressedPos >= state->uncompressedData.size()) {
		_eos = true;
	}
	return (int)toRead;
#else
	uint8_t *targetPtr = (uint8_t *)buf;
	z_stream *stream = (z_stream *)_stream;
	size_t readCnt = 0;
	while (size > 0) {
		if (stream->avail_in == 0) {
			int64_t remainingSize = remaining();
			int64_t bytesToRead = (int64_t)BufBytes;
			if (remainingSize >= 0) {
				bytesToRead = core_min(remainingSize, bytesToRead);
			}

			stream->next_in = _buf;
			stream->avail_in = (unsigned int)bytesToRead;
			if (bytesToRead > 0) {
				const int bytes = _readStream.read(_buf, stream->avail_in);
				if (bytes == -1) {
					Log::debug("Failed to read from parent stream");
					_err = true;
					return -1;
				}
				if (remainingSize >= 0) {
					_remaining -= bytes;
				}
				stream->avail_in = bytes;
			}
		}

		stream->avail_out = (unsigned int)size;
		stream->next_out = targetPtr;

		const int retval = inflate(stream, Z_NO_FLUSH);
		switch (retval) {
		case Z_OK:
		case Z_STREAM_END:
			break;
		default:
			_err = true;
			Log::debug("error while reading the stream: '%s'", zError(retval));
			return -1;
		}

		const size_t outputSize = size - (size_t)stream->avail_out;
		targetPtr += outputSize;
		core_assert(size >= outputSize);
		size -= outputSize;
		readCnt += outputSize;

		if (retval == Z_STREAM_END) {
			_eos = true;
			return (int)readCnt;
		}
	}
	return (int)readCnt;
#endif
}

const uint8_t *ZipReadStream::peek(int64_t &available) {
	available = 0;
#if !USE_LIBDEFLATE
	return nullptr;
#else
	if (_err) {
		return nullptr;
	}
	ZipReadLibDeflateState *state = (ZipReadLibDeflateState *)_stream;
	if (!state->decompressed) {
		uint8_t byte = 0;
		const int n = read(&byte, 1);
		if (n <= 0) {
			return nullptr;
		}
		state->uncompressedPos -= 1;
		_eos = false;
	}
	if (state->uncompressedPos > state->uncompressedData.size()) {
		return nullptr;
	}
	available = (int64_t)(state->uncompressedData.size() - state->uncompressedPos);
	if (available <= 0) {
		return nullptr;
	}
	return state->uncompressedData.data() + state->uncompressedPos;
#endif
}

void ZipReadStream::consume(int64_t n) {
#if !USE_LIBDEFLATE
	(void)n;
#else
	if (n <= 0 || _err) {
		return;
	}
	ZipReadLibDeflateState *state = (ZipReadLibDeflateState *)_stream;
	if (!state->decompressed || state->uncompressedPos > state->uncompressedData.size()) {
		_err = true;
		return;
	}
	const size_t avail = state->uncompressedData.size() - state->uncompressedPos;
	if ((uint64_t)n > avail) {
		_err = true;
		state->uncompressedPos = state->uncompressedData.size();
		_eos = true;
		return;
	}
	state->uncompressedPos += (size_t)n;
	if (state->uncompressedPos >= state->uncompressedData.size()) {
		_eos = true;
	}
#endif
}

} // namespace io
