'use strict';

// Runs native tests against the sanitizer build (npm run native:build:asan):
//
//   node tools/asan-tests.js [test files...]
//
// By default: the core unit tests and skyline_layout_cli (runtime/core under
// ASan and UBSan), the op-replay tests (skyline_host and the embedder layer),
// and the addon lifecycle and contract tests (skyline.node).  The engine and
// the runtime embedded in it are not instrumented.  Node is not either, so the
// ASan runtime is preloaded for the addon.  Leak detection stays off: the
// engine and the Dart VM keep allocations for the lifetime of the process.
// The op tests in TIMING_BOUND are skipped.

const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const repoRoot = path.resolve(__dirname, '..');
const buildDir = path.join(repoRoot, 'native', 'build-asan');
const cache = path.join(buildDir, 'CMakeCache.txt');

// The ASan host's first frame arrives about 0.5 s later, and these tests inject
// pointer events or stop at fixed times shortly after launch.
const TIMING_BOUND = [
  'appservice ops: left-edge swipe pops a plain navigateTo route',
  'appservice ops: scroll-view at its edge yields the drag to the parent swiper',
  'appservice ops: animated transforms republish hit-test rects',
];

function cacheValue(text, name) {
  const match = new RegExp(`^${name}:[A-Z]+=(.*)$`, 'm').exec(text);
  return match ? match[1] : '';
}

function main(args) {
  if (!fs.existsSync(cache)) {
    console.error(`[asan-tests] ${path.relative(repoRoot, buildDir)} is missing; run npm run native:build:asan`);
    return 1;
  }
  const cacheText = fs.readFileSync(cache, 'utf8');
  if (!/\baddress\b/.test(cacheValue(cacheText, 'SKYLINE_SANITIZE'))) {
    console.error('[asan-tests] native/build-asan was not configured with SKYLINE_SANITIZE=address');
    return 1;
  }
  const compiler = cacheValue(cacheText, 'CMAKE_CXX_COMPILER');
  const runtime = spawnSync(compiler, ['-print-file-name=libasan.so'], { encoding: 'utf8' });
  const libasan = runtime.status === 0 ? runtime.stdout.trim() : '';
  if (!path.isAbsolute(libasan) || !fs.existsSync(libasan)) {
    console.error(`[asan-tests] ${compiler} does not report an ASan runtime`);
    return 1;
  }

  const ops = fs.readdirSync(path.join(repoRoot, 'native', 'test', 'ops'))
    .filter(name => name.endsWith('.test.js'))
    .map(name => path.join('native', 'test', 'ops', name));
  const files = args.length > 0 ? args : [
    'native/test/core-unit.test.js',
    'native/test/layout-cli.test.js',
    'native/test/addon-lifecycle.test.js',
    'test/contract.test.js',
    ...ops,
  ];
  const skips = TIMING_BOUND.map(name => `--test-skip-pattern=^${name}$`);
  const result = spawnSync(process.execPath, [path.join(__dirname, 'run-tests.js'), ...skips, ...files], {
    cwd: repoRoot,
    stdio: 'inherit',
    env: {
      ...process.env,
      SKYLINE_TEST_NATIVE_BUILD: buildDir,
      SKYLINE_LINUX_SKYLINE_ADDON: path.join(buildDir, 'skyline.node'),
      LD_PRELOAD: [libasan, process.env.LD_PRELOAD].filter(Boolean).join(':'),
      ASAN_OPTIONS: process.env.ASAN_OPTIONS || 'detect_leaks=0',
      UBSAN_OPTIONS: process.env.UBSAN_OPTIONS || 'halt_on_error=1:print_stacktrace=1',
    },
  });
  return result.status ?? 1;
}

process.exitCode = main(process.argv.slice(2));
