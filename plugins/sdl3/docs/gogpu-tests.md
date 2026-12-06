# The gogpu plugin's tests, ported

The bar for "done" of [sdl3](design.md#testing) and
[wgpunative](../../wgpunative/docs/design.md#testing) is the gogpu plugin's
behaviour tests, ported to a kernel with them
([testing](https://github.com/dvoyni/cog/issues/1223),
[ported](https://github.com/dvoyni/cog/issues/1250)). Each test of
`plugins/gogpu/*_test.go` is listed below by name, with the test of `sdl3` or
`wgpunative` that covers its behaviour, or the documented limit in its place
and why. A window or input test is `platformtest`'s, the shared suite every
window plugin runs ([the suite](https://github.com/dvoyni/cog/issues/1267)),
which sdl3 runs through its `Driver` as `TestPlatformSuite`, each test a
subtest named as listed; it runs in the suite's harness of platform, input
and sdl3.
A test of `sdl3` runs in its own harness of the same; a test of `wgpunative`
that opens windows runs in its harness with sdl3, input listed before it.

## Where each test runs

Most tests run wherever there is a display and an adapter, and skip, saying
why, where there is none. These need more:

- **The focus** (platformtest's
  `ALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta`,
  `ACursorModeInForceFollowsTheFocus` and
  `EachWindowShownAsItOpensIsRaisedAndTakesTheFocus`): they skip where
  the system gives these windows no focus, as Windows to a test process in
  the background and Wayland's compositors to every one of them.
- **Leaving fullscreen:** platformtest's test skips on Wayland, where a window
  leaves fullscreen only at its next drawn frame, and wgpunative's, whose
  window draws every beat, runs there alone. platformtest's also skips on an X server
  with no window manager, such as a bare Xvfb, since nothing there applies
  fullscreen; under WSLg's X11 it runs.
- **A software adapter** (wgpunative's
  `TestForceFallbackAdapterStartsOnTheSoftwareAdapter`,
  `TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter`, the software
  half of `TestEachCaptureHoldsTheColourItsFrameClearedTo`): WARP on Windows
  and lavapipe on Linux; Metal has none.
- **A hardware adapter** (wgpunative's
  `TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter`,
  `TestAFramesSubmitIsSeenFinishedByALaterPoll`): they skip where the only
  adapter is a CPU one, as lavapipe under WSL.
- **A device loss** (wgpunative's
  `TestAfterADeviceLossGfxRecoversAndDrawsAgainWithItsHandlesKept`): Vulkan's
  loss layer on Linux x64, and DX12's `RemoveDevice` on WARP on Windows;
  Metal reports no loss.
- **A real minimize** (wgpunative's
  `TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored`): Windows
  alone; platformtest's test of the same subject pushes the minimize on every
  system.
- **A layout switch** (platformtest's
  `LabelsFollowTheLayoutBeforeAndAfterASwitch`): Windows, and Linux on an
  Xvfb of the test's own, which sdl3's
  `TestLabelsFollowTheLayoutOnAnXServerOfItsOwn` starts to run it on; macOS's
  switches cannot be driven unattended.
- **An allocation count** (platformtest's `TheIdlePumpAllocatesNothing` and
  `APumpThroughABurstOfInputAllocatesNothing`, which gogpu had no
  counterpart of): checked without `-race`, whose runtime allocates on its
  own; under it they pump and count nothing.

## plugin_test.go

| gogpu's test | Counterpart, or the limit in its place |
|---|---|
| `TestTheDeviceIsGogpusOnItsAdapter` | wgpunative's `TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter` |
| `TestTheAdaptersBackendAndDeviceTypeAreGputypesNumberedAsGfxs` | wgpunative's `TestEachAdaptersBackendAndTypeIsGfxsOfTheSameName`: wgpu-native numbers its backends and adapter types otherwise than gfx, so the table converting them is checked, not a numbering. |
| `TestConfigBackendPicksTheBackend` | wgpunative's test of the same name, Vulkan and DX12 on Windows. |
| `TestGLIsNeverChosen` | wgpunative's `TestGLAndSoftwareAreNeverChosen` |
| `TestTheKernelQuitsCleanly` | wgpunative's `TestTheKernelQuitsCleanlyAndSpawnsAgain`, and platformtest's `AKernelQuitsWithAWindowOpenAndTheNextOpensOneAgain` |
| `TestTheURLSocketIsBoundOnDesktop` | platformtest's `TheURLSocketIsBoundOnDesktop`: sdl3 binds platform's URL socket over `libs/desktop`, as gogpu does. |
| `TestShadersArePreprocessedByLibsShader` | wgpunative's test of the same name. |
| `TestForceFallbackAdapterSpawnsOnTheSoftwareAdapter` | wgpunative's `TestForceFallbackAdapterStartsOnTheSoftwareAdapter`. Limit: Metal has no software adapter (wgpunative's design, *Documented limits*), so it skips on macOS. |
| `TestAMachineWithNoHardwareAdapterSpawnsOnTheSoftwareAdapter` | wgpunative's `TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter`, with the same limit on macOS. |
| `TestConfigHardwareAdapterOnlyFailsSpawnOnAMachineWithNoHardwareAdapter` | wgpunative's test of the same name, and `TestConfigHardwareAdapterOnlyFailsSpawnWhereTheOnlyAdapterIsACPUOne` |
| `TestALimitBeyondTheAdaptersFailsSpawnNamingIt` | wgpunative's test of the same name. |
| `TestWindowsOpenAndCloseThroughTheWindowManager` | platformtest's `WindowsOpenAndCloseThroughTheWindowManager` |
| `TestAnOpenedWindowNamesItsWindowSystemAlone` | platformtest's `AnOpenedWindowsNativeHandleIsItsWindowSystems`: sdl3 names the display and the window too, and the window system of the driver SDL picked; sdl3's `TestAnOpenedWindowsNativeWindowIsACAMetalLayerOnMacOS` checks the Metal view's layer it names on macOS. |
| `TestAShownWindowsMonitorBecomesKnown` | platformtest's `AWindowsMonitorIsKnownAsItOpens` |
| `TestWhatAWindowHadYetToReportGoesWithItsClose` | platformtest's `WhatAWindowHadYetToReportGoesWithItsClose` |
| `TestAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt` | platformtest's test of the same name, for the window the application closes. gogpu's other case, a window closed by itself, has no counterpart: on the desktop SDL closes no window by itself, and the user's close is a request (platformtest's `TheUsersCloseIsReportedAndKeepsTheWindow`). |
| `TestInputIsNotKeptUntilProcessInputFirstRuns` | platformtest's test of the same name. |
| `TestTheUsersCloseIsReportedAndKeepsTheWindow` | platformtest's `TheUsersCloseIsReportedAndKeepsTheWindow` |
| `TestTheApplicationsSuspendAndResumeArePublishedInOrderWithTheWindowChanges` | Limit: no desktop suspends an application; SDL sends its background and foreground events on phones alone, which are the Android and iOS maps' (sdl3's design, *Out of scope*). |
| `TestThePointerIsFollowedAcrossTwoWindows` | platformtest's test of the same name. |
| `TestALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta` | platformtest's test of the same name, which needs the focus. |
| `TestAButtonIsPressedAndReleasedWhereThePointerIs` | platformtest's `AButtonIsPressedAndReleasedWhereThePointerIsWithTheModifiersInForce` and `EachButtonIsTheMousesKeyOfItsPlace`, and sdl3's `TestAnSDLButtonNoKeyNamesReportsNothing`: SDL's buttons carry no modifiers, so sdl3 gives them the last key's. |
| `TestTheFirstFingerDrivesThePointerAndAnotherIsIgnored` | sdl3's `TestTouchAndAPenDriveTheMouse`. Limit: touch drives the mouse, with no pointer kind (sdl3's design, *Documented limits*), SDL making the mouse up from the first finger alone. |
| `TestACancelledStylusReleasesMadeUpAndLeavesAndAMouseIsAMouseAfter` | sdl3's `TestTouchAndAPenDriveTheMouse`, with the same limit: a pen drives the mouse throughout, so the pointer is a mouse after it as before. |
| `TestEachKeyIsReportedAsCogsKeyOfTheSameName` | platformtest's `EachKeyIsReportedByItsPlace` and `EachModifierIsReportedWithTheKeys`, and sdl3's `TestEachScancodeIsReportedAsTheKeyOfItsPlace` for SDL's numbering of the places. |
| `TestAKeyPressedAgainWhileHeldIsARepeat` | platformtest's test of the same name. |
| `TestAndroidsBackIsKeyBrowserBack` | sdl3's `TestEachScancodeIsReportedAsTheKeyOfItsPlace`, where SDL's `AC_BACK`, 282, is `KeyBrowserBack`. |
| `TestAKeyHeldAtAFocusLossIsPressedAfreshAfterIt` | platformtest's test of the same name. |
| `TestAKeyThatGoesDownInTheRunThatLosesTheFocusIsReleased` | platformtest's `AKeyThatGoesDownInThePumpThatLosesTheFocusIsReleased` |
| `TestEveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot` | platformtest's test of the same name. |
| `TestALayoutChangeIsPublishedInOrderWithTheKeys` | platformtest's `LabelsFollowTheLayoutBeforeAndAfterASwitch`, a real switch published between a key's press and its release, and sdl3's `TestSDLsKeymapChangeIsPublishedInOrderWithTheKeys`, SDL's keymap change pushed, on every system. Limit: macOS's switches cannot be driven unattended, and it reports one at the next key press (sdl3's design, *Documented limits*). |
| `TestTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys` | platformtest's test of the same name, and `CommittedTextIsPublishedCharacterByCharacter` |
| `TestAWheelScrollsInLinesAndATouchpadInPointsWhereThePointerWasAndWithTheModifiersHeld` | platformtest's `AWheelScrollsInLinesWhereThePointerIsWithTheModifiersInForce`. Limit: scrolls are in lines, a touchpad's in fractions of one (sdl3's design, *Documented limits*). |
| `TestConfigMainWindowOpensAtStart` | platformtest's `ConfigMainWindowOpensAtStart` |
| `TestAShownWindowGetsAFramebufferAgainAfterEachPresent` | wgpunative's test of the same name. |
| `TestAHiddenWindowIsSkipped` | wgpunative's test of the same name. |
| `TestShowingAWindowReachesTheOneItNames` | wgpunative's test of the same name, and platformtest's `AWindowIsShownAndHiddenAsAsked` |
| `TestResizingOneOfTwoWindowsChangesItsSizesAloneAndItsSurfaceAtItsNextFrame` | wgpunative's test of the same name, and platformtest's `AResizeIsReportedInWindowSpaceForTheWindowResizedAlone` |
| `TestFocusMovesBetweenTwoWindows` | platformtest's `FocusMovesBetweenTwoWindows`, and `EachWindowShownAsItOpensIsRaisedAndTakesTheFocus` for the system's own focus. |
| `TestALockedCursorReadsNormalWhileItsWindowLacksTheFocusAndLockedAfter` | platformtest's `ACursorModeInForceFollowsTheFocus`, which needs the focus, and `ACursorModeReadsNormalInAWindowWithoutTheFocus` |
| `TestTheCursorsShapeAndHidingReachAWindowWithoutAnError` | platformtest's `EveryCursorShapeIsShownAsAsked` and `EachWindowsCursorIsShownAsThePointerEntersIt` |
| `TestTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged` | platformtest's `TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged`: sdl3 drops the motion SDL queues for a warp (sdl3's design, *Windows*), so the move is read as platform's applied position, not the pointer's. |
| `TestEachFrameClearsAShownWindowToThePassColor` | wgpunative's `TestEachCaptureHoldsTheColourItsFrameClearedTo`, which reads the cleared pixels back through gfx's capture. |
| `TestAFramesSubmitIsSeenFinishedByALaterPoll` | wgpunative's test of the same name, skipping on a CPU adapter, and `TestASubmittedCommandBuffersIndexIsAnsweredByPollOnceFinished` |
| `TestTheSoftwareAdapterClearsAWindow` | wgpunative's `TestEachCaptureHoldsTheColourItsFrameClearedTo`, its software half, with Metal's limit above. |
| `TestEachCaptureHoldsTheColourItsFrameClearedTo` | wgpunative's test of the same name. |
| `TestAStandaloneEncoderFinishesAndSubmits` | wgpunative's test of the same name. |
| `TestARenderPassOnAViewHoldingNothingFailsFinish` | wgpunative's `TestWhatWgpuNativeAbortsOnFailsFinishInstead`, its render pass on the zero view. |
| `TestBytesWrittenToABufferAreReadBackThroughItsMap` | wgpunative's test of the same name. |
| `TestAReleasedBuffersIndexHoldsTheNextBuffer` | wgpunative's test of the same name. |
| `TestATextureWrittenAndClearedThroughItsViewSubmits` | wgpunative's test of the same name. |
| `TestAReleasedTexturesIndexHoldsTheNextTexture` | wgpunative's test of the same name. |
| `TestASamplerIsCreatedAsDescribed` | wgpunative's `TestASamplerIsCreatedAsDescribedAndAnInvalidOneLogged`. Limit: validation errors are logged, not answered (wgpunative's design, *Documented limits*). |
| `TestAShaderModuleIsCreatedFromValidWGSL` | wgpunative's test of the same name. |
| `TestInvalidWGSLAnswersAnErrorNamingTheProblem` | wgpunative's `TestInvalidWGSLAnswersNagasErrorNamingTheProblemAndLogsNothing` |
| `TestABindGroupIsCreatedOverItsLayoutAndThePipelineLayoutHoldingIt` | wgpunative's test of the same name. |
| `TestABufferBoundWithoutTheUsageItsLayoutNeedsAnswersAnError` | wgpunative's `TestABufferBoundWithoutTheUsageItsLayoutNeedsIsLogged`, with the limit of validation errors logged. |
| `TestATriangleIsDrawnIntoAShownWindow` | wgpunative's `TestAKnownSceneOnTheFallbackAdapterMatchesItsExpectedImageThroughRequestCapture`, which draws triangles into a shown window and checks every pixel. |
| `TestEachDrawSamplesATextureAsWritten` | wgpunative's test of the same name. |
| `TestATextureDrawnIntoIsSampledAsDrawnByTheNextPass` | wgpunative's test of the same name. |
| `TestEachDispatchWritesABufferReadBackThroughACopy` | wgpunative's test of the same name. |
| `TestEachCopyIntoATextureReadsBackTheTexelsCopied` | wgpunative's test of the same name. |
| `TestAClearedRangeOfABufferReadsBackAsZeroes` | wgpunative's test of the same name. |
| `TestEachPassStateReachesTheDrawAfterIt` | wgpunative's test of the same name. |
| `TestAPipelineOfAZeroLayoutRunsOverTheLayoutsReflected` | wgpunative's test of the same name. |
| `TestAnF32TextureIsReflectedFilterableOnlyWhenSampled` | wgpunative's test of the same name. |
| `TestEachBindingIsReflectedAsTheEntryWebGPUsAutoLayoutHolds` | wgpunative's `TestAComputePipelineIsCreatedOverTheLayoutReflectedAndOverGogpusExplicitOne` and `TestTheLayoutsReflectedAreTheGogpuPluginsForItsShaders` |
| `TestEveryBindingAModuleDeclaresIsAnsweredByNameWithTheEntryPointsThatUseIt` | wgpunative's test of the same name. |
| `TestEveryEntryPointAModuleDeclaresIsAnsweredWithItsStage` | wgpunative's test of the same name. |
| `TestAVertexEntryPointsInputsAreAnsweredByNameOrAsTheOnlyOne` | wgpunative's test of the same name. |
| `TestABindingBothStagesUseIsVisibleToBoth` | wgpunative's `TestARenderPipelineIsCreatedOverAnExplicitLayoutAndOverTheOneReflected`, and `TestTheLayoutsReflectedAreTheGogpuPluginsForItsShaders` for the visibility reflected. |
| `TestAnEmptyEntryPointIsTheModulesOneOfItsStage` | wgpunative's test of the same name. |
| `TestAPipelinesVertexBuffersAreCheckedAgainstTheInputsReflected` | wgpunative's test of the same name. |
| `TestAPassCommandOnAHandleHoldingNothingFailsFinishNamingIt` | wgpunative's `TestWhatWgpuNativeAbortsOnFailsFinishInstead`, its copy from the zero buffer and its zero bind group. |
| `TestADeviceLossIsGfxsAndAnotherErrorIsAnsweredAsItIs` | wgpunative's `TestEveryResourceCallOfALostDeviceAnswersErrDeviceLost` and `TestAfterADeviceLossGfxRecoversAndDrawsAgainWithItsHandlesKept`. Limits: Metal reports no device loss, and a DX12 removal may go unreported until a resource's creation (wgpunative's design, *Documented limits*). |
| `TestAnOutdatedOrLostSurfaceAtPresentIsAStatusAndAnotherErrorIsAnswered` | wgpunative's `TestEachAcquireStatusIsGfxsOfTheSameNameAndOccludedATimeoutWithNoError`: present drops Outdated and Lost, which the next acquire reports (wgpunative's design, *Surfaces*). |
| `TestAnOutdatedLostOrLateSurfaceAtAcquireIsAStatusAndAnotherErrorIsAnswered` | wgpunative's `TestEachAcquireStatusIsGfxsOfTheSameNameAndOccludedATimeoutWithNoError` |

## The other files

| gogpu's test | Counterpart, or the limit in its place |
|---|---|
| `TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored` (`minimize_windows_test.go`) | wgpunative's test of the same name, on Windows, and platformtest's `AMinimizedWindowIsZeroSizedUntilRestored` on every system. Limit: Wayland tells a window no minimize (sdl3's design, *Documented limits*). |
| `TestTheOnScreenKeyboardIsGogpusAndOpensNoneOnADesktop` (`onscreenkeyboard_test.go`) | platformtest's `TheOnScreenKeyboardOpensNoneOnADesktop`: sdl3 binds no on-screen keyboard, and platform answers one of none bound alike. Which plugin opens it on a phone is the Android map's question (sdl3's design, *Input*). |
| `TestTheOnScreenKeyboardIsCalledFromAnyThreadWhileWindowsOpenAndClose` (`onscreenkeyboard_test.go`) | None needed: sdl3 binds no on-screen keyboard to share its windows with other threads, and platform's, with none bound, touches no window. |
| `TestADesktopWindowsSafeAreaIsTheWholeWindow` (`insets_test.go`) | platformtest's `ADesktopWindowsSafeAreaIsTheWholeWindow` |
| `TestTheCutoutAndTheVisibleBarsAreLeftOutOfTheSafeAreaWhereverTheNotchTurns` (`insets_test.go`) | Limit: a phone's cutout and system bars; no desktop covers a window with either, and Android is its own map (sdl3's design, *Out of scope*). |
| `TestTheKeyboardsInsetsAreItsCoveredAreaAndLeaveTheSafeArea` (`insets_test.go`) | Limit: a phone's on-screen keyboard, which no desktop shows; Android's map. |
| `TestThePluginBuildsForAndroid` (`androidbuild_test.go`) | Limit: sdl3 and wgpunative are desktop plugins, built for Windows, Linux and macOS on amd64 and arm64 alone, which their rules check with `go vet` for each target; Android is its own map. |
| `TestACapturedFrameOfAnRGBA8UnormSurfaceIsDrawnOntoItTexelForTexel` (`offscreentexture_test.go`) | gogpu's own offscreen texture, which wgpunative has none of: it captures the surface's frame itself, configured as a copy source (wgpunative's design, *Surfaces*). wgpunative's `TestEachCaptureHoldsTheColourItsFrameClearedTo` checks that red stays red and blue blue through it. |
