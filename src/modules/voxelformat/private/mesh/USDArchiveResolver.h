/**
 * @file
 */

#pragma once

#include "core/NonCopyable.h"
#include "io/Archive.h"

namespace voxelformat {

bool initializeUSDArchiveResolver();

/**
 * Exposes an archive to OpenUSD for the lifetime of a stage import.
 */
class USDArchiveContext : public core::NonCopyable {
private:
	const core::String _id;

public:
	explicit USDArchiveContext(const io::ArchivePtr &archive);
	~USDArchiveContext();

	core::String identifier(const core::String &filename) const;
};

} // namespace voxelformat
