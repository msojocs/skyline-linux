// All mutable bootstrap state.  Installers destructure the collections they
// use and access the reassigned scalars as `state.<name>`; __skylineDebug
// exposes a read-only view of the same object.
function createBootstrapState() {
  return {
    // -- shell ----------------------------------------------------------------
    // CREATE_WINDOW_RESPONSE messages held until the render context is ready.
    heldWindowResponses: [],
    renderContextPolling: false,
    // window id -> { callback, lastPresent } for the pageframe frame pump.
    rasterizedCallbacks: new Map(),

    // -- live SkylineGlobal bridge --------------------------------------------
    nextBridgeTag: 0,
    opsByWindow: new Map(),
    jsValues: new Map(),
    nextJsValueId: 0,
    // compileStyleSheet(path) -> id; appendCompiledStyleSheet(scope, id) replays
    // the raw WXSS through the native CSS parser when the resource loader can
    // return text.
    compiledStyleSheets: new Map(),
    nextStyleSheetId: 0,
    // Logical window size per window id, captured from createWindow.  Selector
    // queries resolve the viewport rect from the backend context's
    // clientWidth/clientHeight.
    windowSizes: new Map(),
    // PageContexts until release().  Once a context rendered, its incremental
    // DOM mutations (setData -> class/style/attribute updates) wake the
    // scheduler's `liveFlush` task.
    liveContexts: new Set(),

    // -- gesture handlers -----------------------------------------------------
    gestureHandlers: new Map(), // handlerTag -> entry
    gestureHandlersByNode: new Map(), // node viewTag -> entry
    activeGesture: null,
    longPressTimer: null,
    lastTap: null,

    // -- worklets -------------------------------------------------------------
    // `${eventName}-${viewTag}` -> worklet handler (see workletStub).
    workletEventHandlers: new Map(),
    workletMappers: new Map(),
    nextWorkletMapperId: 1,

    // -- event registries -----------------------------------------------------
    // Scroll event callbacks registered by the builtin scroll-view component.
    // The keys are backend view tags; native scroll events carry the same tag.
    scrollEventCallbacks: new Map(),
    scrollStartEventCallbacks: new Map(),
    scrollEndEventCallbacks: new Map(),
    // Swiper's `onScrollEvent` carries a single translate-pixel value (and its
    // worklet name is `onTransition`), unlike scroll-view's six-value callback.
    swiperScrollEventCallbacks: new Map(),
    // Last reported offset per scroll view (selector-query `getScrollOffset`).
    scrollOffsets: new Map(),
    // Picker/input events for CDP inspection and regression tests.
    pickerEvents: [],
    inputEvents: [],
    intersectionEvents: [],
    selectionEvents: [],
    refresherEvents: [],
    navigateBackIntercepts: [],
    // D10: accessibility / automation events reported by the native runtime.
    accessibilityEvents: [],
    snapshotEvents: [],
    userGestureEvents: [],
    // `<share-element>` hero frame callbacks (native HandleHeroOnFrame).
    heroFrameEvents: [],
    // Backend elements for share-element components; used to recover WXML props
    // that glass-easel observers saw before the backend element existed.
    heroElements: new Map(),
    heroAttributeSignature: new WeakMap(),
    // Refresher callbacks registered by the builtin scroll-view component.
    refresherPullingCallbacks: new Map(),
    refresherWillRefreshCallbacks: new Map(),
    refresherRefreshCallbacks: new Map(),
    refresherRestoreCallbacks: new Map(),
    refresherAbortCallbacks: new Map(),
    refresherStatusCallbacks: new Map(),
    // list-builder / grid-builder item callbacks (`onBuildChild` /
    // `onDisposeChild`): the native builder asks JS for the item subtree of an
    // index and reports the items Flutter disposed.
    builderBuildChildCallbacks: new Map(),
    builderDisposeChildCallbacks: new Map(),
    builderEvents: [],
    nextIntersectionId: 0,
    // All mirrored backend elements by view tag (native events carry the tag).
    bridgeElements: new Map(),

    // -- page contexts and DOM touch dispatch ---------------------------------
    runtimeTouchCallbacks: [],
    runtimeMouseCallbacks: [],
    runtimeTransitionCallbacks: [],
    runtimeTriggerEventCallbacks: [],
    attachedRoots: new Map(),
    // App-bar overlay roots per window.  They paint above the page stack, so the
    // hit test must visit them first and fall through to the page when the
    // collapsed bar does not cover the point.
    appBarRoots: new Map(),
    // Attached roots in page-stack order (skyline keeps covered pages alive
    // while navigateTo pushes a new route).  navigateBack restores the previous
    // root here as well so the JS hit test follows the visible page.
    attachedRootStack: new Map(),
    detachedPortals: new Map(),
    lastTouchPoint: new Map(),

    // -- native scroll / widget events ----------------------------------------
    mirrorEventFailures: 0,

    // -- console notice filter ------------------------------------------------
    suppressedNativeViewNotice: false,
    consoleNoticeFilterLogged: false,
  };
}
