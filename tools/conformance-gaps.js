'use strict';

// Conformance gap report against the official Windows Skyline data.
//
//   node tools/conformance-gaps.js [--examples DIR] [--json] [--out FILE]
//                                   [--no-l5] [--engine FILE]
//   node tools/conformance-gaps.js --write [FILE]   # update the baseline
//   node tools/conformance-gaps.js --check [FILE]   # compare with it
//
// The committed baseline is docs/conformance-gaps.md.  The markdown is
// deterministic, so --check compares it section by section.  Sections this
// machine cannot compute (L5 without the debug engine or with --no-l5, the
// engine export check without libflutter_engine.so, real examples without the
// examples directory) are skipped by --check and kept unchanged by --write.
//
// Sections:
//   1. Windows API oracle: which recorded cases are comparable, and which were
//      skipped because the official module needs an engine context.
//   2. L5 pixels: rerender every fixture on the Linux engine and compare it
//      with the official Windows frame in spec/l5-baseline.win32.json.
//   3. Symbol inventory: counts from spec/kernel-symbols.json plus an optional
//      nm check that the built engine exports all 73 FFI lookups.
//   4. Runtime wiring: official Dart callbacks that the native runtime never
//      calls through its RuntimeCallbacks table.  Update/New/Append-style callbacks are
//      handled natively in C++; event/observer/command names are candidates.
//   5. Real examples: CSS properties and builtin WXML tags used by
//      awesome-skyline examples that the runtime has no parser/handler for.
//
// The report is diagnostic: "used by examples but not referenced by the
// runtime" is a candidate gap, not proof that the official engine supports it.
// Use the L5 harness with a probe fixture to decide a specific property.

const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { entryFile, readManifest } = require('./lib/runtime-manifest');
const { engineStageDir } = require('./lib/arch');
const { snakeCase } = require('./gen-ffi');

const repoRoot = path.resolve(__dirname, '..');
const runtimeDir = path.join(repoRoot, 'native', 'runtime');

// The runtime is split into modules listed in sources.txt (entry TU plus the
// appservice_* replay modules, their internal headers and the shared public
// headers).  Concatenate them so the scanner sees the same declarations as the
// compiler.
// Runtime sources from the manifest; `generated: false` leaves out the
// tools/gen-ffi.js headers (they mention every callback).
function readRuntimeSource({ generated = true } = {}) {
  try {
    const entries = readManifest()
      .filter((entry) => generated || !entry.path.startsWith('ffi/'));
    if (!entries.length) return null;
    return entries.map((entry) => fs.readFileSync(entryFile(entry), 'utf8')).join('\n');
  } catch {
    return null;
  }
}
const symbolsPath = path.join(repoRoot, 'spec', 'kernel-symbols.json');
const oraclePath = path.join(repoRoot, 'spec', 'skyline-node.win32.json');
const l5BasePath = path.join(repoRoot, 'spec', 'l5-baseline.win32.json');
const baselinePath = path.join(repoRoot, 'docs', 'conformance-gaps.md');

const SECTION = {
  oracle: '1. Windows API oracle（L1/L2）',
  l5: '2. L5 像素对比（官方 Windows 引擎帧）',
  symbols: '3. 官方符号清单',
  wiring: '4. 原生运行时回调接线',
  examples: '5. 真实示例覆盖（awesome-skyline/examples）',
  next: '建议的下一步',
};

const BUILTIN_TAGS = new Set([
  'view', 'scroll-view', 'swiper', 'swiper-item', 'movable-area', 'movable-view',
  'cover-view', 'cover-image', 'icon', 'text', 'rich-text', 'progress', 'button',
  'checkbox', 'checkbox-group', 'form', 'input', 'label', 'picker', 'picker-view',
  'picker-view-column', 'radio', 'radio-group', 'slider', 'switch', 'textarea',
  'navigator', 'image', 'video', 'map', 'canvas', 'web-view', 'ad',
  'official-account', 'open-data', 'editor', 'match-media', 'page-container',
  'root-portal', 'share-element', 'sticky-header', 'sticky-section', 'list-view',
  'grid-view', 'snapshot', 'draggable-sheet', 'open-container',
  'nested-scroll-header', 'nested-scroll-body', 'selection',
]);

// Tags the runtime handles without an explicit name comparison: `view` is the
// default box, `swiper-item` is consumed by its swiper parent, and the
// template/block/slot family never reaches the native node trees.
const IMPLICIT_TAGS = new Set([
  'view', 'text', 'image', 'swiper-item', 'block', 'slot', 'template',
  'import', 'include', 'br', 'span', 'wxs',
]);

// Callback families that are property/materialization setters.  The native
// runtime builds Flutter widgets directly, so these do not have to go through
// the Dart callback table.
const SETTER_PREFIX = /^(New|Append|Insert|Remove|Replace|Update|Set|Mark|Layout|Dispose|Cancel)/;
// Event/observer/command names are much more likely to be user-visible gaps.
const BEHAVIORAL = /(On[A-Z]|Observer|Gesture|Focus|Blur|Snapshot|Dump|Semantics|Selection|Notify|Request|Trigger|Navigate|Relaunch|Shutdown|CollectGarbage|SendMessage|HitTest|Measure|Take|Get[A-Z]|Evaluate|LoadResource|InstallJSEngine|Start|Stop|Report|Trace|UpdatePlatformBrightness|HandleNativeView|ForwardHttp|SceneToImage|YogaTrigger)/;

// D2 probes: map a real-example candidate to the L5 fixture that exercises it.
const PROBE_FOR_CSS = {
  'aspect-ratio': 'appservice-aspect-ratio',
  'vertical-align': 'appservice-vertical-align',
  'text-overflow': 'appservice-text-overflow',
  'white-space': 'appservice-white-space',
};
const PROBE_FOR_TAG = {
  map: 'appservice-map',
};
const NON_PIXEL_CSS = new Set(['will-change']);

function parseArgs(argv) {
  const options = {
    examples: process.env.SKYLINE_EXAMPLES || path.resolve(repoRoot, '..', 'awesome-skyline', 'examples'),
    json: false,
    out: null,
    l5: true,
    engine: null,
    check: null,
    write: null,
  };
  // --check/--write take an optional file argument.
  const optionalFile = (i) => (argv[i + 1] && !argv[i + 1].startsWith('-') ? path.resolve(argv[i + 1]) : null);
  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    if (arg === '--examples') options.examples = path.resolve(argv[++i]);
    else if (arg === '--json') options.json = true;
    else if (arg === '--out') options.out = path.resolve(argv[++i]);
    else if (arg === '--no-l5') options.l5 = false;
    else if (arg === '--engine') options.engine = path.resolve(argv[++i]);
    else if (arg === '--check' || arg === '--write') {
      const file = optionalFile(i);
      if (file) i++;
      options[arg.slice(2)] = file || baselinePath;
    } else if (arg === '-h' || arg === '--help') {
      const lines = fs.readFileSync(__filename, 'utf8').split('\n').slice(2);
      const end = lines.findIndex((line) => !line.startsWith('//'));
      console.log(lines.slice(0, end).join('\n'));
      process.exit(0);
    } else {
      throw new Error(`unknown argument: ${arg}`);
    }
  }
  if ((options.check || options.write) && (options.json || options.out)) {
    throw new Error('--check/--write compare and write markdown; drop --json/--out');
  }
  if (options.check && options.write) throw new Error('--check and --write are exclusive');
  return options;
}

function readJson(file) {
  return JSON.parse(fs.readFileSync(file, 'utf8'));
}

// Sorted, so file lists in the report do not depend on directory order.
function walk(dir, predicate, out = []) {
  const entries = fs.readdirSync(dir, { withFileTypes: true })
    .sort((a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0));
  for (const entry of entries) {
    if (entry.name === 'node_modules' || entry.name.startsWith('.')) continue;
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) walk(full, predicate, out);
    else if (predicate(full)) out.push(full);
  }
  return out;
}

// -- 1. Windows API oracle -------------------------------------------------

function windowsOracle() {
  if (!fs.existsSync(oraclePath)) {
    return { available: false, note: 'spec/skyline-node.win32.json missing; run npm run spec:record' };
  }
  const spec = readJson(oraclePath);
  const counts = { ok: 0, skip: 0, crash: 0, timeout: 0, error: 0 };
  const skipped = [];
  const crashes = [];
  for (const [id, entry] of Object.entries(spec.cases || {})) {
    const status = entry.status || 'unknown';
    counts[status] = (counts[status] || 0) + 1;
    if (status === 'skip') skipped.push({ id, reason: entry.reason || '' });
    if (status === 'crash' || status === 'timeout') {
      crashes.push({ id, status, reason: entry.reason || '', exitCode: entry.exitCode ?? null });
    }
  }
  return {
    available: true,
    meta: spec.meta || {},
    total: Object.keys(spec.cases || {}).length,
    counts,
    skipped,
    crashes,
    engineContextSkipped: skipped.filter((entry) => entry.reason === 'engine-context-required'),
  };
}

// -- 2. L5 pixel comparison ------------------------------------------------

function l5Comparison(enabled) {
  if (!fs.existsSync(l5BasePath)) {
    return { available: false, note: 'spec/l5-baseline.win32.json missing; run npm run l5:windows' };
  }
  const baseline = readJson(l5BasePath);
  const result = { available: true, compared: false, note: '', fixtures: [], totals: { exact: 0, tolerance: 0, known: 0, divergent: 0, skipped: 0, error: 0 } };
  const l5 = require('./l5-baseline');
  const missing = enabled ? l5.prerequisites() : [];
  if (!enabled || missing.length) {
    result.note = enabled ? `missing prerequisites: ${missing.join(', ')}` : 'disabled with --no-l5';
    for (const [name, fixture] of Object.entries(baseline.fixtures || {})) {
      result.fixtures.push({
        name,
        status: fixture.compare === false ? 'skipped' : 'not-compared',
        note: fixture.note || '',
        maxDelta: fixture.maxDelta ?? null,
        mismatchRatio: fixture.mismatchRatio ?? null,
      });
    }
    return result;
  }
  result.compared = true;
  const { compareWithWindows, windowsFrame } = require('../test/lib/l5');
  for (const [name, expected] of Object.entries(baseline.fixtures || {})) {
    const entry = {
      name,
      note: expected.note || '',
      maxDelta: expected.maxDelta ?? null,
      mismatchRatio: expected.mismatchRatio ?? null,
    };
    if (expected.compare === false) {
      entry.status = 'skipped';
      result.totals.skipped++;
      result.fixtures.push(entry);
      continue;
    }
    const fixturePath = path.join(repoRoot, 'test', 'fixtures', `${name}.ops.json`);
    if (!fs.existsSync(fixturePath)) {
      entry.status = 'error';
      entry.error = 'fixture missing';
      result.totals.error++;
      result.fixtures.push(entry);
      continue;
    }
    try {
      const linux = l5.render(fixturePath, {
        dpr: baseline.dpr || 2,
        width: baseline.width,
        height: baseline.height,
      });
      const win = windowsFrame(expected, l5BasePath);
      const stats = compareWithWindows(baseline, expected, win, linux);
      entry.maxDelta = stats.maxDelta;
      entry.mismatchRatio = Number(stats.mismatchRatio.toFixed(6));
      entry.passed = stats.passed;
      const known = !!expected.note || stats.maxDelta > (Number.isInteger(expected.tolerance) ? expected.tolerance : baseline.tolerance);
      if (stats.maxDelta === 0) { entry.status = 'exact'; result.totals.exact++; }
      else if (stats.passed && known) { entry.status = 'known-divergence'; result.totals.known++; }
      else if (stats.passed) { entry.status = 'tolerance'; result.totals.tolerance++; }
      else { entry.status = 'divergent'; result.totals.divergent++; }
    } catch (error) {
      entry.status = 'error';
      entry.error = String(error && error.message || error);
      result.totals.error++;
    }
    result.fixtures.push(entry);
  }
  return result;
}

// -- 3. Symbol inventory ---------------------------------------------------

function symbolInventory(options) {
  if (!fs.existsSync(symbolsPath)) {
    return { available: false, note: 'spec/kernel-symbols.json missing; run npm run spec:symbols' };
  }
  const spec = readJson(symbolsPath);
  const result = {
    available: true,
    lookupSymbols: spec.ffi.lookupSymbols.length,
    registeredCallbacks: spec.ffi.registeredCallbacks.length,
    typedefs: spec.ffi.typedefs.length,
    structs: spec.ffi.structs.length,
    engineNativeSymbols: spec.engineNativeSymbols.length,
    addonNamedExports: typeof spec.addon.namedExports === 'number'
      ? spec.addon.namedExports
      : Object.keys(spec.addon.namedExports || {}).length,
    platformChannels: spec.platformChannels || [],
    engine: null,
  };
  const engineDir = path.join(repoRoot, 'native', 'engine');
  const releaseEngine = path.join(engineStageDir(engineDir, 'release'), 'libflutter_engine.so');
  const debugEngine = path.join(engineStageDir(engineDir, 'debug'), 'libflutter_engine.so');
  const engine = options.engine || (fs.existsSync(releaseEngine) ? releaseEngine : debugEngine);
  if (fs.existsSync(engine)) {
    const nm = spawnSync('nm', ['-D', '--defined-only', engine], { encoding: 'utf8' });
    if (nm.status === 0) {
      const exported = new Set(nm.stdout.split('\n').map((line) => line.split(' ').pop()));
      const missing = spec.ffi.lookupSymbols.filter((entry) => !exported.has(entry.name)).map((entry) => entry.name);
      result.engine = { path: engine, exported: spec.ffi.lookupSymbols.length - missing.length, missing };
    } else {
      result.engine = { path: engine, error: (nm.stderr || '').trim() || 'nm failed' };
    }
  }
  return result;
}

// -- 4. Runtime callback wiring -------------------------------------------

function runtimeWiring() {
  const source = readRuntimeSource({ generated: false });
  if (source === null) return { available: false };
  const spec = fs.existsSync(symbolsPath) ? readJson(symbolsPath) : null;
  const callbacks = spec ? spec.ffi.registeredCallbacks : [];
  // The runtime calls registered callbacks through the generated
  // RuntimeCallbacks members (tools/gen-ffi.js); a few lookups by hash remain.
  const invoked = [];
  for (const entry of callbacks) {
    const member = new RegExp(`\\.${snakeCase(entry.name)}\\b`);
    const byHash = new RegExp(`FindCallback\\([^,]+,\\s*k${entry.name}Hash\\s*\\)`);
    if (member.test(source) || byHash.test(source)) invoked.push(entry.name);
  }
  const notInvoked = callbacks
    .filter((entry) => !invoked.includes(entry.name))
    .map((entry) => entry.name);
  const candidates = notInvoked.filter((name) => !SETTER_PREFIX.test(name) && BEHAVIORAL.test(name));
  const byPrefix = {};
  for (const name of notInvoked) {
    const prefix = name.match(/^[A-Z][a-z]*/)?.[0] || name;
    byPrefix[prefix] = (byPrefix[prefix] || 0) + 1;
  }
  return {
    available: true,
    invoked: invoked.sort(),
    invokedCount: invoked.length,
    registered: callbacks.length,
    notInvokedCount: notInvoked.length,
    candidates: candidates.sort(),
    byPrefix,
  };
}

// -- 5. Real example coverage ---------------------------------------------

// CSS properties the runtime parses: the per-family `CssProperty` tables in
// runtime/core/css_*.cc (`{"name", ApplyXxx}`) plus the remaining `key ==`
// branches.
function runtimeCssKeys() {
  const source = readRuntimeSource();
  if (source === null) return new Set();
  const keys = new Set();
  for (const match of source.matchAll(/\bkey\s*==\s*"([^"]+)"/g)) keys.add(match[1]);
  for (const match of source.matchAll(/\{\s*"([a-z][a-z-]*)"\s*,\s*Apply\w*\s*\}/g)) keys.add(match[1]);
  return keys;
}

function runtimeTags() {
  const source = readRuntimeSource();
  if (source === null) return new Set();
  const tags = new Set();
  for (const match of source.matchAll(/\b(?:node->name|node->tag|name|tag)\s*==\s*"([^"]+)"/g)) {
    tags.add(match[1].toLowerCase());
  }
  return tags;
}

function exampleCoverage(examplesDir) {
  if (!fs.existsSync(examplesDir)) {
    return { available: false, note: `examples directory missing: ${examplesDir}` };
  }
  const files = walk(examplesDir, (file) => /\.(wxss|wxml)$/.test(file));
  const css = new Map();
  const tags = new Map();
  for (const file of files) {
    const relative = path.relative(examplesDir, file);
    if (file.endsWith('.wxss')) {
      let text = fs.readFileSync(file, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '');
      text = text.replace(/@[a-zA-Z-]+[^{;]*\{/g, '{').replace(/@[a-zA-Z-]+[^;{}]*;/g, '');
      for (const block of text.matchAll(/\{([^{}]*)\}/g)) {
        for (const declaration of block[1].split(';')) {
          const colon = declaration.indexOf(':');
          if (colon < 0) continue;
          const key = declaration.slice(0, colon).trim().toLowerCase();
          const value = declaration.slice(colon + 1).trim();
          if (!value || !/^[a-z-]+$/.test(key) || key.startsWith('--')) continue;
          if (!css.has(key)) css.set(key, new Set());
          css.get(key).add(relative);
        }
      }
    } else {
      const text = fs.readFileSync(file, 'utf8').replace(/<!--[\s\S]*?-->/g, '');
      for (const match of text.matchAll(/<\s*([a-zA-Z][\w-]*)/g)) {
        const tag = match[1].toLowerCase();
        if (!tags.has(tag)) tags.set(tag, new Set());
        tags.get(tag).add(relative);
      }
    }
  }
  const handledCss = runtimeCssKeys();
  const handledTags = runtimeTags();
  const normalizedHandledTags = new Set([...handledTags].map((tag) => tag.replace(/-/g, '')));
  const missingCss = [...css.keys()].filter((key) => !handledCss.has(key)).sort();
  const builtinTags = [...tags.keys()].filter((tag) => BUILTIN_TAGS.has(tag)).sort();
  const missingTags = builtinTags.filter((tag) =>
    !IMPLICIT_TAGS.has(tag) && !normalizedHandledTags.has(tag.replace(/-/g, '')));
  return {
    available: true,
    examplesDir,
    files: files.length,
    cssProperties: css.size,
    wxmlTags: tags.size,
    builtinTags,
    handledCssKeys: handledCss.size,
    missingCss: missingCss.map((key) => ({ key, files: [...css.get(key)] })),
    missingTags: missingTags.map((tag) => ({ tag, files: [...tags.get(tag)] })),
    customTags: [...tags.keys()].filter((tag) => !BUILTIN_TAGS.has(tag)).sort(),
  };
}

// -- Report ----------------------------------------------------------------

function renderMarkdown(report) {
  const lines = [];
  const l5Names = new Set((report.l5.fixtures || []).map((fixture) => fixture.name));
  const probes = new Set([...Object.values(PROBE_FOR_CSS), ...Object.values(PROBE_FOR_TAG)]);
  // Section 5 points at the probe rows of section 2 instead of repeating their
  // status, so it does not depend on whether this run rendered the L5 frames.
  const probeSuffix = (name) => (name && l5Names.has(name) ? ` — L5 探针 \`${name}\`（结果见第 2 节）` : '');
  lines.push('# Skyline Linux 对 Windows 原版一致性缺口报告', '');
  lines.push('由 `npm run gaps:update` 生成，`npm run gaps:check`（CI 中为 `--no-l5 --check`）逐节比对。' +
    '本机算不出的小节会被跳过：第 2 节需要 debug 引擎与 JIT kernel，第 3 节的导出检查需要 ' +
    '`libflutter_engine.so`，第 5 节需要 `../awesome-skyline/examples`。', '');

  lines.push(`## ${SECTION.oracle}`, '');
  const oracle = report.oracle;
  if (!oracle.available) {
    lines.push(`不可用：${oracle.note}`, '');
  } else {
    lines.push(`录制用例：${oracle.total}（ok ${oracle.counts.ok} / skip ${oracle.counts.skip} / crash ${oracle.counts.crash || 0} / timeout ${oracle.counts.timeout || 0} / error ${oracle.counts.error || 0}）`, '');
    if (oracle.engineContextSkipped.length) {
      lines.push(`引擎上下文跳过：${oracle.engineContextSkipped.length} 个。这些用例需要 Wine 渲染进程中的官方引擎，当前 ` +
        '`spec:record` 使用 ELECTRON_RUN_AS_NODE，无法录制。', '');
      lines.push('候选缺口（需补录 oracle）：' + oracle.engineContextSkipped.map((entry) => `\`${entry.id}\``).join('、'), '');
    } else {
      lines.push('engine-context 用例已通过 Wine 渲染进程 oracle 补录。' +
        `官方进程崩溃 ${oracle.counts.crash || 0} 个（无稳定基准，契约测试跳过）。`, '');
      if (oracle.crashes && oracle.crashes.length) {
        for (const crash of oracle.crashes) {
          lines.push(`- \`${crash.id}\` — ${crash.reason || crash.status}`);
        }
        lines.push('');
      }
    }
  }

  lines.push(`## ${SECTION.l5}`, '');
  const l5 = report.l5;
  if (!l5.available) {
    lines.push(`不可用：${l5.note}`, '');
  } else if (!l5.compared) {
    lines.push(`未渲染（${l5.note}）。`, '');
  } else {
    const t = l5.totals;
    lines.push(`夹具：${l5.fixtures.length}，逐像素一致 ${t.exact}，容差内 ${t.tolerance}，` +
      `已知差异 ${t.known}，超差 ${t.divergent}，不可比 ${t.skipped}，错误 ${t.error}。`, '');
    const notable = l5.fixtures.filter((fixture) =>
      fixture.status === 'divergent' || fixture.status === 'error' || fixture.status === 'skipped' ||
      fixture.status === 'known-divergence' || probes.has(fixture.name) ||
      (fixture.maxDelta !== null && fixture.maxDelta > 0) || fixture.note);
    if (notable.length) {
      lines.push('| 夹具 | 状态 | maxDelta | 失配率 | 说明 |');
      lines.push('| --- | --- | ---: | ---: | --- |');
      for (const fixture of notable) {
        lines.push(`| ${fixture.name} | ${fixture.status} | ${fixture.maxDelta ?? '-'} | ` +
          `${fixture.mismatchRatio === null || fixture.mismatchRatio === undefined ? '-' : fixture.mismatchRatio} | ` +
          `${(fixture.note || fixture.error || '').replace(/\|/g, '\\|')} |`);
      }
      lines.push('');
    }
  }

  lines.push(`## ${SECTION.symbols}`, '');
  const symbols = report.symbols;
  if (!symbols.available) {
    lines.push(`不可用：${symbols.note}`, '');
  } else {
    lines.push(`FFI lookup ${symbols.lookupSymbols}、注册回调 ${symbols.registeredCallbacks}、` +
      `engine @Native ${symbols.engineNativeSymbols}、addon named exports ${symbols.addonNamedExports}、` +
      `typedef ${symbols.typedefs}、struct ${symbols.structs}。`, '');
    if (symbols.engine) {
      if (symbols.engine.error) lines.push(`引擎符号检查失败：${symbols.engine.error}`, '');
      else {
        lines.push(`引擎导出：${symbols.engine.exported}/${symbols.lookupSymbols}` +
          `${symbols.engine.missing.length ? '，缺失：' + symbols.engine.missing.join('、') : '（全部存在）'}。`, '');
      }
    }
  }

  lines.push(`## ${SECTION.wiring}`, '');
  const wiring = report.wiring;
  if (!wiring.available) {
    lines.push('不可用：缺少 native/runtime/sources.txt 或其列出的运行时源码', '');
  } else {
    lines.push(`C++ 通过 RuntimeCallbacks 调用 ${wiring.invokedCount}/${wiring.registered} 个官方注册回调；` +
      `其余 ${wiring.notInvokedCount} 个中，New/Update/Append/Set 等属性构造类由 C++ 直接实现，` +
      '以下“事件/观察/命令”类回调是最可能的功能缺口候选：', '');
    const candidates = wiring.candidates;
    if (candidates.length) {
      for (const name of candidates) lines.push(`- \`${name}\``);
      lines.push('');
    } else {
      lines.push('（无候选）', '');
    }
    lines.push('> 注意：候选不等于未实现；部分能力可能由 C++ 直接处理或在 Dart 侧完成。');
    lines.push('> D3 的逐项分类与探针状态见 `docs/callback-coverage.md`。', '');
  }

  lines.push(`## ${SECTION.examples}`, '');
  const examples = report.examples;
  if (!examples.available) {
    lines.push(`不可用：${examples.note}`, '');
  } else {
    lines.push(`扫描 ${examples.files} 个 WXSS/WXML 文件；CSS 属性 ${examples.cssProperties} 个，` +
      `其中运行时没有解析分支的 ${examples.missingCss.length} 个；` +
      `内置 WXML 标签 ${examples.builtinTags.length} 个，运行时未识别 ${examples.missingTags.length} 个。`, '');
    if (examples.missingCss.length) {
      lines.push('### 5.1 示例使用但运行时无解析分支的 CSS 属性', '');
      for (const entry of examples.missingCss) {
        let suffix = probeSuffix(PROBE_FOR_CSS[entry.key]);
        if (!suffix && NON_PIXEL_CSS.has(entry.key)) {
          suffix = ' — 纯渲染提示，D3 已确认无行为差异';
        }
        lines.push(`- \`${entry.key}\` — ${entry.files.slice(0, 3).join('、')}` +
          `${entry.files.length > 3 ? ` 等 ${entry.files.length} 个文件` : ''}${suffix}`);
      }
      lines.push('');
    }
    if (examples.missingTags.length) {
      lines.push('### 5.2 示例使用但运行时未识别的内置标签', '');
      for (const entry of examples.missingTags) {
        lines.push(`- \`${entry.tag}\` — ${entry.files.slice(0, 3).join('、')}` +
          `${entry.files.length > 3 ? ` 等 ${entry.files.length} 个文件` : ''}${probeSuffix(PROBE_FOR_TAG[entry.tag])}`);
      }
      lines.push('');
    }
    lines.push('> 自定义组件（如 `album-image`、`navigation-bar`）不在内置标签集合内，未计入缺口。', '');
  }

  lines.push(`## ${SECTION.next}`, '');
  lines.push('1. D4：录制真实页面的 ops 流，在 Wine 官方引擎和 Linux 引擎上重放并做整页对比（`docs/roadmap.md`）。');
  lines.push('2. 第 5 节的候选先用 L5 探针夹具判定（`npm run l5:windows -- --only <fixture>` 录制官方帧），' +
    '确认有像素差异再修复；候选不等于官方引擎支持。');
  lines.push('3. 第 4 节候选回调的逐项分类见 `docs/callback-coverage.md`；接线或新增夹具后用 `npm run gaps:update` 更新本报告。');
  lines.push('');
  return lines.join('\n');
}

// -- Baseline check --------------------------------------------------------

// Sections whose inputs were not available in this run: --check skips them and
// --write keeps the committed text.  Sections built from committed files
// (specs, runtime sources) are always compared.
function incompleteSections(report) {
  const out = new Map();
  if (report.l5.available && !report.l5.compared) out.set(SECTION.l5, report.l5.note);
  if (report.symbols.available && (!report.symbols.engine || report.symbols.engine.error)) {
    out.set(SECTION.symbols, report.symbols.engine
      ? `nm failed: ${report.symbols.engine.error}`
      : 'no libflutter_engine.so for the export check');
  }
  if (!report.examples.available) out.set(SECTION.examples, report.examples.note);
  return out;
}

// Splits markdown at `## ` headings: [{ title, text }], the preamble has title ''.
function splitSections(markdown) {
  const sections = [{ title: '', text: '' }];
  for (const line of markdown.replace(/\n+$/, '').split('\n')) {
    const heading = /^## (.*)$/.exec(line);
    if (heading) sections.push({ title: heading[1], text: '' });
    sections[sections.length - 1].text += line + '\n';
  }
  return sections;
}

// Compares the current markdown with the baseline; returns one entry per
// section: { title, status: 'ok' | 'skipped' | 'changed' | 'added' | 'removed', reason?, diff? }.
function compareSections(expectedText, actualText, incomplete) {
  const expected = splitSections(expectedText);
  const actual = splitSections(actualText);
  const actualByTitle = new Map(actual.map((section) => [section.title, section]));
  const expectedTitles = new Set(expected.map((section) => section.title));
  const results = [];
  for (const section of expected) {
    const current = actualByTitle.get(section.title);
    if (incomplete.has(section.title)) {
      results.push({ title: section.title, status: 'skipped', reason: incomplete.get(section.title) });
    } else if (!current) {
      results.push({ title: section.title, status: 'removed' });
    } else if (current.text !== section.text) {
      results.push({ title: section.title, status: 'changed', diff: lineDiff(section.text, current.text) });
    } else {
      results.push({ title: section.title, status: 'ok' });
    }
  }
  for (const section of actual) {
    if (!expectedTitles.has(section.title) && !incomplete.has(section.title)) {
      results.push({ title: section.title, status: 'added' });
    }
  }
  return results;
}

// Lines only in the baseline (-) or only in the current report (+).
function lineDiff(expected, actual) {
  const a = expected.split('\n');
  const b = actual.split('\n');
  const inB = new Set(b);
  const inA = new Set(a);
  return [...a.filter((line) => !inB.has(line)).map((line) => `- ${line}`),
    ...b.filter((line) => !inA.has(line)).map((line) => `+ ${line}`)];
}

// The current markdown with incomplete sections taken from the baseline.
// Throws when the baseline does not have such a section either.
function mergeSections(previousText, actualText, incomplete) {
  const previous = new Map(splitSections(previousText || '').map((section) => [section.title, section]));
  return splitSections(actualText).map((section) => {
    if (!incomplete.has(section.title)) return section.text;
    const kept = previous.get(section.title);
    if (!kept) {
      throw new Error(`cannot compute "${section.title}" (${incomplete.get(section.title)}) ` +
        'and the baseline has no copy to keep');
    }
    return kept.text;
  }).join('').replace(/\n+$/, '\n');
}

function relative(file) {
  return path.relative(process.cwd(), file) || file;
}

function checkBaseline(file, markdown, incomplete) {
  if (!fs.existsSync(file)) {
    console.error(`missing ${relative(file)}; run npm run gaps:update`);
    return false;
  }
  const results = compareSections(fs.readFileSync(file, 'utf8'), markdown, incomplete);
  let ok = true;
  for (const result of results) {
    const title = result.title || '(preamble)';
    if (result.status === 'ok') {
      console.log(`ok ${title}`);
    } else if (result.status === 'skipped') {
      console.log(`skip ${title}: ${result.reason}`);
    } else {
      ok = false;
      console.log(`${result.status.toUpperCase()} ${title}`);
      for (const line of (result.diff || []).slice(0, 40)) console.log(`    ${line}`);
    }
  }
  if (!ok) console.error(`${relative(file)} is stale; run npm run gaps:update and review the diff`);
  return ok;
}

function writeBaseline(file, markdown, incomplete) {
  const previous = fs.existsSync(file) ? fs.readFileSync(file, 'utf8') : null;
  const text = mergeSections(previous, markdown, incomplete);
  for (const [title, reason] of incomplete) {
    console.error(`kept the committed "${title}" (${reason})`);
  }
  fs.writeFileSync(file, text);
  console.error(`wrote ${relative(file)}`);
}

function buildReport(options) {
  return {
    generatedAt: new Date().toISOString(),
    oracle: windowsOracle(),
    l5: l5Comparison(options.l5),
    symbols: symbolInventory(options),
    wiring: runtimeWiring(),
    examples: exampleCoverage(options.examples),
  };
}

function main() {
  let options;
  try {
    options = parseArgs(process.argv.slice(2));
  } catch (error) {
    console.error(String(error.message || error));
    process.exit(2);
  }
  const report = buildReport(options);
  if (options.check || options.write) {
    const markdown = renderMarkdown(report);
    const incomplete = incompleteSections(report);
    if (options.check) process.exit(checkBaseline(options.check, markdown, incomplete) ? 0 : 1);
    try {
      writeBaseline(options.write, markdown, incomplete);
    } catch (error) {
      console.error(String(error.message || error));
      process.exit(1);
    }
    return;
  }
  const text = options.json ? JSON.stringify(report, null, 2) : renderMarkdown(report);
  if (options.out) {
    fs.writeFileSync(options.out, text + '\n');
    console.error(`wrote ${options.out}`);
  } else {
    process.stdout.write(text + '\n');
  }
}

if (require.main === module) main();

module.exports = {
  SECTION,
  compareSections,
  incompleteSections,
  mergeSections,
  renderMarkdown,
  splitSections,
};
