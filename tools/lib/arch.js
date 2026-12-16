'use strict';

// Host architecture tags shared with native/engine/env.sh.  Stage directories
// and release archives are named `linux-<arch>`: x64 for x86_64 and arm64 for
// aarch64.  SKYLINE_TARGET_ARCH selects another architecture's stage, as
// env.sh does when cross-compiling the arm64 engine and AOT snapshot on an x64
// host.

const path = require('node:path');

const ARCH_TAGS = {
  x64: 'x64',
  amd64: 'x64',
  arm64: 'arm64',
  aarch64: 'arm64',
};

function defaultArch() {
  return process.env.SKYLINE_TARGET_ARCH || process.arch;
}

function archTag(arch = defaultArch()) {
  return ARCH_TAGS[arch] || arch;
}

function enginePlatform(arch = defaultArch()) {
  return `linux-${archTag(arch)}`;
}

function engineStageDir(engineDir, mode, arch = defaultArch()) {
  return path.join(engineDir, 'out', `${enginePlatform(arch)}-${mode}`);
}

module.exports = { archTag, enginePlatform, engineStageDir };
