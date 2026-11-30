'use strict';

// Static analysis of the bootstrap parts for test/source-manifest.test.js.
// It needs Node's bundled acorn, so it runs in a child process started with
// `--expose-internals` and prints a JSON report:
//
//   node --expose-internals test/lib/bootstrap-analysis.js
//
// For every part: its top-level statements, the identifiers it reads from the
// enclosing scope (other parts' functions or globals), the `api.<name>` and
// `state.<name>` members it uses, what it passes to `ctx.provide`, and the
// names it destructures from `ctx`/`state`, and the lines of its empty catch
// handlers (`catch {}` blocks with no statements and `.catch(() => {})`
// callbacks).  The state and context keys are
// read from the object literals createBootstrapState() and
// createBootstrapContext() return.

const acorn = require('internal/deps/acorn/acorn/dist/acorn');
const walk = require('internal/deps/acorn/acorn-walk/dist/walk');
const { loadBootstrapParts } = require('./bootstrap-source');

function patternNames(pattern, out) {
  if (!pattern) return out;
  switch (pattern.type) {
    case 'Identifier': out.add(pattern.name); break;
    case 'ObjectPattern':
      pattern.properties.forEach((p) => patternNames(p.value || p.argument, out));
      break;
    case 'ArrayPattern': pattern.elements.forEach((e) => patternNames(e, out)); break;
    case 'RestElement': patternNames(pattern.argument, out); break;
    case 'AssignmentPattern': patternNames(pattern.left, out); break;
    default: break;
  }
  return out;
}

function blockNames(statements, out) {
  for (const s of statements) {
    if (s.type === 'VariableDeclaration') {
      s.declarations.forEach((d) => patternNames(d.id, out));
    } else if ((s.type === 'FunctionDeclaration' || s.type === 'ClassDeclaration') && s.id) {
      out.add(s.id.name);
    }
  }
  return out;
}

function varNames(body, out) {
  walk.recursive(body, null, {
    Function() {},
    VariableDeclaration(node, st, c) {
      if (node.kind === 'var') node.declarations.forEach((d) => patternNames(d.id, out));
      node.declarations.forEach((d) => d.init && c(d.init, st));
    },
  });
  return out;
}

const boundCache = new WeakMap();
// Names a scope-creating node binds for the code nested inside it.
function bound(node) {
  if (boundCache.has(node)) return boundCache.get(node);
  const out = new Set();
  switch (node.type) {
    case 'FunctionDeclaration':
    case 'FunctionExpression':
    case 'ArrowFunctionExpression':
      if (node.type === 'FunctionExpression' && node.id) out.add(node.id.name);
      if (node.type !== 'ArrowFunctionExpression') out.add('arguments');
      node.params.forEach((p) => patternNames(p, out));
      if (node.body.type === 'BlockStatement') varNames(node.body, out);
      break;
    case 'Program':
    case 'BlockStatement':
    case 'StaticBlock':
      blockNames(node.body, out);
      break;
    case 'SwitchStatement':
      node.cases.forEach((c) => blockNames(c.consequent, out));
      break;
    case 'ForStatement':
      if (node.init && node.init.type === 'VariableDeclaration') blockNames([node.init], out);
      break;
    case 'ForInStatement':
    case 'ForOfStatement':
      if (node.left.type === 'VariableDeclaration') blockNames([node.left], out);
      break;
    case 'CatchClause':
      patternNames(node.param, out);
      break;
    case 'ClassDeclaration':
    case 'ClassExpression':
      if (node.id) out.add(node.id.name);
      break;
    default: break;
  }
  boundCache.set(node, out);
  return out;
}

// The innermost ancestor (below `ancestors[0]`) that binds `name`.
function binder(ancestors, name) {
  for (let i = ancestors.length - 2; i >= 0; i -= 1) {
    if (bound(ancestors[i]).has(name)) return ancestors[i];
  }
  return null;
}

// Keys of the object literal returned by the top-level function `name`.
function returnedKeys(parts, name) {
  for (const part of parts) {
    const ast = acorn.parse(part.text, { ecmaVersion: 'latest', sourceType: 'script' });
    const fn = ast.body.find((s) => s.type === 'FunctionDeclaration' && s.id.name === name);
    if (!fn) continue;
    let keys = [];
    walk.recursive(fn.body, null, {
      Function() {},
      ReturnStatement(node) {
        if (node.argument && node.argument.type === 'ObjectExpression') {
          keys = node.argument.properties.map((p) => p.key.name);
        }
      },
    });
    return keys;
  }
  return [];
}

function analyzePart(part) {
  const ast = acorn.parse(part.text, {
    ecmaVersion: 'latest', sourceType: 'script', locations: true,
  });
  const topLevel = ast.body.map((s) => ({
    type: s.type,
    name: s.id ? s.id.name : null,
  }));
  const free = new Set();
  const apiNames = new Set();
  const stateNames = new Set();
  const provided = [];
  const destructured = []; // { name, from, line }
  const used = new Set(); // destructured names that are referenced
  const emptyCatches = [];

  // Bindings destructured from `ctx` / `state` (`const { a } = state;`).
  walk.simple(ast, {
    VariableDeclarator(node) {
      if (node.id.type !== 'ObjectPattern' || !node.init) return;
      if (node.init.type !== 'Identifier' || !/^(ctx|state)$/.test(node.init.name)) return;
      for (const name of patternNames(node.id, new Set())) {
        destructured.push({ name, from: node.init.name, line: node.loc.start.line });
      }
    },
  });

  const declIds = new Set();
  walk.full(ast, (node) => {
    if ((node.type === 'FunctionDeclaration' || node.type === 'FunctionExpression' ||
         node.type === 'ClassDeclaration' || node.type === 'ClassExpression') && node.id) {
      declIds.add(node.id);
    }
    if (node.type === 'VariableDeclarator' || node.type === 'CatchClause' ||
        /Function/.test(node.type)) {
      const patterns = node.type === 'VariableDeclarator' ? [node.id]
        : node.type === 'CatchClause' ? [node.param] : node.params;
      for (const pattern of patterns) {
        if (!pattern) continue;
        walk.full(pattern, (n) => {
          if (n.type === 'Identifier') declIds.add(n);
        }, undefined, undefined, 'Pattern');
      }
    }
  });
  // Default values inside patterns are references, not bindings.
  walk.full(ast, (node) => {
    if (node.type === 'AssignmentPattern') {
      walk.full(node.right, (n) => { if (n.type === 'Identifier') declIds.delete(n); });
    }
    if (node.type === 'Property' && node.computed && node.key.type === 'Identifier') {
      declIds.delete(node.key);
    }
  });

  walk.simple(ast, {
    CatchClause(node) {
      if (node.body.body.length === 0) emptyCatches.push(node.loc.start.line);
    },
    CallExpression(node) {
      const handler = node.arguments[0];
      if (node.callee.type === 'MemberExpression' && !node.callee.computed &&
          node.callee.property.name === 'catch' && handler &&
          /Function/.test(handler.type) && handler.body.type === 'BlockStatement' &&
          handler.body.body.length === 0) {
        emptyCatches.push(node.loc.start.line);
      }
    },
  });

  walk.fullAncestor(ast, (node, _st, ancestors) => {
    if (node.type === 'MemberExpression' && !node.computed &&
        node.object.type === 'Identifier') {
      if (node.object.name === 'api') apiNames.add(node.property.name);
      if (node.object.name === 'state') stateNames.add(node.property.name);
    }
    if (node.type === 'CallExpression' && node.callee.type === 'MemberExpression' &&
        node.callee.object.type === 'Identifier' && node.callee.object.name === 'ctx' &&
        node.callee.property.name === 'provide' && node.arguments[0] &&
        node.arguments[0].type === 'ObjectExpression') {
      for (const p of node.arguments[0].properties) provided.push(p.key.name);
    }
    if (node.type !== 'Identifier' || declIds.has(node)) return;
    const scope = binder(ancestors, node.name);
    if (!scope) {
      free.add(node.name);
      return;
    }
    const entry = destructured.find((d) => d.name === node.name);
    if (entry) used.add(node.name);
  });

  return {
    name: part.name,
    topLevel,
    free: [...free].sort(),
    api: [...apiNames].sort(),
    state: [...stateNames].sort(),
    provided,
    destructured: destructured.map((d) => ({ name: d.name, from: d.from })),
    unusedDestructured: destructured
      .filter((d) => !used.has(d.name))
      .map((d) => `${d.name} (from ${d.from}, line ${d.line})`),
    emptyCatches: emptyCatches.sort((a, b) => a - b),
  };
}

function analyzeBootstrap() {
  const parts = loadBootstrapParts();
  return {
    stateKeys: returnedKeys(parts, 'createBootstrapState'),
    contextKeys: returnedKeys(parts, 'createBootstrapContext'),
    parts: parts.map(analyzePart),
  };
}

if (require.main === module) {
  process.stdout.write(JSON.stringify(analyzeBootstrap()));
}

module.exports = { analyzeBootstrap };
