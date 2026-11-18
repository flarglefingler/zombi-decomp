#pragma once

#include <vector>

#include "DataPack/Packer.h"
#include "DataPack/SourceScan.h"
#include "DataPack/TexturePolicy.h"

// zd_pack astc-sample: the mobile target measured on a sample (every Nth BC texture of the scan): each texture's top
// level decoded from BC, encoded as ASTC with the block size the policy gives its class and role, decoded again and
// compared with the BC decode (PSNR of the colour, of the alpha where there is alpha; the mean angle between normals
// for a normal map; the share of texels whose alpha test at 0.5 flips for a DXT1 texture with transparent texels),
// and all its levels' sizes in BC and ASTC. Printed per class, role and format (data-optimiser.md 7).
// With --cutouts, the sample is every cut-out texture instead (DataPack::cutoutTextures).
// Ours.

namespace Host::Tools {

int astcSample(const DataPack::SourceScan& scan, const std::vector<DataPack::TextureDecision>& decisions,
               unsigned every, bool cutoutsOnly, const DataPack::PackOptions& options);

}  // namespace Host::Tools
