'use strict';

// Host architecture tags shared with native/engine/env.sh.  Stage directories
// and release archives are named `linux-<arch>`: x64 for x86_64 and arm64 for
// aarch64.

const path = require('node:path');

const ARCH_TAGS = {
  x64: 'x64',
  amd64: 'x64',
  arm64: 'arm64',
  aarch64: 'arm64',
};

function archTag(arch = process.arch) {
  return ARCH_TAGS[arch] || arch;
}

function enginePlatform(arch = process.arch) {
  return `linux-${archTag(arch)}`;
}

function engineStageDir(engineDir, mode, arch = process.arch) {
  return path.join(engineDir, 'out', `${enginePlatform(arch)}-${mode}`);
}

module.exports = { archTag, enginePlatform, engineStageDir };
