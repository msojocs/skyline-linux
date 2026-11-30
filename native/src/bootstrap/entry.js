'use strict';

// Embedded bootstrap: builds the JS-visible surface of the official module and
// forwards engine operations to the native addon object (globalThis.__skylineNative).
// It intentionally contains no `require`/`module` references because it runs via
// napi_run_script inside the addon's context.
//
// This file is a template.  CMake and test/lib/bootstrap-source.js replace the
// marker below with the files listed in parts.txt; each of them only declares
// top-level functions, which the IIFE keeps off the global object.
(() => {
/* @@BOOTSTRAP_PARTS@@ */
  runSkylineBootstrap(globalThis.__skylineNative);
})();
