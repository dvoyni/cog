# platformtest: coverage

The bar for "done" of the desktop's window plugin,
[host](../../../host/docs/design.md#testing), and of its
GPU partner, [wgpunative](../../../wgpunative/docs/design.md#testing), is the
behaviour tests of the gogpu plugin, cog's window and GPU plugin before them,
since removed, ported to a kernel with them
([testing](https://github.com/dvoyni/cog/issues/1223),
[ported](https://github.com/dvoyni/cog/issues/1250),
[the suite](https://github.com/dvoyni/cog/issues/1267)). Each of its tests,
in `plugins/gogpu/*_test.go` before its removal, is listed below by name,
with the test that covers its behaviour, or the documented limit in its place
and why:

- **platformtest's,** the shared suite every window plugin runs, which
  host runs through its `Driver` as `TestPlatformSuite`, each test
  a subtest named as listed, in the suite's harness of platform, input and
  host;
- **host's own,** for what only its systems' events show, in its
  own test package, its Android tests run on a device through
  `cogship -test` with the suite;
- **wgpunative's,** whose tests that open windows run in its harness with
  input and host listed before it, host picking the
  window system as a game's does.

## Where each test runs

Most tests run wherever there is a display and an adapter, and skip, saying
why, where there is none. These need more:

- **The focus** (platformtest's
  `ALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta`,
  `ACursorModeInForceFollowsTheFocus` and
  `EachWindowShownAsItOpensIsRaisedAndTakesTheFocus`): they skip where the
  system gives these windows no focus, as Windows may to a test process in
  the background, macOS to a bare binary it keeps behind others, X11 with no
  window manager, which may leave the focus with the pointer, and Wayland to
  a window that has drawn nothing, which it does not show.
- **Leaving fullscreen:** platformtest has no test of it: macOS animates a
  window out of fullscreen for as long as the machine's load makes it, which
  no test can wait out (cog#1354), and macOS has no test of it at all. host's
  own tests check it against Windows,
  `TestAWindowGoesFullscreenOverItsMonitorAndComesBackAtTheSizeAskedMeanwhile`,
  and an X server with a window manager,
  `TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhileOnTheServer`.
  wgpunative's `TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile`,
  whose window draws every beat, runs on Wayland alone, where a window leaves
  fullscreen only at its next drawn frame, over the window system host picks
  and over Wayland forced.
- **A minimize:** platformtest's `AMinimizedWindowIsZeroSizedUntilRestored`
  makes a real one on Windows, macOS and an X server with a window manager,
  as CI's openbox step runs, and skips on a bare X server and on Wayland,
  which tells none. wgpunative's
  `TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored`, drawn
  every beat, runs on Windows alone.
- **A layout switch** (platformtest's
  `LabelsFollowTheLayoutBeforeAndAfterASwitch`): Windows and macOS, where a
  German layout is installed to switch to; X11 on an Xvfb of the test's own,
  which host's `TestLabelsFollowTheLayoutOnAnXServerOfItsOwn`
  starts to run it on, since an X server's layout is every client's; and
  Wayland where the compositor sends a keymap, which headless weston's and
  Mutter's seats do not.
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
- **An allocation count** (platformtest's `TheIdlePumpAllocatesNothing` and
  `APumpThroughABurstOfInputAllocatesNothing`, which gogpu had no
  counterpart of): checked without `-race`, whose runtime allocates on its
  own; under it they pump and count nothing. The burst skips where the
  plugin's driver says its path still allocates, on Wayland and on macOS
  while a field is edited, until purego#562 is released (host's
  design, *Documented limits*). On Android it measures what the driver
  makes of the burst, the keys, a touch for the click and the text.
- **Android** (host's driver on the device, through `cogship -test`): the
  tests of one window run, its driver recording what it makes as Android's
  threads record what they tell host; those needing a second window, a size
  asked, a monitor, the cursor, a mouse, a minimize or a layout switch skip,
  naming the limit, as do those reading a title, the window shown or an
  input method's area, which Android has none of.

## plugin_test.go

| gogpu's test | Counterpart, or the limit in its place |
|---|---|
| `TestTheDeviceIsGogpusOnItsAdapter` | wgpunative's `TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter` |
| `TestTheAdaptersBackendAndDeviceTypeAreGputypesNumberedAsGfxs` | wgpunative's `TestEachAdaptersBackendAndTypeIsGfxsOfTheSameName`: wgpu-native numbers its backends and adapter types otherwise than gfx, so the table converting them is checked, not a numbering. |
| `TestConfigBackendPicksTheBackend` | wgpunative's test of the same name, Vulkan and DX12 on Windows. |
| `TestGLIsNeverChosen` | wgpunative's `TestGLAndSoftwareAreNeverChosen` |
| `TestTheKernelQuitsCleanly` | wgpunative's `TestTheKernelQuitsCleanlyAndSpawnsAgain`, and platformtest's `AKernelQuitsWithAWindowOpenAndTheNextOpensOneAgain` |
| `TestTheURLSocketIsBoundOnDesktop` | platformtest's `TheURLSocketIsBoundOnDesktop`: host binds platform's URL socket with the system's own command, as gogpu did. |
| `TestShadersArePreprocessedByLibsShader` | wgpunative's test of the same name. |
| `TestForceFallbackAdapterSpawnsOnTheSoftwareAdapter` | wgpunative's `TestForceFallbackAdapterStartsOnTheSoftwareAdapter`. Limit: Metal has no software adapter (wgpunative's design, *Documented limits*), so it skips on macOS. |
| `TestAMachineWithNoHardwareAdapterSpawnsOnTheSoftwareAdapter` | wgpunative's `TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter`, with the same limit on macOS. |
| `TestConfigHardwareAdapterOnlyFailsSpawnOnAMachineWithNoHardwareAdapter` | wgpunative's test of the same name, and `TestConfigHardwareAdapterOnlyFailsSpawnWhereTheOnlyAdapterIsACPUOne` |
| `TestALimitBeyondTheAdaptersFailsSpawnNamingIt` | wgpunative's test of the same name. |
| `TestWindowsOpenAndCloseThroughTheWindowManager` | platformtest's `WindowsOpenAndCloseThroughTheWindowManager` |
| `TestAnOpenedWindowNamesItsWindowSystemAlone` | platformtest's `AnOpenedWindowsNativeHandleIsItsWindowSystems`: host names the display and the window too, and the window system it picked at start. wgpunative's tests draw into what it names, the `CAMetalLayer` on macOS among them. |
| `TestAShownWindowsMonitorBecomesKnown` | platformtest's `AWindowsMonitorIsKnownAsItOpens` |
| `TestWhatAWindowHadYetToReportGoesWithItsClose` | platformtest's `WhatAWindowHadYetToReportGoesWithItsClose` |
| `TestAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt` | platformtest's test of the same name, for the window the application closes. gogpu's other case, a window closed by itself, has no counterpart in the suite: on the desktop the user's close is a request, which platform closes as the application would (platformtest's `TheUsersCloseClosesItsWindowAloneAndTheLastTerminates`), and the windows host reports closed by themselves, one another X11 client destroys or every window of a broken connection, are its own `TestAWindowAnotherClientDestroysIsReportedClosed`, `TestAnX11ConnectionThatBreaksReportsEveryWindowClosed` and `TestAWaylandConnectionThatBreaksReportsEveryWindowClosed`, with no key held. |
| `TestInputIsNotKeptUntilProcessInputFirstRuns` | platformtest's test of the same name. |
| `TestTheUsersCloseIsReportedAndKeepsTheWindow` | platformtest's `TheUsersCloseClosesItsWindowAloneAndTheLastTerminates`, for the request reported; the window it asks to close closes, as no handler cancels it |
| `TestTheApplicationsSuspendAndResumeArePublishedInOrderWithTheWindowChanges` | host's `TestTheApplicationsSuspendAndResumeComeInOrderWithTheWindowsSizes` on Android, run on the device. Limit: no desktop suspends an application, and iOS is its own map. |
| `TestThePointerIsFollowedAcrossTwoWindows` | platformtest's test of the same name. |
| `TestALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta` | platformtest's test of the same name, which needs the focus. |
| `TestAButtonIsPressedAndReleasedWhereThePointerIs` | platformtest's `AButtonIsPressedAndReleasedWhereThePointerIsWithTheModifiersInForce` and `EachButtonIsTheMousesKeyOfItsPlace` |
| `TestTheFirstFingerDrivesThePointerAndAnotherIsIgnored` | host's `TestATouchDrivesThePointerAsTouchInWindowSpace` on Android, run on the device; Android drops other fingers on its input thread, which no test drives. Limit: on the desktop touch drives the mouse, with no pointer kind (host's design, *Documented limits*), so no test makes a finger there. |
| `TestACancelledStylusReleasesMadeUpAndLeavesAndAMouseIsAMouseAfter` | host's `TestACancelledTouchIsItsLeaveAlone` on Android, run on the device. Limit: on the desktop a pen drives the mouse throughout, with no pointer kind, as touch does, so the pointer is a mouse after it as before. |
| `TestEachKeyIsReportedAsCogsKeyOfTheSameName` | platformtest's `EachKeyIsReportedByItsPlace` and `EachModifierIsReportedWithTheKeys`, and host's decoding of each system's codes, as its `TestAKeyIsDecodedByItsPlaceAsWindowsSendsIt` on Windows. |
| `TestAKeyPressedAgainWhileHeldIsARepeat` | platformtest's test of the same name. |
| `TestAndroidsBackIsKeyBrowserBack` | platformtest's `EachKeyIsReportedByItsPlace`, which makes `KeyBrowserBack` among every keyboard key where the system has a place for it, Android's driver on the device among them, and host's `TestBackIsKeyBrowserBack` on Android. |
| `TestAKeyHeldAtAFocusLossIsPressedAfreshAfterIt` | platformtest's test of the same name. |
| `TestAKeyThatGoesDownInTheRunThatLosesTheFocusIsReleased` | platformtest's `AKeyThatGoesDownInThePumpThatLosesTheFocusIsReleased` |
| `TestEveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot` | platformtest's test of the same name. |
| `TestALayoutChangeIsPublishedInOrderWithTheKeys` | platformtest's `LabelsFollowTheLayoutBeforeAndAfterASwitch`, a switch published between a key's press and its release, and host's `TestANewKeymapIsALayoutChangeWhereItsLabelsDiffer` on X11, `TestTheLayoutChangesAsTheKeymapOrItsLayoutChangesTheLabels` on Wayland and `TestALayoutChangeKeepingTheLabelsIsNotReported` on Windows. |
| `TestTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys` | platformtest's test of the same name, and `CommittedTextIsPublishedCharacterByCharacter` |
| `TestAWheelScrollsInLinesAndATouchpadInPointsWhereThePointerWasAndWithTheModifiersHeld` | platformtest's `AWheelScrollsInLinesWhereThePointerIsWithTheModifiersInForce`. Limit: scrolls are in lines, a touchpad's in fractions of one (host's design, *Documented limits*). |
| `TestConfigMainWindowOpensAtStart` | platformtest's `ConfigMainWindowOpensAtStart` |
| `TestAShownWindowGetsAFramebufferAgainAfterEachPresent` | wgpunative's test of the same name. |
| `TestAHiddenWindowIsSkipped` | wgpunative's test of the same name. |
| `TestShowingAWindowReachesTheOneItNames` | wgpunative's test of the same name, and platformtest's `AWindowIsShownAndHiddenAsAsked` |
| `TestResizingOneOfTwoWindowsChangesItsSizesAloneAndItsSurfaceAtItsNextFrame` | wgpunative's test of the same name, and platformtest's `AResizeIsReportedInWindowSpaceForTheWindowResizedAlone` |
| `TestFocusMovesBetweenTwoWindows` | platformtest's `FocusMovesBetweenTwoWindows`, and `EachWindowShownAsItOpensIsRaisedAndTakesTheFocus` for the system's own focus. |
| `TestALockedCursorReadsNormalWhileItsWindowLacksTheFocusAndLockedAfter` | platformtest's `ACursorModeInForceFollowsTheFocus`, which needs the focus, and `ACursorModeReadsNormalInAWindowWithoutTheFocus` |
| `TestTheCursorsShapeAndHidingReachAWindowWithoutAnError` | platformtest's `EveryCursorShapeIsShownAsAsked` and `EachWindowsCursorIsShownAsThePointerEntersIt` |
| `TestTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged` | platformtest's `TheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged`: host drops the motion a warp makes (its `TestTheMotionAWarpMakesIsDropped` on X11, `TestTheMotionAWaylandWarpMakesIsDropped` and `TestTheMotionQueuedBeforeAWarpIsDropped` on Windows), so the move is read as platform's applied position, not the pointer's. |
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
| `TestEachBindingIsReflectedAsTheEntryWebGPUsAutoLayoutHolds` | wgpunative's `TestAComputePipelineIsCreatedOverTheLayoutReflectedAndOverAnExplicitOne` and `TestTheLayoutsReflectedAreTheAutoLayoutsOfEachShader` |
| `TestEveryBindingAModuleDeclaresIsAnsweredByNameWithTheEntryPointsThatUseIt` | wgpunative's test of the same name. |
| `TestEveryEntryPointAModuleDeclaresIsAnsweredWithItsStage` | wgpunative's test of the same name. |
| `TestAVertexEntryPointsInputsAreAnsweredByNameOrAsTheOnlyOne` | wgpunative's test of the same name. |
| `TestABindingBothStagesUseIsVisibleToBoth` | wgpunative's `TestARenderPipelineIsCreatedOverAnExplicitLayoutAndOverTheOneReflected`, and `TestTheLayoutsReflectedAreTheAutoLayoutsOfEachShader` for the visibility reflected. |
| `TestAnEmptyEntryPointIsTheModulesOneOfItsStage` | wgpunative's test of the same name. |
| `TestAPipelinesVertexBuffersAreCheckedAgainstTheInputsReflected` | wgpunative's test of the same name. |
| `TestAPassCommandOnAHandleHoldingNothingFailsFinishNamingIt` | wgpunative's `TestWhatWgpuNativeAbortsOnFailsFinishInstead`, its copy from the zero buffer and its zero bind group. |
| `TestADeviceLossIsGfxsAndAnotherErrorIsAnsweredAsItIs` | wgpunative's `TestEveryResourceCallOfALostDeviceAnswersErrDeviceLost` and `TestAfterADeviceLossGfxRecoversAndDrawsAgainWithItsHandlesKept`. Limits: Metal reports no device loss, and a DX12 removal may go unreported until a resource's creation (wgpunative's design, *Documented limits*). |
| `TestAnOutdatedOrLostSurfaceAtPresentIsAStatusAndAnotherErrorIsAnswered` | wgpunative's `TestEachAcquireStatusIsGfxsOfTheSameNameAndOccludedATimeoutWithNoError`: present drops Outdated and Lost, which the next acquire reports (wgpunative's design, *Surfaces*). |
| `TestAnOutdatedLostOrLateSurfaceAtAcquireIsAStatusAndAnotherErrorIsAnswered` | wgpunative's `TestEachAcquireStatusIsGfxsOfTheSameNameAndOccludedATimeoutWithNoError` |

## The other files

| gogpu's test | Counterpart, or the limit in its place |
|---|---|
| `TestAMinimizedWindowIsZeroSizedAndHasNoFramebufferUntilRestored` (`minimize_windows_test.go`) | wgpunative's test of the same name, on Windows, and platformtest's `AMinimizedWindowIsZeroSizedUntilRestored` wherever a minimize is made. Limit: Wayland tells a window no minimize (host's design, *Documented limits*). |
| `TestTheOnScreenKeyboardIsGogpusAndOpensNoneOnADesktop` (`onscreenkeyboard_test.go`) | platformtest's `TheOnScreenKeyboardOpensNoneOnADesktop`: host binds no on-screen keyboard on a desktop, and platform answers one of none bound alike. On Android host binds the phone's, which host's `TestShowAnswersWhetherAnActivityLives` and `TestAnEditIsItsBackspacesThenItsTypedText` check on the device. |
| `TestTheOnScreenKeyboardIsCalledFromAnyThreadWhileWindowsOpenAndClose` (`onscreenkeyboard_test.go`) | None needed: host binds no on-screen keyboard on a desktop to share its windows with other threads, and platform's, with none bound, touches no window. |
| `TestADesktopWindowsSafeAreaIsTheWholeWindow` (`insets_test.go`) | platformtest's `ADesktopWindowsSafeAreaIsTheWholeWindow` |
| `TestTheCutoutAndTheVisibleBarsAreLeftOutOfTheSafeAreaWhereverTheNotchTurns` (`insets_test.go`) | host's `TestTheCutoutAndTheVisibleBarsAreLeftOutOfTheSafeArea` on Android, run on the device, a portrait window's insets and a landscape one's. Limit: no desktop covers a window with either. |
| `TestTheKeyboardsInsetsAreItsCoveredAreaAndLeaveTheSafeArea` (`insets_test.go`) | host's `TestTheCoveredAreaIsTheKeyboardsBandOfTheWindowOpen` on Android, run on the device. Limit: no desktop shows an on-screen keyboard. |
| `TestThePluginBuildsForAndroid` (`androidbuild_test.go`) | host's tests, the suite among them, built for android/arm64 with cgo by `cogship -test` and run on the moto g06, and CI's job building and vetting host and wgpunative for it. |
| `TestACapturedFrameOfAnRGBA8UnormSurfaceIsDrawnOntoItTexelForTexel` (`offscreentexture_test.go`) | The gogpu plugin's own offscreen texture, which wgpunative has none of: it captures the surface's frame itself, configured as a copy source (wgpunative's design, *Surfaces*). wgpunative's `TestEachCaptureHoldsTheColourItsFrameClearedTo` checks that red stays red and blue blue through it. |

## History

The table was first the sdl3 plugin's, which ran the suite as the reference
until host passed it on every system and sdl3 was removed
([removing sdl3](https://github.com/dvoyni/cog/issues/1279)). The gogpu
plugin was removed after, host and wgpunative being cog's desktop,
so the table stays as the record of what took each of its tests' place.
