/**
 * @file
 */
#pragma once

#include "MessageStream.h"
#include "core/Assert.h"
#include "core/FourCC.h"
#include "core/Log.h"
#include "io/BufferedReadWriteStream.h"

namespace network {

using ProtocolId = uint8_t;

class ProtocolMessage : public io::BufferedReadWriteStream {
protected:
	ProtocolId _id;

	class ScopedProtocolMessageSerialization {
	private:
		ProtocolMessage *_msg;
		int64_t _startPos;
		const char *_type;

	public:
		ScopedProtocolMessageSerialization(ProtocolMessage *msg, const char *type) : _msg(msg), _type(type) {
			_startPos = _msg->pos();
		}
		~ScopedProtocolMessageSerialization() {
			const int64_t endPos = _msg->pos();
			const uint32_t delta = endPos - _startPos;
			Log::debug("Serialized %u bytes for message type %d (%s)", delta, _msg->_id, _type);
		}
	};

	class ScopedProtocolStreamDeserialization {
	private:
		MessageStream *_msg;
		int64_t _startPos;
		const char *_type;

	public:
		ScopedProtocolStreamDeserialization(MessageStream &msg, const char *type) : _msg(&msg), _type(type) {
			_startPos = _msg->pos();
		}
		~ScopedProtocolStreamDeserialization() {
			const int64_t endPos = _msg->pos();
			const uint32_t delta = endPos - _startPos;
			Log::debug("Deserialized %u bytes for type %s", delta, _type);
		}
	};

	void writeSize() {
		const int64_t bytes = pos();
		core_assert_always(bytes >= 5); // at least the size of the header
		core_assert_always(seek(0) != -1);
		core_assert_always(writeInt32(bytes - 5)); // 1 for the message type and 4 for the size itself
		core_assert_always(seek(0) != -1);
		Log::debug("Message size for type %d is %u", _id, (uint32_t)bytes);
	}

public:
	ProtocolMessage() : _id(0xff) {
	}
	explicit ProtocolMessage(const ProtocolId &id) : _id(id) {
		writeInt32(0);	 // size
		writeUInt8(_id); // message id

		// followed by data is contributing to the size - the header is not included in the size
	}

	virtual ~ProtocolMessage() {
	}

	// write a deserialized message back into the byte stream to sending over the wire
	virtual void writeBack() = 0;

	inline const ProtocolId &getId() const {
		return _id;
	}
};

#define PROTO_MSG(name, id)                                                                                            \
	class name : public network::ProtocolMessage {                                                                     \
	public:                                                                                                            \
		name() : network::ProtocolMessage(id) {                                                                        \
		}                                                                                                              \
		void writeBack() override {                                                                                    \
			writeInt32(0);                                                                                             \
			writeUInt8(_id);                                                                                           \
			writeSize();                                                                                               \
		}                                                                                                              \
	}

} // namespace network
